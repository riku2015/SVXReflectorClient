#pragma once

#include <memory>
#include <string>

class AudioRx;
class AudioTx;

class AudioInputBackend {
 public:
  virtual ~AudioInputBackend() = default;

  virtual void startCapture() = 0;
  virtual bool stopCapture() noexcept = 0;
  virtual int errorCode() const noexcept = 0;
  virtual std::string errorMessage() const = 0;
};

class AudioOutputBackend {
 public:
  virtual ~AudioOutputBackend() = default;

  virtual bool isStarted() const noexcept = 0;
  virtual bool startPlayback() noexcept = 0;
  virtual void setOutputMuted(bool muted) noexcept { (void)muted; }
  virtual void setHistoryPlaybackOwnsOutput(bool owns_output) noexcept { (void)owns_output; }
  virtual int errorCode() const noexcept = 0;
  virtual std::string errorMessage() const = 0;
};

std::unique_ptr<AudioInputBackend> createAudioInputBackend(AudioTx& transmitter);
std::unique_ptr<AudioOutputBackend> createAudioOutputBackend(AudioRx& receiver);
