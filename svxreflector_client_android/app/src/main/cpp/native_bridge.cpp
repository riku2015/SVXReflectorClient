#include "audio_rx.hpp"
#include "audio_tx.hpp"
#include "protocol_core.hpp"

#include <jni.h>
#include <opus.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

namespace {

std::mutex g_audio_rx_mutex;
std::shared_ptr<AudioRx> g_audio_rx;
std::atomic<uint32_t> g_audio_rx_pending_samples{0};
std::atomic<int> g_audio_rx_volume_percent{100};
std::mutex g_audio_tx_mutex;
std::shared_ptr<AudioTx> g_audio_tx;
std::mutex g_history_decoders_mutex;
std::unordered_map<jlong, OpusDecoder*> g_history_decoders;
jlong g_next_history_decoder_handle = 1;

std::shared_ptr<AudioRx> audioRxSnapshot() {
  std::lock_guard<std::mutex> lock(g_audio_rx_mutex);
  return g_audio_rx;
}

std::shared_ptr<AudioTx> audioTxSnapshot() {
  std::lock_guard<std::mutex> lock(g_audio_tx_mutex);
  return g_audio_tx;
}

void throwJavaException(JNIEnv* env, const char* class_name,
                        const std::string& message) {
  jclass exception_class = env->FindClass(class_name);
  if (exception_class != nullptr) {
    env->ThrowNew(exception_class, message.c_str());
  }
}

jbyteArray toJavaByteArray(JNIEnv* env, const std::vector<uint8_t>& bytes) {
  if (bytes.size() > static_cast<size_t>(INT32_MAX)) {
    throwJavaException(env, "java/lang/IllegalArgumentException",
                       "Protocol byte array is too large");
    return nullptr;
  }
  jbyteArray output = env->NewByteArray(static_cast<jsize>(bytes.size()));
  if (output != nullptr && !bytes.empty()) {
    env->SetByteArrayRegion(output, 0, static_cast<jsize>(bytes.size()),
                            reinterpret_cast<const jbyte*>(bytes.data()));
  }
  return output;
}

}  // namespace

extern "C" JNIEXPORT jlong JNICALL
Java_fi_svxlink_client_HistoryOpusDecoder_nativeCreate(JNIEnv* env, jclass) {
  int error = OPUS_OK;
  OpusDecoder* decoder = opus_decoder_create(48000, 1, &error);
  if (decoder == nullptr || error != OPUS_OK) {
    if (decoder != nullptr) opus_decoder_destroy(decoder);
    throwJavaException(env, "java/lang/IllegalStateException",
                       "Could not create 48 kHz mono Opus decoder");
    return 0;
  }
  std::lock_guard<std::mutex> lock(g_history_decoders_mutex);
  if (g_next_history_decoder_handle <= 0) {
    opus_decoder_destroy(decoder);
    throwJavaException(env, "java/lang/IllegalStateException",
                       "Opus decoder handle space exhausted");
    return 0;
  }
  const jlong handle = g_next_history_decoder_handle++;
  g_history_decoders.emplace(handle, decoder);
  return handle;
}

extern "C" JNIEXPORT jint JNICALL
Java_fi_svxlink_client_HistoryOpusDecoder_nativeDecode(
    JNIEnv* env, jclass, jlong handle, jbyteArray packet, jint length,
    jshortArray output) {
  constexpr jint kMaxPacketBytes = 4000;
  constexpr jint kMaxSamples = 5760;
  if (packet == nullptr || output == nullptr || length < 1 ||
      length > kMaxPacketBytes || length > env->GetArrayLength(packet) ||
      env->GetArrayLength(output) < kMaxSamples) {
    throwJavaException(env, "java/lang/IllegalArgumentException",
                       "Invalid Opus packet or output buffer");
    return 0;
  }
  std::array<unsigned char, kMaxPacketBytes> encoded{};
  env->GetByteArrayRegion(packet, 0, length,
                          reinterpret_cast<jbyte*>(encoded.data()));
  if (env->ExceptionCheck()) return 0;

  std::lock_guard<std::mutex> lock(g_history_decoders_mutex);
  const auto found = g_history_decoders.find(handle);
  if (found == g_history_decoders.end()) {
    throwJavaException(env, "java/lang/IllegalStateException",
                       "Invalid or closed Opus decoder handle");
    return 0;
  }
  std::array<opus_int16, kMaxSamples> pcm{};
  const int samples = opus_decode(found->second, encoded.data(), length,
                                  pcm.data(), kMaxSamples, 0);
  if (samples < 0) {
    throwJavaException(env, "java/lang/IllegalStateException",
                       "Opus packet decoding failed");
    return 0;
  }
  env->SetShortArrayRegion(output, 0, samples,
                           reinterpret_cast<const jshort*>(pcm.data()));
  return env->ExceptionCheck() ? 0 : samples;
}

