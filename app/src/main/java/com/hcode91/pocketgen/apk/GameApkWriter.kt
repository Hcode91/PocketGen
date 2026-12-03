package com.hcode91.pocketgen.apk

import com.android.apksig.ApkSigner
import java.io.File
import java.security.PrivateKey
import java.security.cert.X509Certificate
import java.util.zip.CRC32
import java.util.zip.ZipEntry
import java.util.zip.ZipFile
import java.util.zip.ZipOutputStream

/**
 * Builds a game APK from PocketGen's own APK: same code and native library,
 * a patched manifest (new package and name), the game's files under
 * assets/game/, then signs it. No Android APIs here, so it also runs in JVM
 * tests.
 */
object GameApkWriter {

    /** Valid package name for a game, e.g. com.hcode91.pocketgen.game.muscle_tag_team_match */
    fun packageFor(basePackage: String, gameId: String): String {
        val seg = gameId.lowercase().map { if (it.isLetterOrDigit()) it else '_' }.joinToString("")
            .replace(Regex("_+"), "_").trim('_').ifEmpty { "game" }
        val safe = if (seg.first().isDigit()) "g$seg" else seg
        return "$basePackage.game.$safe"
    }

    fun write(
        template: File,
        unsignedOut: File,
        newPackage: String,
        label: String,
        gameFiles: Map<String, ByteArray>,  // path under assets/game/ -> bytes
    ) {
        ZipFile(template).use { zip ->
            ZipOutputStream(unsignedOut.outputStream().buffered()).use { out ->
                for (e in zip.entries()) {
                    val name = e.name
                    if (e.isDirectory) continue
                    // old signatures and any game embedded in the template go
                    if (name.startsWith("META-INF/") && (name.endsWith(".SF") || name.endsWith(".RSA") ||
                            name.endsWith(".EC") || name.endsWith(".DSA") || name == "META-INF/MANIFEST.MF")) continue
                    if (name.startsWith("assets/game/")) continue
                    var data = zip.getInputStream(e).use { it.readBytes() }
                    if (name == "AndroidManifest.xml") data = AxmlPatcher.patch(data, newPackage, label)
                    put(out, name, data, stored = e.method == ZipEntry.STORED)
                }
                for ((path, bytes) in gameFiles) put(out, "assets/game/$path", bytes, stored = false)
            }
        }
    }

    private fun put(out: ZipOutputStream, name: String, data: ByteArray, stored: Boolean) {
        val entry = ZipEntry(name)
        if (stored) {
            entry.method = ZipEntry.STORED
            entry.size = data.size.toLong()
            entry.compressedSize = data.size.toLong()
            entry.crc = CRC32().apply { update(data) }.value
        } else {
            entry.method = ZipEntry.DEFLATED
        }
        out.putNextEntry(entry)
        out.write(data)
        out.closeEntry()
    }

    /** Signs with APK Signature Scheme v2 + v3; apksig also aligns stored entries. */
    fun sign(unsigned: File, signed: File, key: PrivateKey, cert: X509Certificate) {
        val signer = ApkSigner.SignerConfig.Builder("pocketgen", key, listOf(cert)).build()
        ApkSigner.Builder(listOf(signer))
            .setInputApk(unsigned)
            .setOutputApk(signed)
            .setMinSdkVersion(26)
            .setV1SigningEnabled(false)
            .setV2SigningEnabled(true)
            .setV3SigningEnabled(true)
            .setAlignmentPreserved(false)
            .setLibraryPageAlignmentBytes(16384)
            .build()
            .sign()
    }
}
