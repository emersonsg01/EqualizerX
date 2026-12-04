package studio.tesseract.equalizerx.ui

import androidx.compose.foundation.Canvas
import androidx.compose.foundation.clickable
import androidx.compose.foundation.horizontalScroll
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.rememberScrollState
import androidx.compose.material3.AssistChip
import androidx.compose.material3.AssistChipDefaults
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.collectAsState
import androidx.compose.runtime.getValue
import androidx.compose.ui.Modifier
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.graphics.Path
import androidx.compose.ui.graphics.drawscope.Stroke
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import studio.tesseract.equalizerx.dsp.SoundSettings
import kotlin.math.ln
import kotlin.math.pow

private data class Effect(val id: String, val title: String, val subtitle: String,
                          val params: List<EffectParam>)

private data class EffectParam(val param: String, val label: String, val range: ClosedFloatingPointRange<Float>,
                               val unit: String = "", val decimals: Int = 1, val scale: Float = 1f)

private val effectList = listOf(
    Effect("bass_boost", "Bass Boost", "Realce de graves", listOf(
        EffectParam("gain", "Ganho", 0f..18f, "dB"), EffectParam("frequency", "Frequência", 20f..250f, "Hz", 0))),
    Effect("bass_enhancer", "Intensificador de graves", "Graves psicoacústicos para caixas pequenas", listOf(
        EffectParam("drive", "Intensidade", 0f..1f, "%", 0, 100f), EffectParam("mix", "Mistura", 0f..1f, "%", 0, 100f))),
    Effect("treble_enhancer", "Intensificador de agudos", "Presença e brilho", listOf(
        EffectParam("drive", "Intensidade", 0f..1f, "%", 0, 100f), EffectParam("mix", "Mistura", 0f..1f, "%", 0, 100f))),
    Effect("loudness", "Loudness", "Compensa graves e agudos em volume baixo", listOf(
        EffectParam("amount", "Quantidade", 0f..1f, "%", 0, 100f))),
    Effect("surround", "Surround", "Amplia o estéreo", listOf(
        EffectParam("width", "Largura", 0f..2f, "%", 0, 100f), EffectParam("depth", "Ambiência", 0f..1f, "%", 0, 100f))),
    Effect("spatial", "Espacial (fones 3D)", "Alto-falantes virtuais à sua frente", listOf(
        EffectParam("width", "Abertura", 10f..90f, "°", 0), EffectParam("distance", "Distância", 0.5f..20f, "m"),
        EffectParam("room", "Sala", 0f..1f, "%", 0, 100f))),
    Effect("compressor", "Compressor", "Aproxima trechos altos e baixos", listOf(
        EffectParam("threshold", "Limiar", -60f..0f, "dB"), EffectParam("ratio", "Razão", 1f..20f, ":1"),
        EffectParam("makeup", "Compensação", 0f..24f, "dB"))),
    Effect("limiter", "Limitador", "O som nunca passa do teto", listOf(
        EffectParam("ceiling", "Teto", -12f..0f, "dBFS"))),
)

@Composable
fun EqScreen() {
    val version by SoundSettings.version.collectAsState()
    LazyColumn(Modifier.fillMaxWidth()) {
        item {
            Text("Equalizador", color = Eqx.text, fontSize = 24.sp, modifier = Modifier.padding(16.dp))
        }
        item {
            Card("Curva de resposta", subtitle = "EQ de 16 bandas do Tesseract Equalizer") {
                EqCurve(version)
                Row(Modifier.horizontalScroll(rememberScrollState()).padding(top = 8.dp),
                    horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                    for ((name, values) in SoundSettings.presets)
                        AssistChip(onClick = { SoundSettings.applyPreset(values) }, label = { Text(name) },
                            colors = AssistChipDefaults.assistChipColors(labelColor = Eqx.text))
                }
            }
        }
        item {
            @Suppress("UNUSED_VARIABLE") val tick = version // recompose sliders on any change
            Card("Bandas") {
                ParamSlider("Pré-amplificação", SoundSettings["eq.preamp"], -24f..24f, "dB") { SoundSettings["eq.preamp"] = it }
                for (b in 1..SoundSettings.BANDS) {
                    val hz = SoundSettings.bandFrequency(b - 1)
                    val label = if (hz >= 1000) "%.1f kHz".format(hz / 1000) else "%.0f Hz".format(hz)
                    ParamSlider(label, SoundSettings["eq.band$b.gain"], -12f..12f, "dB") {
                        SoundSettings["eq.band$b.gain"] = (it * 2).toInt() / 2f
                    }
                }
            }
        }
        for (e in effectList) {
            item(key = e.id) {
                val on = version.let { SoundSettings.enabled(e.id) }
                Card(e.title, subtitle = e.subtitle, highlighted = on,
                    trailing = { EqxSwitch(on) { SoundSettings.setEnabled(e.id, it) } }) {
                    if (on) for (p in e.params) {
                        val path = "${e.id}.${p.param}"
                        ParamSlider(p.label, SoundSettings[path], p.range, p.unit, p.decimals, p.scale) {
                            SoundSettings[path] = it
                        }
                    }
                }
            }
        }
        item { AboutCard() }
        item { Row(Modifier.height(24.dp)) {} }
    }
}

@Composable
private fun EqCurve(version: Int) {
    Canvas(Modifier.fillMaxWidth().height(140.dp).padding(top = 8.dp)) {
        val w = size.width
        val h = size.height
        val range = 15f + version * 0f // redraw when the settings change
        fun y(db: Float) = h / 2 - (db.coerceIn(-range, range) / range) * (h / 2 - 4)
        for (db in listOf(-12f, -6f, 0f, 6f, 12f))
            drawLine(Eqx.border, Offset(0f, y(db)), Offset(w, y(db)), strokeWidth = 1f)
        val path = Path()
        val points = 120
        for (i in 0..points) {
            val f = 20.0 * (20000.0 / 20.0).pow(i.toDouble() / points)
            val x = (ln(f / 20.0) / ln(1000.0)).toFloat() * w
            val py = y(SoundSettings.eqResponse(f))
            if (i == 0) path.moveTo(x, py) else path.lineTo(x, py)
        }
        drawPath(path, Eqx.cyan, style = Stroke(width = 4f))
    }
}

private const val AUTHOR = "Tesseract Studio / Emerson de Souza Gonçalves"
private const val AUTHOR_URL = "https://portifolio-henna-omega.vercel.app/"

/** "Sobre": app version and the author's signature, linking to the portfolio. */
@Composable
private fun AboutCard() {
    val context = LocalContext.current
    val version = runCatching {
        context.packageManager.getPackageInfo(context.packageName, 0).versionName
    }.getOrNull() ?: ""
    Card("Sobre", subtitle = "Tesseract Equalizer $version") {
        Text("Desenvolvido por", color = Eqx.textMuted, fontSize = 13.sp, modifier = Modifier.padding(top = 8.dp))
        Text(
            AUTHOR, color = Eqx.cyan, fontSize = 14.sp, fontWeight = FontWeight.Medium,
            modifier = Modifier
                .padding(top = 2.dp)
                .clickable {
                    runCatching {
                        context.startActivity(
                            android.content.Intent(android.content.Intent.ACTION_VIEW, android.net.Uri.parse(AUTHOR_URL))
                                .addFlags(android.content.Intent.FLAG_ACTIVITY_NEW_TASK)
                        )
                    }
                },
        )
    }
}
