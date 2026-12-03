package com.hcode91.pocketgen.apk

import java.io.ByteArrayOutputStream
import java.nio.ByteBuffer
import java.nio.ByteOrder

/**
 * Edits a compiled (binary XML) AndroidManifest.xml so PocketGen's own APK can
 * be installed again as a separate game app:
 *  - the manifest `package` becomes [newPackage];
 *  - provider authorities and permission names that start with the old
 *    package are moved under the new one, so the two apps don't clash;
 *  - the application gets [label] as a literal label.
 * Class names are left alone: the code stays in PocketGen's packages.
 *
 * New strings are appended to the string pool and only the attributes that
 * should change are pointed at them, so shared strings are never disturbed.
 */
object AxmlPatcher {
    private const val RES_STRING_POOL = 0x0001
    private const val RES_XML_START_ELEMENT = 0x0102
    private const val UTF8_FLAG = 0x100
    private const val TYPE_STRING = 0x03
    private const val ANDROID_LABEL = 0x01010001
    private const val ANDROID_NAME = 0x01010003
    private const val ANDROID_AUTHORITIES = 0x01010018

    fun patch(axml: ByteArray, newPackage: String, label: String): ByteArray {
        val src = ByteBuffer.wrap(axml).order(ByteOrder.LITTLE_ENDIAN)
        require(src.getShort(0).toInt() and 0xFFFF == 0x0003) { "not a binary XML file" }
        val headerSize = src.getShort(2).toInt() and 0xFFFF
        val poolOff = headerSize
        require(src.getShort(poolOff).toInt() and 0xFFFF == RES_STRING_POOL) { "string pool expected" }
        val pool = StringPool.read(src, poolOff)
        val poolSize = src.getInt(poolOff + 4)

        // Resource ids of attribute names come from the resource map chunk.
        val rest = axml.copyOfRange(poolOff + poolSize, axml.size)
        val rb = ByteBuffer.wrap(rest).order(ByteOrder.LITTLE_ENDIAN)
        val resIds = HashMap<Int, Int>()
        run {
            var p = 0
            while (p + 8 <= rest.size) {
                val type = rb.getShort(p).toInt() and 0xFFFF
                val size = rb.getInt(p + 4)
                if (type == 0x0180) {
                    val hs = rb.getShort(p + 2).toInt() and 0xFFFF
                    for (i in 0 until (size - hs) / 4) resIds[i] = rb.getInt(p + hs + i * 4)
                }
                if (size <= 0) break
                p += size
            }
        }

        var oldPackage: String? = null
        fun moved(value: String): String? {
            val old = oldPackage ?: return null
            return if (value == old || value.startsWith("$old.")) newPackage + value.substring(old.length) else null
        }

        var labelSet = false
        var p = 0
        while (p + 8 <= rest.size) {
            val type = rb.getShort(p).toInt() and 0xFFFF
            val size = rb.getInt(p + 4)
            if (type == RES_XML_START_ELEMENT) {
                val ext = p + 16
                val element = pool.strings.getOrNull(rb.getInt(ext + 4)) ?: ""
                val attrStart = rb.getShort(ext + 8).toInt() and 0xFFFF
                val attrSize = rb.getShort(ext + 10).toInt() and 0xFFFF
                val attrCount = rb.getShort(ext + 12).toInt() and 0xFFFF
                for (i in 0 until attrCount) {
                    val a = ext + attrStart + i * attrSize
                    val nameIdx = rb.getInt(a + 4)
                    val name = pool.strings.getOrNull(nameIdx) ?: continue
                    val resId = resIds[nameIdx] ?: 0
                    val raw = rb.getInt(a + 8)
                    val dataType = rest[a + 15].toInt() and 0xFF
                    val value = if (raw >= 0) pool.strings.getOrNull(raw) else null

                    fun setString(s: String) {
                        val idx = pool.add(s)
                        rb.putInt(a + 8, idx)
                        rb.putShort(a + 12, 8)
                        rest[a + 14] = 0
                        rest[a + 15] = TYPE_STRING.toByte()
                        rb.putInt(a + 16, idx)
                    }

                    when {
                        element == "manifest" && name == "package" && resId == 0 -> {
                            oldPackage = value
                            setString(newPackage)
                        }
                        element == "application" && resId == ANDROID_LABEL -> {
                            setString(label)
                            labelSet = true
                        }
                        resId == ANDROID_AUTHORITIES && value != null -> {
                            // a provider may list several authorities separated by ';'
                            val parts = value.split(';')
                            val changed = parts.map { moved(it) ?: it }
                            if (changed != parts) setString(changed.joinToString(";"))
                        }
                        (element == "permission" || element == "uses-permission" ||
                            element == "permission-tree" || element == "permission-group") &&
                            resId == ANDROID_NAME && value != null && dataType == TYPE_STRING -> {
                            moved(value)?.let { setString(it) }
                        }
                    }
                }
            }
            if (size <= 0) break
            p += size
        }
        require(oldPackage != null) { "manifest has no package attribute" }
        require(labelSet) { "application has no label attribute" }

        val newPool = pool.write()
        val out = ByteArrayOutputStream()
        val total = headerSize + newPool.size + rest.size
        val head = ByteBuffer.allocate(headerSize).order(ByteOrder.LITTLE_ENDIAN)
        head.put(axml, 0, headerSize)
        head.putInt(4, total)
        out.write(head.array())
        out.write(newPool)
        out.write(rest)
        return out.toByteArray()
    }

