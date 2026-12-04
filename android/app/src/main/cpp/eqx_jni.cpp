// JNI bridge: studio.tesseract.equalizerx.dsp.NativeDsp
#include "mobile_chain.hpp"

#include <jni.h>

#include <memory>
#include <string>

using eqx::mobile::MobileChain;

namespace {

MobileChain* chain(jlong handle) { return reinterpret_cast<MobileChain*>(handle); }

std::string str(JNIEnv* env, jstring s) {
    const char* chars = env->GetStringUTFChars(s, nullptr);
    std::string out(chars ? chars : "");
    env->ReleaseStringUTFChars(s, chars);
    return out;
}

} // namespace

extern "C" {

JNIEXPORT jlong JNICALL Java_studio_tesseract_equalizerx_dsp_NativeDsp_nativeCreate(JNIEnv*, jclass) {
    return reinterpret_cast<jlong>(new MobileChain());
}

JNIEXPORT void JNICALL Java_studio_tesseract_equalizerx_dsp_NativeDsp_nativeDestroy(JNIEnv*, jclass, jlong h) {
    delete chain(h);
}

JNIEXPORT void JNICALL Java_studio_tesseract_equalizerx_dsp_NativeDsp_nativePrepare(JNIEnv*, jclass, jlong h,
                                                                                      jint rate, jint channels,
                                                                                      jint maxFrames) {
    chain(h)->prepare(rate, channels, maxFrames);
}

JNIEXPORT void JNICALL Java_studio_tesseract_equalizerx_dsp_NativeDsp_nativeProcess(JNIEnv* env, jclass, jlong h,
                                                                                      jfloatArray data, jint frames) {
    auto* samples = static_cast<float*>(env->GetPrimitiveArrayCritical(data, nullptr));
    if (!samples)
        return;
    chain(h)->process(samples, frames);
    env->ReleasePrimitiveArrayCritical(data, samples, 0);
}

JNIEXPORT jboolean JNICALL Java_studio_tesseract_equalizerx_dsp_NativeDsp_nativeSet(JNIEnv* env, jclass, jlong h,
                                                                                      jstring path, jfloat value) {
    return chain(h)->set(str(env, path), value) ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT jfloat JNICALL Java_studio_tesseract_equalizerx_dsp_NativeDsp_nativeGet(JNIEnv* env, jclass, jlong h,
                                                                                    jstring path) {
    return chain(h)->get(str(env, path)).value_or(0.0f);
}

JNIEXPORT jstring JNICALL Java_studio_tesseract_equalizerx_dsp_NativeDsp_nativeDescribe(JNIEnv* env, jclass, jlong h) {
    return env->NewStringUTF(chain(h)->describeJson().c_str());
}

JNIEXPORT jfloat JNICALL Java_studio_tesseract_equalizerx_dsp_NativeDsp_nativeEqResponse(JNIEnv*, jclass, jlong h,
                                                                                           jdouble freq) {
    return chain(h)->eqResponseDb(freq);
}

} // extern "C"
