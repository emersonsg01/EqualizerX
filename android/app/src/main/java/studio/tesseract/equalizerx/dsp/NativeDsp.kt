package studio.tesseract.equalizerx.dsp

/** JNI bindings of the C++ chain (same effects as Tesseract Equalizer for desktop). */
object NativeDsp {
    init {
        System.loadLibrary("eqx_android")
    }

    @JvmStatic external fun nativeCreate(): Long
    @JvmStatic external fun nativeDestroy(handle: Long)
    @JvmStatic external fun nativePrepare(handle: Long, sampleRate: Int, channels: Int, maxFrames: Int)
    @JvmStatic external fun nativeProcess(handle: Long, interleaved: FloatArray, frames: Int)
    @JvmStatic external fun nativeSet(handle: Long, path: String, value: Float): Boolean
    @JvmStatic external fun nativeGet(handle: Long, path: String): Float
    @JvmStatic external fun nativeDescribe(handle: Long): String
    @JvmStatic external fun nativeEqResponse(handle: Long, freq: Double): Float
}
