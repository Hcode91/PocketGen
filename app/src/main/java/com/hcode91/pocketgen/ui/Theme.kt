package com.hcode91.pocketgen.ui

import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.darkColorScheme
import androidx.compose.runtime.Composable
import androidx.compose.ui.graphics.Color
import com.hcode91.pocketgen.data.PortType

private val Scheme = darkColorScheme(
    primary = Color(0xFFE8443A),
    onPrimary = Color.White,
    secondary = Color(0xFFF2B33D),
    onSecondary = Color(0xFF241A00),
    background = Color(0xFF121014),
    onBackground = Color(0xFFF2F0F5),
    surface = Color(0xFF1B1720),
    onSurface = Color(0xFFF2F0F5),
    surfaceVariant = Color(0xFF2A2430),
    onSurfaceVariant = Color(0xFFB9B2C2),
    outline = Color(0xFF4A4352),
)

@Composable
fun PocketGenTheme(content: @Composable () -> Unit) {
    MaterialTheme(colorScheme = Scheme, content = content)
}

fun PortType.color(): Color = when (this) {
    PortType.RECOMP -> Color(0xFF5B8DEF)
    PortType.ANDROID -> Color(0xFF3DB8A5)
    PortType.JAVA -> Color(0xFF9B6BE0)
    PortType.IOS -> Color(0xFFD9589B)
    PortType.SERVER -> Color(0xFFE88A3A)
    PortType.PAST_CUTOFF -> Color(0xFF8A8494)
}

/** Stable colour per system, for the placeholder tile art. */
fun systemColor(system: String): Color {
    val palette = listOf(
        0xFF8E3B46, 0xFF3B5E8E, 0xFF3B8E6A, 0xFF7A3B8E, 0xFF8E6A3B,
        0xFF3B7F8E, 0xFF5E8E3B, 0xFF8E3B7A, 0xFF4A4A8E, 0xFF8E4F3B,
    )
    val index = (system.hashCode() and 0x7fffffff) % palette.size
    return Color(palette[index])
}
