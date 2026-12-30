package be.rgbclock.remote.ui

import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Shapes
import androidx.compose.material3.Typography
import androidx.compose.material3.darkColorScheme
import androidx.compose.runtime.Composable
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.text.TextStyle
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp

/** One colour per function: violet for alarms, teal for the radio, amber for the light. */
object Palette {
    val background = Color(0xFF0B0D17)
    val card = Color(0xFF161929)
    val cardHigh = Color(0xFF222640)
    val text = Color(0xFFF1F2FA)
    val muted = Color(0xFFA3A8C3)
    val violet = Color(0xFF9B8CFF)
    val coral = Color(0xFFFF7A8A)
    val teal = Color(0xFF4FE0C0)
    val blue = Color(0xFF4FA8FF)
    val amber = Color(0xFFFFC46B)
    val orange = Color(0xFFFF9A5A)
    val onAccent = Color(0xFF10121F)

    val radio = Brush.horizontalGradient(listOf(blue, teal))
    val light = Brush.horizontalGradient(listOf(orange, amber))
    val alarm = Brush.linearGradient(listOf(violet, coral))
    val hero = Brush.linearGradient(listOf(Color(0xFF2E2A66), Color(0xFF4A2A5A)))
}

@Composable
fun ClockTheme(content: @Composable () -> Unit) {
    // Always dark: this app is mostly used in a dark bedroom
    val colors = darkColorScheme(
        primary = Palette.violet,
        onPrimary = Palette.onAccent,
        primaryContainer = Color(0xFF3A3470),
        onPrimaryContainer = Palette.text,
        secondary = Palette.teal,
        onSecondary = Palette.onAccent,
        secondaryContainer = Color(0xFF3A3470),
        onSecondaryContainer = Palette.text,
        tertiary = Palette.amber,
        tertiaryContainer = Color(0xFF3A3470),
        onTertiaryContainer = Palette.text,
        error = Palette.coral,
        onError = Palette.onAccent,
        background = Palette.background,
        onBackground = Palette.text,
        surface = Palette.background,
        onSurface = Palette.text,
        surfaceVariant = Palette.cardHigh,
        onSurfaceVariant = Palette.muted,
        surfaceContainer = Palette.card,
        surfaceContainerHigh = Palette.card,
        surfaceContainerHighest = Palette.cardHigh,
        outline = Color(0xFF4B5070),
        outlineVariant = Color(0xFF2B2F4A),
    )
    val base = Typography()
    MaterialTheme(
        colorScheme = colors,
        typography = base.copy(
            displayLarge = TextStyle(fontSize = 68.sp, lineHeight = 72.sp, fontWeight = FontWeight.Light, letterSpacing = (-2).sp),
            displaySmall = TextStyle(fontSize = 42.sp, lineHeight = 46.sp, fontWeight = FontWeight.Light, letterSpacing = (-1).sp),
            titleLarge = base.titleLarge.copy(fontWeight = FontWeight.SemiBold),
            titleMedium = base.titleMedium.copy(fontWeight = FontWeight.SemiBold),
        ),
        shapes = Shapes(medium = RoundedCornerShape(18.dp), large = RoundedCornerShape(26.dp)),
        content = content,
    )
}
