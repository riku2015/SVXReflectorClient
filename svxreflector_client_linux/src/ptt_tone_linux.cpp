#include "ptt_tone.hpp"

#include <SDL.h>

#include <cstdint>
#include <mutex>
#include <vector>

namespace {

struct ToneOutput {
  std::mutex mutex;
  SDL_AudioDeviceID device = 0;

};

ToneOutput& toneOutput() {
  static ToneOutput output;
  return output;
}

bool ensureDevice(ToneOutput& output) {
  // The cue may play before the capture/playback backends have initialized
  // SDL's audio subsystem. Initialize it on demand instead of latching a
  // single failed attempt, so a later PTT can recover once audio is ready.
  if (SDL_WasInit(SDL_INIT_AUDIO) == 0) {
    SDL_SetMainReady();
    (void)SDL_InitSubSystem(SDL_INIT_AUDIO);
  }
  if (output.device != 0) {
    return true;
  }
  SDL_AudioSpec desired{};
  desired.freq = 48000;
  desired.format = AUDIO_S16SYS;
  desired.channels = 1;
  desired.samples = 512;
  SDL_AudioSpec obtained{};
  const SDL_AudioDeviceID device =
      SDL_OpenAudioDevice(nullptr, 0, &desired, &obtained, 0);
  if (device == 0) {
    return false;
  }
  if (obtained.freq != 48000 || obtained.format != AUDIO_S16SYS ||
      obtained.channels != 1) {
    SDL_CloseAudioDevice(device);
    return false;
  }
  output.device = device;
  return true;
}

}  // namespace

void svx::macos::playPttTone() {
  ToneOutput& output = toneOutput();
  std::lock_guard<std::mutex> lock(output.mutex);
  if (!ensureDevice(output)) {
    return;
  }
  const std::vector<std::int16_t> pcm = makePttTonePcm();
  const Uint32 bytes = static_cast<Uint32>(pcm.size() * sizeof(std::int16_t));
  if (SDL_GetQueuedAudioSize(output.device) > bytes) {
    SDL_ClearQueuedAudio(output.device);
  }
  if (SDL_QueueAudio(output.device, pcm.data(), bytes) == 0) {
    SDL_PauseAudioDevice(output.device, 0);
  }
}
