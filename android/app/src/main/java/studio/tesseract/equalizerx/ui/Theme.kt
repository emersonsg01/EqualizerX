package studio.tesseract.equalizerx.ui

import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.ColumnScope
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Slider
import androidx.compose.material3.SliderDefaults
import androidx.compose.material3.Switch
import androidx.compose.material3.SwitchDefaults
import androidx.compose.material3.Text
import androidx.compose.material3.darkColorScheme
import androidx.compose.runtime.Composable
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp

/** Same palette as the desktop app (Dark Futuristic, spec 12.2). */
object Eqx {
    val bg = Color(0xFF06090F)
    val panel = Color(0xFF0D131D)
    val panelAlt = Color(0xFF121A27)
    val border = Color(0xFF1C2738)
    val text = Color(0xFFE6EDF7)
    val textMuted = Color(0xFF7D8BA3)
    val cyan = Color(0xFF22D3EE)
    val electric = Color(0xFF3B82F6)
    val violet = Color(0xFF8B5CF6)
    val ok = Color(0xFF34D399)
    val danger = Color(0xFFF43F5E)
}

@Composable
fun EqxTheme(content: @Composable () -> Unit) {
    MaterialTheme(
        colorScheme = darkColorScheme(
            primary = Eqx.cyan, secondary = Eqx.violet, background = Eqx.bg, surface = Eqx.panel,
            onPrimary = Eqx.bg, onSurface = Eqx.text, onBackground = Eqx.text,
        ),
        content = content,
    )
}

@Composable
fun Card(title: String, modifier: Modifier = Modifier, subtitle: String? = null, highlighted: Boolean = false,
         trailing: (@Composable () -> Unit)? = null, content: @Composable ColumnScope.() -> Unit) {
    Column(
        modifier
            .fillMaxWidth()
            .padding(horizontal = 16.dp, vertical = 6.dp)
            .background(Eqx.panel, RoundedCornerShape(14.dp))
            .border(1.dp, if (highlighted) Eqx.cyan else Eqx.border, RoundedCornerShape(14.dp))
            .padding(16.dp),
    ) {
        Row(verticalAlignment = Alignment.CenterVertically) {
            Column(Modifier.weight(1f)) {
                Text(title, color = Eqx.text, fontWeight = FontWeight.SemiBold, fontSize = 16.sp)
                if (subtitle != null) Text(subtitle, color = Eqx.textMuted, fontSize = 12.sp)
            }
            trailing?.invoke()
        }
        Spacer(Modifier.width(1.dp))
        content()
    }
}

@Composable
fun EqxSwitch(checked: Boolean, onChange: (Boolean) -> Unit) = Switch(
    checked = checked, onCheckedChange = onChange,
    colors = SwitchDefaults.colors(checkedTrackColor = Eqx.cyan, checkedThumbColor = Eqx.bg),
)

@Composable
fun ParamSlider(label: String, value: Float, range: ClosedFloatingPointRange<Float>, unit: String = "",
                decimals: Int = 1, scale: Float = 1f, onChange: (Float) -> Unit) {
    Column(Modifier.fillMaxWidth().padding(top = 6.dp)) {
        Row {
            Text(label, color = Eqx.textMuted, fontSize = 13.sp, modifier = Modifier.weight(1f))
            Text("%.${decimals}f %s".format(value * scale, unit), color = Eqx.text, fontSize = 13.sp,
                fontFamily = FontFamily.Monospace)
        }
        Slider(
            value = value.coerceIn(range), onValueChange = onChange, valueRange = range,
            colors = SliderDefaults.colors(thumbColor = Eqx.cyan, activeTrackColor = Eqx.cyan,
                inactiveTrackColor = Eqx.border),
        )
    }
}
