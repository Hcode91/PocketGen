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
        val byCrc = files.groupBy { it.crc }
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
                            System.arraycopy(data, 0, out.getValue(f.region), f.offset, f.size)
                            found += f
                        }
                    }
                }
            }
        } ?: error("Could not open the file")
        return Loaded(out, files.filter { it !in found }, found.size)
    }
}
