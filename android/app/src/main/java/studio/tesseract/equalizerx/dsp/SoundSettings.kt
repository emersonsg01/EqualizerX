package studio.tesseract.equalizerx.dsp

import android.content.Context
import android.content.SharedPreferences
import androidx.compose.runtime.mutableStateMapOf
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlin.math.pow

/**
 * The one DSP chain of the app (used by the player's audio processor) plus its
 * settings, saved in SharedPreferences and restored at start.
 */
object SoundSettings {
    const val BANDS = 16
    private const val LOWEST_HZ = 25.0
    private const val HIGHEST_HZ = 18000.0

    val handle: Long by lazy { NativeDsp.nativeCreate() }
    private lateinit var prefs: SharedPreferences

    /** Bumped on every change so Compose screens recompose. */
    private val _version = MutableStateFlow(0)
    val version: StateFlow<Int> = _version

    fun init(context: Context) {
        if (::prefs.isInitialized) return
        prefs = context.getSharedPreferences("sound", Context.MODE_PRIVATE)
        for ((key, value) in prefs.all)
            if (value is Float) NativeDsp.nativeSet(handle, key, value)
    }

    fun bandFrequency(index: Int): Double =
        LOWEST_HZ * (HIGHEST_HZ / LOWEST_HZ).pow(index.toDouble() / (BANDS - 1))

    /** Values set through the app: a Compose state map, so every screen reading a
     *  value recomposes when it changes. */
    private val values = mutableStateMapOf<String, Float>()

    operator fun get(path: String): Float = values[path] ?: NativeDsp.nativeGet(handle, path)

    operator fun set(path: String, value: Float) {
        if (NativeDsp.nativeSet(handle, path, value)) {
            values[path] = NativeDsp.nativeGet(handle, path) // clamped by the parameter range
            prefs.edit().putFloat(path, value).apply()
            _version.value++
        }
    }

    fun enabled(effect: String) = get("$effect.enabled") >= 0.5f
    fun setEnabled(effect: String, on: Boolean) = set("$effect.enabled", if (on) 1f else 0f)

    fun eqResponse(freq: Double): Float = NativeDsp.nativeEqResponse(handle, freq)

    /** Presets with the same names as the desktop factory presets. */
    val presets: List<Pair<String, Map<String, Float>>> = listOf(
        "Plano (original)" to emptyMap(),
        "Graves reforçados" to mapOf("bass_boost.enabled" to 1f, "bass_boost.gain" to 6f,
            "bass_boost.frequency" to 90f, "limiter.enabled" to 1f),
        "Voz clara" to mapOf("treble_enhancer.enabled" to 1f, "treble_enhancer.frequency" to 3000f,
            "treble_enhancer.mix" to 0.25f, "compressor.enabled" to 1f, "compressor.threshold" to -22f,
            "compressor.ratio" to 3f, "compressor.makeup" to 4f),
        "Noite (volume baixo)" to mapOf("loudness.enabled" to 1f, "compressor.enabled" to 1f,
            "compressor.threshold" to -30f, "compressor.ratio" to 6f, "compressor.makeup" to 8f,
            "limiter.enabled" to 1f, "limiter.ceiling" to -3f),
        "Fones 3D" to mapOf("spatial.enabled" to 1f, "spatial.binaural" to 1f, "spatial.width" to 30f,
            "spatial.room" to 0.25f),
        "Cinema" to mapOf("bass_enhancer.enabled" to 1f, "surround.enabled" to 1f, "compressor.enabled" to 1f,
            "compressor.threshold" to -24f, "compressor.ratio" to 2.5f, "limiter.enabled" to 1f),
    )

    private val effects = listOf("bass_boost", "bass_enhancer", "treble_enhancer", "loudness", "surround",
        "spatial", "compressor", "limiter")

    /** Applies a preset as a whole sound: effects off and EQ flat first. */
    fun applyPreset(values: Map<String, Float>) {
        for (e in effects) setEnabled(e, false)
        for (b in 1..BANDS) set("eq.band$b.gain", 0f)
        set("eq.preamp", 0f)
        for ((path, value) in values) set(path, value)
    }
}
