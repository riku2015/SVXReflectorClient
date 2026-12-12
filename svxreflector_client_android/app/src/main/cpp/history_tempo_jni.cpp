#include "history_tempo.hpp"

#include <jni.h>

#include <cstdint>
#include <limits>

namespace {
using voice_history_detail::TempoProcessor;

TempoProcessor* processor(jlong handle) {
  return reinterpret_cast<TempoProcessor*>(static_cast<intptr_t>(handle));
}

void throwIllegalState(JNIEnv* env, const char* message) {
  jclass cls = env->FindClass("java/lang/IllegalStateException");
  if (cls != nullptr) env->ThrowNew(cls, message);
}

bool validHandle(JNIEnv* env, jlong handle) {
  if (handle != 0) return true;
  throwIllegalState(env, "Invalid history tempo processor handle");
  return false;
}
}  // namespace

extern "C" JNIEXPORT jlong JNICALL
Java_fi_svxlink_client_HistoryTempoProcessor_nativeCreate(JNIEnv* env, jclass) {
  try {
    return static_cast<jlong>(reinterpret_cast<intptr_t>(new TempoProcessor()));
  } catch (...) {
    throwIllegalState(env, "Could not allocate history tempo processor");
    return 0;
  }
}

extern "C" JNIEXPORT void JNICALL
Java_fi_svxlink_client_HistoryTempoProcessor_nativeDestroy(JNIEnv* env, jclass, jlong handle) {
  if (validHandle(env, handle)) delete processor(handle);
}

extern "C" JNIEXPORT void JNICALL
Java_fi_svxlink_client_HistoryTempoProcessor_nativeReset(JNIEnv* env, jclass, jlong handle) {
  if (validHandle(env, handle)) processor(handle)->reset();
}

extern "C" JNIEXPORT void JNICALL
Java_fi_svxlink_client_HistoryTempoProcessor_nativeStop(JNIEnv* env, jclass, jlong handle) {
  if (validHandle(env, handle)) processor(handle)->stop();
}

extern "C" JNIEXPORT jboolean JNICALL
Java_fi_svxlink_client_HistoryTempoProcessor_nativeSetSpeed(JNIEnv* env, jclass, jlong handle, jdouble speed) {
  return validHandle(env, handle) && processor(handle)->setSpeed(speed) ? JNI_TRUE : JNI_FALSE;
}

extern "C" JNIEXPORT jboolean JNICALL
Java_fi_svxlink_client_HistoryTempoProcessor_nativePush(JNIEnv* env, jclass, jlong handle,
                                                         jshortArray pcm, jint offset, jint count) {
  if (!validHandle(env, handle)) return JNI_FALSE;
  if (pcm == nullptr || offset < 0 || count < 0 || offset > env->GetArrayLength(pcm) - count) {
    jclass cls = env->FindClass("java/lang/IllegalArgumentException");
    if (cls != nullptr) env->ThrowNew(cls, "Invalid history PCM range");
    return JNI_FALSE;
  }
  if (count == 0) return JNI_TRUE;
  jshort* samples = env->GetShortArrayElements(pcm, nullptr);
  if (samples == nullptr) return JNI_FALSE;
  const bool ok = processor(handle)->push(reinterpret_cast<const int16_t*>(samples + offset),
                                          static_cast<size_t>(count));
  env->ReleaseShortArrayElements(pcm, samples, JNI_ABORT);
  return ok ? JNI_TRUE : JNI_FALSE;
}

extern "C" JNIEXPORT jint JNICALL
Java_fi_svxlink_client_HistoryTempoProcessor_nativeAvailable(JNIEnv* env, jclass, jlong handle) {
  if (!validHandle(env, handle)) return 0;
  const size_t count = processor(handle)->available();
  if (count > static_cast<size_t>(std::numeric_limits<jint>::max())) {
    throwIllegalState(env, "History tempo output exceeds JNI capacity");
    return 0;
  }
  return static_cast<jint>(count);
}

extern "C" JNIEXPORT jint JNICALL
Java_fi_svxlink_client_HistoryTempoProcessor_nativeRead(JNIEnv* env, jclass, jlong handle,
                                                         jshortArray output, jint offset, jint capacity) {
  if (!validHandle(env, handle)) return 0;
  if (output == nullptr || offset < 0 || capacity < 0 || offset > env->GetArrayLength(output) - capacity) {
    jclass cls = env->FindClass("java/lang/IllegalArgumentException");
    if (cls != nullptr) env->ThrowNew(cls, "Invalid history output range");
    return 0;
  }
  if (capacity == 0) return 0;
  jshort* samples = env->GetShortArrayElements(output, nullptr);
  if (samples == nullptr) return 0;
  const size_t count = processor(handle)->read(reinterpret_cast<int16_t*>(samples + offset),
                                               static_cast<size_t>(capacity));
  env->ReleaseShortArrayElements(output, samples, 0);
  return static_cast<jint>(count);
}

extern "C" JNIEXPORT jboolean JNICALL
Java_fi_svxlink_client_HistoryTempoProcessor_nativeFinish(JNIEnv* env, jclass, jlong handle) {
  return validHandle(env, handle) && processor(handle)->finish() ? JNI_TRUE : JNI_FALSE;
}

extern "C" JNIEXPORT jboolean JNICALL
Java_fi_svxlink_client_HistoryTempoProcessor_nativeError(JNIEnv* env, jclass, jlong handle) {
  return validHandle(env, handle) && processor(handle)->error() ? JNI_TRUE : JNI_FALSE;
}