extern "C" JNIEXPORT void JNICALL
Java_fi_svxlink_client_HistoryOpusDecoder_nativeDestroy(
    JNIEnv*, jclass, jlong handle) {
  std::lock_guard<std::mutex> lock(g_history_decoders_mutex);
  const auto found = g_history_decoders.find(handle);
  if (found != g_history_decoders.end()) {
    opus_decoder_destroy(found->second);
    g_history_decoders.erase(found);
  }
}

extern "C" JNIEXPORT jint JNICALL
Java_fi_svxlink_client_HistoryOpusDecoder_nativePacketSamples(
    JNIEnv* env, jclass, jbyteArray packet, jint offset, jint length) {
  constexpr jint kMaxPacketBytes = 4000;
  if (packet == nullptr || offset < 0 || length < 1 ||
      length > kMaxPacketBytes || offset > env->GetArrayLength(packet) - length) {
    throwJavaException(env, "java/lang/IllegalArgumentException",
                       "Invalid Opus packet range");
    return 0;
  }
  std::array<unsigned char, kMaxPacketBytes> encoded{};
  env->GetByteArrayRegion(packet, offset, length,
                          reinterpret_cast<jbyte*>(encoded.data()));
  if (env->ExceptionCheck()) return 0;
  const int samples = opus_packet_get_nb_samples(encoded.data(), length, 48000);
  if (samples < 0) {
    throwJavaException(env, "java/lang/IllegalArgumentException",
                       "Invalid Opus packet");
    return 0;
  }
  return samples;
}

extern "C" JNIEXPORT jstring JNICALL
Java_fi_svxlink_client_MainActivity_nativeStatus(JNIEnv* env, jclass) {
  const std::vector<uint8_t> version =
      svx::protocol::makeV1ProtocolVersionMessage();
  const std::string status =
      "Shared V1 protocol + OPUS RX/TX core ready (version frame: " +
      std::to_string(version.size()) + " bytes).";
  return env->NewStringUTF(status.c_str());
}

extern "C" JNIEXPORT jboolean JNICALL
Java_fi_svxlink_client_V1AudioTx_nativeInitializeAudioTx(JNIEnv* env, jclass) {
  try {
    std::shared_ptr<AudioTx> audio_tx = std::make_shared<AudioTx>();
    std::lock_guard<std::mutex> lock(g_audio_tx_mutex);
    g_audio_tx = std::move(audio_tx);
    return JNI_TRUE;
  } catch (const std::exception& error) {
    throwJavaException(env, "java/lang/IllegalStateException", error.what());
    return JNI_FALSE;
  }
}

extern "C" JNIEXPORT jboolean JNICALL
Java_fi_svxlink_client_V1AudioTx_nativePrepareAudioTx(JNIEnv* env, jclass) {
  const std::shared_ptr<AudioTx> audio_tx = audioTxSnapshot();
  if (audio_tx == nullptr) {
    throwJavaException(env, "java/lang/IllegalStateException",
                       "The OPUS TX encoder is not initialized");
    return JNI_FALSE;
  }
  try {
    audio_tx->prepareForCapture();
    return JNI_TRUE;
  } catch (const std::exception& error) {
    throwJavaException(env, "java/lang/IllegalStateException", error.what());
    return JNI_FALSE;
  }
}

