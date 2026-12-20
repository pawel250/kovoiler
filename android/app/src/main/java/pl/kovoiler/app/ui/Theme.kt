package pl.kovoiler.app.ui

import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.darkColorScheme
import androidx.compose.runtime.Composable
import androidx.compose.ui.graphics.Color

val Amber = Color(0xFFF2B33D)
val Good = Color(0xFF6CCB7E)
val Warn = Color(0xFFE8A33A)
val Bad = Color(0xFFE5645A)

private val scheme = darkColorScheme(
    primary = Amber,
    onPrimary = Color(0xFF231A00),
    secondary = Color(0xFF8FB4D9),
    background = Color(0xFF101418),
    surface = Color(0xFF161B21),
    surfaceVariant = Color(0xFF212831),
    onSurface = Color(0xFFE6E8EB),
    onSurfaceVariant = Color(0xFFA9B1BB),
    error = Bad,
)

@Composable
fun KovoilerTheme(content: @Composable () -> Unit) {
    MaterialTheme(colorScheme = scheme, content = content)
}
