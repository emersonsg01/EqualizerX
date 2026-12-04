package studio.tesseract.equalizerx.player

import androidx.media3.common.C
import androidx.media3.common.audio.AudioProcessor
import androidx.media3.common.audio.BaseAudioProcessor
import androidx.media3.common.util.UnstableApi
import studio.tesseract.equalizerx.dsp.NativeDsp
import studio.tesseract.equalizerx.dsp.SoundSettings
import java.nio.ByteBuffer
import java.nio.ByteOrder

/**
 * Media3 audio processor running the Tesseract Equalizer C++ chain on everything the
 * Tesseract Player decodes (16-bit or float PCM, any rate and channel count).
 */
@UnstableApi
class EqAudioProcessor : BaseAudioProcessor() {
    private var scratch = FloatArray(0)

    override fun onConfigure(inputAudioFormat: AudioProcessor.AudioFormat): AudioProcessor.AudioFormat {
        if (inputAudioFormat.encoding != C.ENCODING_PCM_16BIT && inputAudioFormat.encoding != C.ENCODING_PCM_FLOAT)
            throw AudioProcessor.UnhandledAudioFormatException(inputAudioFormat)
        NativeDsp.nativePrepare(SoundSettings.handle, inputAudioFormat.sampleRate,
            inputAudioFormat.channelCount, 4096)
        return inputAudioFormat
    }

    override fun queueInput(inputBuffer: ByteBuffer) {
        val format = inputAudioFormat
        val channels = format.channelCount
        val isFloat = format.encoding == C.ENCODING_PCM_FLOAT
        val bytesPerSample = if (isFloat) 4 else 2
        val samples = inputBuffer.remaining() / bytesPerSample
        if (samples == 0) return
        val frames = samples / channels
        if (scratch.size < samples) scratch = FloatArray(samples)

        val input = inputBuffer.order(ByteOrder.nativeOrder())
        if (isFloat) {
            for (i in 0 until samples) scratch[i] = input.getFloat()
        } else {
            for (i in 0 until samples) scratch[i] = input.getShort() / 32768f
        }
        NativeDsp.nativeProcess(SoundSettings.handle, scratch, frames)

        val output = replaceOutputBuffer(samples * bytesPerSample)
        if (isFloat) {
            for (i in 0 until samples) output.putFloat(scratch[i])
        } else {
            for (i in 0 until samples)
                output.putShort((scratch[i] * 32767f).toInt().coerceIn(-32768, 32767).toShort())
        }
        output.flip()
    }
}