extern "C" JNIEXPORT void JNICALL
Java_fi_svxlink_client_V1AudioTx_nativeSetMicrophoneGainPercent(
    JNIEnv*, jclass, jint gain_percent) {
  const std::shared_ptr<AudioTx> audio_tx = audioTxSnapshot();
  if (audio_tx != nullptr) {
    audio_tx->setGainPercent(gain_percent);
  }
}

extern "C" JNIEXPORT void JNICALL
Java_fi_svxlink_client_V1AudioTx_nativeSetTonePercent(
    JNIEnv*, jclass, jint bass_percent, jint treble_percent) {
  const std::shared_ptr<AudioTx> audio_tx = audioTxSnapshot();
  if (audio_tx != nullptr) {
    audio_tx->setToneControls(bass_percent, treble_percent);
  }
}

extern "C" JNIEXPORT jboolean JNICALL
Java_fi_svxlink_client_V1AudioTx_nativeQueueCapturedPcm(
    JNIEnv* env, jclass, jshortArray pcm) {
  constexpr size_t kFrameSamples = AudioTx::kFrameSamples;
  if (pcm == nullptr ||
      env->GetArrayLength(pcm) != static_cast<jsize>(kFrameSamples)) {
    throwJavaException(env, "java/lang/IllegalArgumentException",
                       "A captured OPUS TX frame must contain 960 samples");
    return JNI_FALSE;
  }
  const std::shared_ptr<AudioTx> audio_tx = audioTxSnapshot();
  if (audio_tx == nullptr) {
    return JNI_FALSE;
  }
  std::array<int16_t, kFrameSamples> samples{};
  env->GetShortArrayRegion(pcm, 0, static_cast<jsize>(samples.size()),
                           reinterpret_cast<jshort*>(samples.data()));
  if (env->ExceptionCheck()) {
    return JNI_FALSE;
  }
  audio_tx->pushCapturedPcm(samples.data(), samples.size());
  return audio_tx->takeDroppedSamples() == 0 ? JNI_TRUE : JNI_FALSE;
}

extern "C" JNIEXPORT jint JNICALL
Java_fi_svxlink_client_V1AudioTx_nativeEncodeNextAudioFrame(
    JNIEnv* env, jclass, jbyteArray output) {
  constexpr size_t kOutputCapacity = AudioTx::kMaxEncodedPacketBytes;
  if (output == nullptr ||
      env->GetArrayLength(output) < static_cast<jsize>(kOutputCapacity)) {
    throwJavaException(env, "java/lang/IllegalArgumentException",
                       "The OPUS TX output buffer is too small");
    return 0;
  }
  const std::shared_ptr<AudioTx> audio_tx = audioTxSnapshot();
  if (audio_tx == nullptr) {
    return 0;
  }

  jbyte* output_bytes = env->GetByteArrayElements(output, nullptr);
  if (output_bytes == nullptr) {
    return 0;
  }
  try {
    size_t output_size = 0;
    const bool encoded = audio_tx->encodeNextFrame(
        reinterpret_cast<uint8_t*>(output_bytes), kOutputCapacity, output_size);
    env->ReleaseByteArrayElements(output, output_bytes, encoded ? 0 : JNI_ABORT);
    return encoded ? static_cast<jint>(output_size) : 0;
  } catch (const std::exception& error) {
    env->ReleaseByteArrayElements(output, output_bytes, JNI_ABORT);
    throwJavaException(env, "java/lang/IllegalStateException", error.what());
    return 0;
  }
}

extern "C" JNIEXPORT void JNICALL
Java_fi_svxlink_client_V1AudioTx_nativeReleaseAudioTx(JNIEnv*, jclass) {
  std::lock_guard<std::mutex> lock(g_audio_tx_mutex);
  g_audio_tx.reset();
}

extern "C" JNIEXPORT jbyteArray JNICALL
Java_fi_svxlink_client_V1RxClient_nativeBuildVersionMessage(JNIEnv* env,
                                                             jclass) {
  return toJavaByteArray(
      env, svx::protocol::makeV1ProtocolVersionMessage());
}

