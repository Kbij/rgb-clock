package be.rgbclock.remote.ui

import androidx.compose.animation.animateColorAsState
import androidx.compose.animation.core.animateFloatAsState
import androidx.compose.foundation.background
import androidx.compose.foundation.gestures.detectHorizontalDragGestures
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.ColumnScope
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxHeight
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.selection.toggleable
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material3.Icon
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberUpdatedState
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.vector.ImageVector
import androidx.compose.ui.input.pointer.pointerInput
import androidx.compose.ui.semantics.ProgressBarRangeInfo
import androidx.compose.ui.semantics.Role
import androidx.compose.ui.semantics.contentDescription
import androidx.compose.ui.semantics.disabled
import androidx.compose.ui.semantics.progressBarRangeInfo
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.semantics.setProgress
import androidx.compose.ui.semantics.clearAndSetSemantics
import androidx.compose.ui.unit.dp
import kotlin.math.roundToInt

@Composable
fun Card(modifier: Modifier = Modifier, content: @Composable ColumnScope.() -> Unit) = Column(
    modifier
        .fillMaxWidth()
        .clip(MaterialTheme.shapes.large)
        .background(Palette.card)
        .padding(18.dp),
    verticalArrangement = Arrangement.spacedBy(14.dp),
    content = content,
)

/** Round button that is filled when on. */
@Composable
fun PowerButton(icon: ImageVector, description: String, on: Boolean, brush: Brush, enabled: Boolean, onChange: (Boolean) -> Unit) {
    val tint by animateColorAsState(if (on) Palette.onAccent else Palette.muted, label = "tint")
    Box(
        Modifier
            .size(52.dp)
            .clip(CircleShape)
            .background(if (on) brush else Brush.linearGradient(listOf(Palette.cardHigh, Palette.cardHigh)))
            .toggleable(on, enabled = enabled, role = Role.Switch, onValueChange = onChange)
            .semantics { contentDescription = description },
        contentAlignment = Alignment.Center,
    ) {
        Icon(icon, null, tint = tint)
    }
}

/**
 * Wide slider. Dragging changes the value relative to where it was, so a touch while scrolling
 * never makes the radio suddenly loud.
 */
@Composable
fun FillSlider(
    value: Int,
    range: IntRange,
    icon: ImageVector,
    description: String,
    brush: Brush,
    active: Boolean,
    enabled: Boolean,
    modifier: Modifier = Modifier,
    onChange: (Int) -> Unit,
) {
    // Only used while dragging: the state of the clock is then ignored
    var dragged by remember { mutableStateOf<Float?>(null) }
    val shown = dragged?.roundToInt() ?: value
    val current by rememberUpdatedState(value)
    val change by rememberUpdatedState(onChange)
    val fraction by animateFloatAsState(
        ((shown - range.first).toFloat() / (range.last - range.first)).coerceIn(0f, 1f), label = "fill",
    )

    Box(
        modifier
            .fillMaxWidth()
            .height(48.dp)
            .clip(RoundedCornerShape(16.dp))
            .background(Palette.cardHigh)
            .clearAndSetSemantics {
                contentDescription = description
                progressBarRangeInfo = ProgressBarRangeInfo(shown.toFloat(), range.first.toFloat()..range.last.toFloat())
                if (enabled) setProgress { change(it.roundToInt().coerceIn(range)); true } else disabled()
            }
            .pointerInput(enabled, range) {
                if (!enabled) return@pointerInput
                val perPixel = (range.last - range.first).toFloat() / size.width
                detectHorizontalDragGestures(
                    onDragStart = { dragged = current.toFloat() },
                    onDragEnd = { dragged = null },
                    onDragCancel = { dragged = null },
                ) { _, amount ->
                    val old = dragged ?: return@detectHorizontalDragGestures
                    val new = (old + amount * perPixel).coerceIn(range.first.toFloat(), range.last.toFloat())
                    dragged = new
                    if (new.roundToInt() != old.roundToInt()) change(new.roundToInt())
                }
            },
    ) {
        Box(
            Modifier
                .fillMaxHeight()
                .fillMaxWidth(0.14f + 0.86f * fraction)
                .clip(RoundedCornerShape(16.dp))
                .background(if (active) brush else Brush.linearGradient(listOf(Color(0xFF3B4062), Color(0xFF3B4062)))),
        )
        Icon(
            icon, null,
            Modifier.align(Alignment.CenterStart).padding(start = 13.dp).size(22.dp),
            tint = if (active) Palette.onAccent else Palette.text,
        )
        Text(
            "$shown",
            Modifier.align(Alignment.CenterEnd).padding(end = 16.dp),
            // The fill passes behind the number from about 85 %
            color = if (active && fraction > 0.85f) Palette.onAccent else Palette.text,
            style = MaterialTheme.typography.titleMedium,
        )
    }
}

@Composable
fun SignalBars(signal: Int) {
    Row(
        Modifier.semantics { contentDescription = "Ontvangst $signal procent" },
        horizontalArrangement = Arrangement.spacedBy(3.dp),
        verticalAlignment = Alignment.Bottom,
    ) {
        for (bar in 0 until 4) {
            val lit = signal > bar * 25
            Box(
                Modifier
                    .width(4.dp)
                    .height((6 + bar * 4).dp)
                    .clip(RoundedCornerShape(2.dp))
                    .background(if (lit) Palette.teal else Palette.cardHigh),
            )
        }
    }
}

@Composable
fun Notice(icon: ImageVector, text: String, color: Color, modifier: Modifier = Modifier) = Row(
    modifier
        .fillMaxWidth()
        .clip(MaterialTheme.shapes.medium)
        .background(color.copy(alpha = 0.14f))
        .padding(horizontal = 14.dp, vertical = 12.dp),
    horizontalArrangement = Arrangement.spacedBy(12.dp),
    verticalAlignment = Alignment.CenterVertically,
) {
    Icon(icon, null, Modifier.size(20.dp), tint = color)
    Text(text, style = MaterialTheme.typography.bodyMedium)
}
