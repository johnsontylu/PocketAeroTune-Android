package com.aerotune.pocket.ui.theme

import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.darkColorScheme
import androidx.compose.runtime.Composable
import androidx.compose.ui.graphics.Color

val AeroBgDeep = Color(0xFF090D14)
val AeroSurfaceCard = Color(0xFF121A26)
val AeroSurfaceElevated = Color(0xFF192434)
val AeroBorderSubtle = Color(0xFF24344B)

val AeroCyan = Color(0xFF00E5FF)
val AeroEmerald = Color(0xFF22C55E)
val AeroAmber = Color(0xFFF59E0B)
val AeroRed = Color(0xFFEF4444)
val AeroTextPrimary = Color(0xFFF1F5F9)
val AeroTextSecondary = Color(0xFF94A3B8)

private val FieldDarkColorScheme = darkColorScheme(
    primary = AeroCyan,
    onPrimary = Color(0xFF001F26),
    primaryContainer = Color(0xFF0D2D3E),
    onPrimaryContainer = Color(0xFFB8F4FF),
    secondary = AeroEmerald,
    onSecondary = Color(0xFF00210B),
    secondaryContainer = Color(0xFF0F3322),
    onSecondaryContainer = Color(0xFFBBF7D0),
    tertiary = AeroAmber,
    onTertiary = Color(0xFF281700),
    background = AeroBgDeep,
    onBackground = AeroTextPrimary,
    surface = AeroSurfaceCard,
    onSurface = AeroTextPrimary,
    surfaceVariant = AeroSurfaceElevated,
    onSurfaceVariant = AeroTextSecondary,
    outline = AeroBorderSubtle,
    error = AeroRed,
    onError = Color.White
)

@Composable
fun PocketAeroTuneTheme(content: @Composable () -> Unit) {
    MaterialTheme(
        colorScheme = FieldDarkColorScheme,
        content = content
    )
}