extern "C" JNIEXPORT jbyteArray JNICALL
Java_fi_svxlink_client_V1RxClient_nativeBuildAuthResponse(
    JNIEnv* env, jclass, jstring callsign, jbyteArray hmac_sha1_digest) {
  if (callsign == nullptr || hmac_sha1_digest == nullptr) {
    throwJavaException(env, "java/lang/IllegalArgumentException",
                       "V1 authentication fields must not be null");
    return nullptr;
  }

  const char* callsign_chars = env->GetStringUTFChars(callsign, nullptr);
  if (callsign_chars == nullptr) {
    return nullptr;
  }
  const std::string callsign_string(callsign_chars);
  env->ReleaseStringUTFChars(callsign, callsign_chars);

  const jsize digest_size = env->GetArrayLength(hmac_sha1_digest);
  std::vector<uint8_t> digest(static_cast<size_t>(digest_size));
  if (digest_size > 0) {
    env->GetByteArrayRegion(hmac_sha1_digest, 0, digest_size,
                            reinterpret_cast<jbyte*>(digest.data()));
    if (env->ExceptionCheck()) {
      return nullptr;
    }
  }

  try {
    return toJavaByteArray(
        env, svx::protocol::makeV1AuthResponseMessage(callsign_string, digest));
  } catch (const std::exception& error) {
    throwJavaException(env, "java/lang/IllegalArgumentException", error.what());
    return nullptr;
  }
}

extern "C" JNIEXPORT jbyteArray JNICALL
Java_fi_svxlink_client_V1RxClient_nativeBuildUdpHeartbeat(
    JNIEnv* env, jclass, jint client_id, jint sequence) {
  if (client_id < 0 || client_id > 0xffff || sequence < 0 || sequence > 0xffff) {
    throwJavaException(env, "java/lang/IllegalArgumentException",
                       "UDP client ID and sequence must be unsigned 16-bit values");
    return nullptr;
  }
  return toJavaByteArray(env, svx::protocol::makeV1UdpHeartbeatMessage(
      static_cast<uint16_t>(client_id), static_cast<uint16_t>(sequence)));
}

extern "C" JNIEXPORT jboolean JNICALL
Java_fi_svxlink_client_V1RxClient_nativeIsForwardSequence16(
    JNIEnv*, jclass, jint sequence, jint previous_sequence) {
  return svx::protocol::isForwardSequence16(
             static_cast<uint16_t>(sequence & 0xffff),
             static_cast<uint16_t>(previous_sequence & 0xffff))
             ? JNI_TRUE
             : JNI_FALSE;
}

extern "C" JNIEXPORT jboolean JNICALL
Java_fi_svxlink_client_V1RxClient_nativeInitializeAudioRx(JNIEnv* env,
                                                            jclass) {
  try {
    std::shared_ptr<AudioRx> audio_rx = std::make_shared<AudioRx>();
    std::lock_guard<std::mutex> lock(g_audio_rx_mutex);
    audio_rx->setVolumePercent(g_audio_rx_volume_percent.load(std::memory_order_acquire));
    g_audio_rx = std::move(audio_rx);
    g_audio_rx_pending_samples.store(0, std::memory_order_release);
    return JNI_TRUE;
  } catch (const std::exception& error) {
    throwJavaException(env, "java/lang/IllegalStateException", error.what());
    return JNI_FALSE;
  }
}

extern "C" JNIEXPORT jint JNICALL
Java_fi_svxlink_client_V1RxClient_nativeQueueAudio(
    JNIEnv* env, jclass, jbyteArray encoded, jint offset, jint length) {
  constexpr size_t kMaxEncodedPacketBytes = 4000;
  if (encoded == nullptr || offset < 0 || length <= 0 ||
      static_cast<size_t>(length) > kMaxEncodedPacketBytes ||
      offset > env->GetArrayLength(encoded) - length) {
    return static_cast<jint>(AudioRx::Result::InvalidPacket);
  }

  std::array<uint8_t, kMaxEncodedPacketBytes> packet{};
  env->GetByteArrayRegion(encoded, offset, length,
                          reinterpret_cast<jbyte*>(packet.data()));
  if (env->ExceptionCheck()) {
    return static_cast<jint>(AudioRx::Result::InvalidPacket);
  }

  const std::shared_ptr<AudioRx> audio_rx = audioRxSnapshot();
  if (audio_rx == nullptr) {
    return static_cast<jint>(AudioRx::Result::DecodeFailed);
  }
  uint32_t decoded_samples = 0;
  const AudioRx::Result result = audio_rx->decodeAndQueue(
      packet.data(), static_cast<size_t>(length), decoded_samples);
  if (result == AudioRx::Result::Queued) {
    g_audio_rx_pending_samples.fetch_add(decoded_samples, std::memory_order_release);
  }
  return static_cast<jint>(result);
}