    /** A string pool that can grow; styles are kept as they were. */
    private class StringPool(
        val strings: MutableList<String>,
        val utf8: Boolean,
        val flags: Int,
        val styleOffsets: IntArray,
        val styleData: ByteArray,
    ) {
        fun add(s: String): Int {
            strings += s
            return strings.size - 1
        }

        fun write(): ByteArray {
            val data = ByteArrayOutputStream()
            val offsets = IntArray(strings.size)
            for ((i, s) in strings.withIndex()) {
                offsets[i] = data.size()
                if (utf8) {
                    val bytes = s.toByteArray(Charsets.UTF_8)
                    writeLen8(data, s.length)
                    writeLen8(data, bytes.size)
                    data.write(bytes)
                    data.write(0)
                } else {
                    writeLen16(data, s.length)
                    for (c in s) { data.write(c.code and 0xFF); data.write(c.code shr 8) }
                    data.write(0); data.write(0)
                }
            }
            while (data.size() % 4 != 0) data.write(0)
            val header = 28
            val stringsStart = header + 4 * strings.size + 4 * styleOffsets.size
            val stylesStart = if (styleOffsets.isNotEmpty()) stringsStart + data.size() else 0
            val size = stringsStart + data.size() + styleData.size
            val bb = ByteBuffer.allocate(size).order(ByteOrder.LITTLE_ENDIAN)
            bb.putShort(RES_STRING_POOL.toShort()); bb.putShort(header.toShort()); bb.putInt(size)
            bb.putInt(strings.size); bb.putInt(styleOffsets.size)
            bb.putInt(flags and 1.inv())  // no longer sorted
            bb.putInt(stringsStart); bb.putInt(stylesStart)
            offsets.forEach { bb.putInt(it) }
            styleOffsets.forEach { bb.putInt(it) }
            bb.put(data.toByteArray())
            bb.put(styleData)
            return bb.array()
        }

        companion object {
            fun read(b: ByteBuffer, off: Int): StringPool {
                val header = b.getShort(off + 2).toInt() and 0xFFFF
                val size = b.getInt(off + 4)
                val count = b.getInt(off + 8)
                val styleCount = b.getInt(off + 12)
                val flags = b.getInt(off + 16)
                val stringsStart = b.getInt(off + 20)
                val stylesStart = b.getInt(off + 24)
                val utf8 = flags and UTF8_FLAG != 0
                val list = ArrayList<String>(count)
                for (i in 0 until count) {
                    var p = off + stringsStart + b.getInt(off + header + i * 4)
                    if (utf8) {
                        p += if (b.get(p).toInt() and 0x80 != 0) 2 else 1  // char count
                        var len = b.get(p).toInt() and 0xFF
                        if (len and 0x80 != 0) { len = ((len and 0x7F) shl 8) or (b.get(p + 1).toInt() and 0xFF); p += 2 } else p += 1
                        val bytes = ByteArray(len)
                        for (k in 0 until len) bytes[k] = b.get(p + k)
                        list += String(bytes, Charsets.UTF_8)
                    } else {
                        var len = b.getShort(p).toInt() and 0xFFFF
                        if (len and 0x8000 != 0) { len = ((len and 0x7FFF) shl 16) or (b.getShort(p + 2).toInt() and 0xFFFF); p += 4 } else p += 2
                        val sb = StringBuilder(len)
                        for (k in 0 until len) sb.append(b.getShort(p + k * 2).toInt().toChar())
                        list += sb.toString()
                    }
                }
                val styleOffsets = IntArray(styleCount) { b.getInt(off + header + count * 4 + it * 4) }
                val styleData = if (styleCount > 0) {
                    ByteArray(size - stylesStart) { b.get(off + stylesStart + it) }
                } else ByteArray(0)
                return StringPool(list, utf8, flags, styleOffsets, styleData)
            }

            private fun writeLen8(o: ByteArrayOutputStream, n: Int) {
                if (n > 0x7F) { o.write(((n shr 8) and 0x7F) or 0x80); o.write(n and 0xFF) } else o.write(n)
            }

            private fun writeLen16(o: ByteArrayOutputStream, n: Int) {
                if (n > 0x7FFF) {
                    val hi = ((n shr 16) and 0x7FFF) or 0x8000
                    o.write(hi and 0xFF); o.write(hi shr 8); o.write(n and 0xFF); o.write((n shr 8) and 0xFF)
                } else { o.write(n and 0xFF); o.write(n shr 8) }
            }
        }
    }
}
