#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>

namespace voice_history_detail {

// Streaming 48 kHz mono signed-int16 history playback; not thread-safe.
class TempoProcessor final {
 public:
  static constexpr std::size_t kMaxBufferedSamples = 48000 * 30;
  TempoProcessor();
  ~TempoProcessor();
  TempoProcessor(TempoProcessor&&) noexcept;
  TempoProcessor& operator=(TempoProcessor&&) noexcept;
  TempoProcessor(const TempoProcessor&) = delete;
  TempoProcessor& operator=(const TempoProcessor&) = delete;

  bool push(const std::int16_t* samples, std::size_t count);
  std::size_t read(std::int16_t* output, std::size_t capacity);
  std::size_t available() const noexcept;
  bool validSpeed(double speed) noexcept;
  // A valid speed change after finish() is accepted but does not alter queued output.
  bool setSpeed(double speed) noexcept;
  // finish() closes input and flushes Sonic once; drain with read().
  bool finish() noexcept;
  // stop/reset discard all queued/input PCM and reopen the stream.
  void stop() noexcept;
  void reset() noexcept;
  bool error() const noexcept;

 private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

}  // namespace voice_history_detail
