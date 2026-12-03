package com.hcode91.pocketgen.apk

import java.io.File
import java.math.BigInteger
import java.security.KeyPairGenerator
import java.util.Date
import org.bouncycastle.asn1.x500.X500Name
import org.bouncycastle.cert.jcajce.JcaX509CertificateConverter
import org.bouncycastle.cert.jcajce.JcaX509v3CertificateBuilder
import org.bouncycastle.operator.jcajce.JcaContentSignerBuilder
import org.junit.Assert.assertEquals
import org.junit.Assume.assumeTrue
import org.junit.Test

/**
 * Builds a game APK from a real PocketGen APK on the JVM. Run with
 *   PG_TEMPLATE_APK=app/build/outputs/apk/debug/app-debug.apk PG_TEST_OUT=/tmp/game.apk
 * then check the output with apksigner verify / aapt2 dump.
 */
class GameApkWriterTest {
    @Test
    fun packageNames() {
        assertEquals("com.hcode91.pocketgen.game.m_u_s_c_l_e_tag_team_match",
            GameApkWriter.packageFor("com.hcode91.pocketgen", "m-u-s-c-l-e-tag-team-match"))
        assertEquals("com.hcode91.pocketgen.game.g5_star_wrestling",
            GameApkWriter.packageFor("com.hcode91.pocketgen", "5-star-wrestling"))
    }

    @Test
    fun buildsAndSignsFromTemplate() {
        val template = System.getenv("PG_TEMPLATE_APK")
        assumeTrue("set PG_TEMPLATE_APK to run", template != null)
        val out = File(System.getenv("PG_TEST_OUT") ?: "build/test-game.apk")
        val unsigned = File(out.path + ".unsigned")
        val files = mapOf(
            "game.json" to """{"gameId":"m-u-s-c-l-e-tag-team-match","title":"M.U.S.C.L.E.","file":"game.bin"}""".toByteArray(),
            "game.bin" to ByteArray(40976) { (it * 7).toByte() },
            "entries/nes-092b5371.entries" to "92b2\n92b4\n".toByteArray(),
        )
        GameApkWriter.write(File(template!!), unsigned, "com.hcode91.pocketgen.game.m_u_s_c_l_e_tag_team_match",
            "M.U.S.C.L.E.", files)

        val kp = KeyPairGenerator.getInstance("RSA").apply { initialize(2048) }.generateKeyPair()
        val name = X500Name("CN=PocketGen test")
        val holder = JcaX509v3CertificateBuilder(name, BigInteger.ONE, Date(0), Date(4102444800000L), name, kp.public)
            .build(JcaContentSignerBuilder("SHA256withRSA").build(kp.private))
        val cert = JcaX509CertificateConverter().getCertificate(holder)
        GameApkWriter.sign(unsigned, out, kp.private, cert)
        unsigned.delete()
    }
}