extern "C" JNIEXPORT void JNICALL
Java_fi_svxlink_client_V1RxClient_nativeSetAudioRxVolumePercent(
    JNIEnv*, jclass, jint volume_percent) {
  const int bounded = std::max(0, std::min(100, static_cast<int>(volume_percent)));
  g_audio_rx_volume_percent.store(bounded, std::memory_order_release);
  const std::shared_ptr<AudioRx> audio_rx = audioRxSnapshot();
  if (audio_rx != nullptr) audio_rx->setVolumePercent(bounded);
}

namespace {

jintArray meterSnapshotToJava(JNIEnv* env, AudioMeter::Snapshot snapshot) {
  const jint values[] = {static_cast<jint>(snapshot.rms_power_q31),
                         static_cast<jint>(snapshot.peak_magnitude)};
  jintArray result = env->NewIntArray(2);
  if (result != nullptr) env->SetIntArrayRegion(result, 0, 2, values);
  return result;
}

}  // namespace

extern "C" JNIEXPORT jintArray JNICALL
Java_fi_svxlink_client_V1RxClient_nativeAudioRxMeterSnapshot(JNIEnv* env, jclass) {
  const std::shared_ptr<AudioRx> audio_rx = audioRxSnapshot();
  return meterSnapshotToJava(env, audio_rx == nullptr
      ? AudioMeter::Snapshot{} : audio_rx->meterSnapshot());
}

extern "C" JNIEXPORT jintArray JNICALL
Java_fi_svxlink_client_V1RxClient_nativeAudioTxMeterSnapshot(JNIEnv* env, jclass) {
  const std::shared_ptr<AudioTx> audio_tx = audioTxSnapshot();
  return meterSnapshotToJava(env, audio_tx == nullptr
      ? AudioMeter::Snapshot{} : audio_tx->meterSnapshot());
}

extern "C" JNIEXPORT jint JNICALL
Java_fi_svxlink_client_V1RxClient_nativeRenderPcm(JNIEnv* env, jclass,
                                                   jshortArray output) {
  constexpr size_t kOutputSamples = AudioRx::kOutputBufferSamples;
  if (output == nullptr ||
      env->GetArrayLength(output) < static_cast<jsize>(kOutputSamples)) {
    return 0;
  }

  std::array<int16_t, kOutputSamples> pcm{};
  const std::shared_ptr<AudioRx> audio_rx = audioRxSnapshot();
  if (audio_rx == nullptr) {
    return 0;
  }
  const uint32_t pending = g_audio_rx_pending_samples.load(std::memory_order_acquire);
  if (pending == 0) {
    return 0;
  }
  const uint32_t consumed = std::min<uint32_t>(pending, pcm.size());
  audio_rx->renderPcm(pcm.data(), consumed);
  g_audio_rx_pending_samples.fetch_sub(consumed, std::memory_order_acq_rel);
  env->SetShortArrayRegion(output, 0, static_cast<jsize>(pcm.size()),
                           reinterpret_cast<const jshort*>(pcm.data()));
  return static_cast<jint>(consumed);
}

extern "C" JNIEXPORT void JNICALL
Java_fi_svxlink_client_V1RxClient_nativeReleaseAudioRx(JNIEnv*, jclass) {
  std::lock_guard<std::mutex> lock(g_audio_rx_mutex);
  g_audio_rx.reset();
  g_audio_rx_pending_samples.store(0, std::memory_order_release);
}
