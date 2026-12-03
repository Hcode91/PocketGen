package com.hcode91.pocketgen.apk

import android.content.Context
import android.content.Intent
import android.net.Uri
import android.os.Build
import android.provider.Settings
import android.security.keystore.KeyGenParameterSpec
import android.security.keystore.KeyProperties
import androidx.core.content.FileProvider
import java.io.File
import java.security.KeyPairGenerator
import java.security.KeyStore
import java.security.PrivateKey
import java.security.cert.X509Certificate
import javax.security.auth.x500.X500Principal
import org.json.JSONObject

/**
 * Makes a stand-alone APK for one game on the phone: PocketGen's own APK with
 * the game's package name and title, the user's game file and the entry
 * points learned so far. It opens straight into the game and recompiles it on
 * the phone at launch, like PocketGen does.
 *
 * The APK contains the user's game file, so it is for their own devices only.
 */
object GameApkMaker {
    private const val KEY_ALIAS = "pocketgen-game-apk-signer"

    data class Result(val apk: File, val packageName: String)

    fun build(context: Context, gameId: String, title: String, gameFile: Uri): Result {
        val template = File(context.applicationInfo.sourceDir)
        val pkg = GameApkWriter.packageFor(context.packageName, gameId)

        val gameBytes = context.contentResolver.openInputStream(gameFile)?.use { it.readBytes() }
            ?: error("Could not read your game file")
        val files = LinkedHashMap<String, ByteArray>()
        files["game.json"] = JSONObject().put("gameId", gameId).put("title", title).put("file", "game.bin")
            .toString().toByteArray()
        files["game.bin"] = gameBytes
        // Entry points learned while playing in PocketGen, so the APK starts fully native.
        File(context.filesDir, "ports").listFiles { f -> f.name.endsWith(".entries") }?.forEach {
            files["entries/${it.name}"] = it.readBytes()
        }

        val dir = File(context.getExternalFilesDir(null), "apks").apply { mkdirs() }
        val unsigned = File(context.cacheDir, "$pkg-unsigned.apk")
        val signed = File(dir, "${safeName(title)}.apk")
        try {
            GameApkWriter.write(template, unsigned, pkg, title, files)
            val (key, cert) = signingKey()
            GameApkWriter.sign(unsigned, signed, key, cert)
        } finally {
            unsigned.delete()
        }
        return Result(signed, pkg)
    }

    /** True when PocketGen may ask Android to install apps. */
    fun canInstall(context: Context): Boolean =
        Build.VERSION.SDK_INT < Build.VERSION_CODES.O || context.packageManager.canRequestPackageInstalls()

    fun openInstallPermissionSettings(context: Context) {
        context.startActivity(
            Intent(Settings.ACTION_MANAGE_UNKNOWN_APP_SOURCES, Uri.parse("package:${context.packageName}"))
                .addFlags(Intent.FLAG_ACTIVITY_NEW_TASK)
        )
    }

    /** Hands the APK to Android's installer, which asks the user to confirm. */
    fun install(context: Context, apk: File) {
        val uri = FileProvider.getUriForFile(context, "${context.packageName}.apkfiles", apk)
        context.startActivity(
            Intent(Intent.ACTION_VIEW)
                .setDataAndType(uri, "application/vnd.android.package-archive")
                .addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION or Intent.FLAG_ACTIVITY_NEW_TASK)
        )
    }

    private fun safeName(s: String) = s.replace(Regex("[^A-Za-z0-9._ -]"), "").trim().ifEmpty { "game" }

    /** One key for every game APK, kept in the Android keystore, so rebuilt APKs install as updates. */
    private fun signingKey(): Pair<PrivateKey, X509Certificate> {
        val ks = KeyStore.getInstance("AndroidKeyStore").apply { load(null) }
        if (!ks.containsAlias(KEY_ALIAS)) {
            val gen = KeyPairGenerator.getInstance(KeyProperties.KEY_ALGORITHM_RSA, "AndroidKeyStore")
            gen.initialize(
                KeyGenParameterSpec.Builder(KEY_ALIAS, KeyProperties.PURPOSE_SIGN)
                    .setKeySize(2048)
                    .setDigests(KeyProperties.DIGEST_SHA256, KeyProperties.DIGEST_SHA512)
                    .setSignaturePaddings(KeyProperties.SIGNATURE_PADDING_RSA_PKCS1)
                    .setCertificateSubject(X500Principal("CN=PocketGen game APK"))
                    .setCertificateNotBefore(java.util.Date(0))
                    .setCertificateNotAfter(java.util.Date(4102444800000L))  // 2100
                    .build()
            )
            gen.generateKeyPair()
        }
        val key = ks.getKey(KEY_ALIAS, null) as PrivateKey
        val cert = ks.getCertificate(KEY_ALIAS) as X509Certificate
        return key to cert
    }
}
