package com.hcode91.pocketgen.ports

import android.content.Context
import android.net.Uri
import java.util.zip.CRC32
import java.util.zip.ZipInputStream

/** One file of an arcade ROM set and where it goes in memory. */
data class RomFile(
    val name: String,
    val crc: Long,
    val size: Int,
    val region: String,
    val offset: Int,
    /** 2 for MAME's ROM_LOAD16_BYTE: the file fills every other byte. */
    val step: Int = 1,
    /** Other CRCs accepted for this file (e.g. an older dump still in circulation). */
    val altCrcs: List<Long> = emptyList(),
)

/** An arcade ROM set: the user's own zip (MAME naming) is matched by CRC. */
class RomSet(
    val setName: String,
    val regions: Map<String, Int>,
    val files: List<RomFile>,
) {
    class Loaded(
        val regions: Map<String, ByteArray>,
        val missing: List<RomFile>,
        val matched: Int,
    ) {
        val complete get() = missing.isEmpty()
    }

    /** Reads the zip at [uri] and lays matching files out into their regions. */
    fun load(context: Context, uri: Uri): Loaded {
        val byCrc = HashMap<Long, MutableList<RomFile>>()
        for (f in files) for (c in listOf(f.crc) + f.altCrcs) byCrc.getOrPut(c) { mutableListOf() } += f
        val found = HashSet<RomFile>()
        val out = regions.mapValues { (_, size) -> ByteArray(size) }
        context.contentResolver.openInputStream(uri)?.use { raw ->
            ZipInputStream(raw.buffered()).use { zip ->
                while (true) {
                    val entry = zip.nextEntry ?: break
                    if (entry.isDirectory) continue
                    val data = zip.readBytes()
                    val crc = CRC32().apply { update(data) }.value
                    byCrc[crc]?.forEach { f ->
                        if (data.size == f.size) {
                            val dst = out.getValue(f.region)
                            if (f.step == 1) System.arraycopy(data, 0, dst, f.offset, f.size)
                            else for (i in 0 until f.size) dst[f.offset + i * f.step] = data[i]
                            found += f
                        }
                    }
                }
            }
        } ?: error("Could not open the file")
        return Loaded(out, files.filter { it !in found }, found.size)
    }
}
