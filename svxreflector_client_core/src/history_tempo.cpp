#include "history_tempo.hpp"

#include "sonic.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <deque>
#include <limits>
#include <vector>

namespace voice_history_detail {
struct TempoProcessor::Impl {
  sonicStream stream = sonicCreateStream(48000, 1);
  std::deque<std::int16_t> output;
  bool failed = stream == nullptr;
  bool ended = false;
  bool sonicUsed = false;
  double speed = 1.0;
  ~Impl() { if (stream) sonicDestroyStream(stream); }
  void collect() {
    std::array<short, 4096> temp{};
    while (sonicSamplesAvailable(stream) > 0) {
      const int n = sonicReadShortFromStream(stream, temp.data(), static_cast<int>(temp.size()));
      if (n <= 0 || output.size() + static_cast<std::size_t>(n) > TempoProcessor::kMaxBufferedSamples) { failed = true; return; }
      output.insert(output.end(), temp.begin(), temp.begin() + n);
    }
  }
};

TempoProcessor::TempoProcessor() : impl_(new Impl) {}
TempoProcessor::~TempoProcessor() = default;
TempoProcessor::TempoProcessor(TempoProcessor&&) noexcept = default;
TempoProcessor& TempoProcessor::operator=(TempoProcessor&&) noexcept = default;
bool TempoProcessor::validSpeed(double speed) noexcept {
  return speed == 0.75 || speed == 1.0 || speed == 1.5 || speed == 2.0;
}
bool TempoProcessor::setSpeed(double speed) noexcept {
  if (!impl_ || impl_->failed || !validSpeed(speed)) return false;
  // After EOF, valid changes are harmless and accepted: drained output is immutable.
  if (impl_->ended) { impl_->speed = speed; return true; }
  impl_->speed = speed;
  sonicSetPitch(impl_->stream, 1.0f);
  sonicSetRate(impl_->stream, 1.0f);
  sonicSetSpeed(impl_->stream, static_cast<float>(speed));
  return true;
}
bool TempoProcessor::push(const std::int16_t* samples, std::size_t count) {
  if (!impl_ || impl_->failed || impl_->ended || (count && !samples) || count > kMaxBufferedSamples || count > static_cast<std::size_t>(std::numeric_limits<int>::max())) return false;
  if (count == 0) return true;
  if (impl_->speed == 1.0 && !impl_->sonicUsed) {
    if (impl_->output.size() + count > kMaxBufferedSamples) { impl_->failed = true; return false; }
    try { impl_->output.insert(impl_->output.end(), samples, samples + count); }
    catch (...) { impl_->failed = true; return false; }
    return true;
  }
  impl_->sonicUsed = true;
  if (!sonicWriteShortToStream(impl_->stream, samples, static_cast<int>(count))) { impl_->failed = true; return false; }
  try { impl_->collect(); }
  catch (...) { impl_->failed = true; }
  return !impl_->failed;
}
std::size_t TempoProcessor::read(std::int16_t* out, std::size_t capacity) {
  if (!impl_ || impl_->failed || (capacity && !out)) return 0;
  const std::size_t n = std::min(capacity, impl_->output.size());
  for (std::size_t i = 0; i < n; ++i) { out[i] = impl_->output.front(); impl_->output.pop_front(); }
  return n;
}
std::size_t TempoProcessor::available() const noexcept { return impl_ ? impl_->output.size() : 0; }
bool TempoProcessor::finish() noexcept {
  if (!impl_ || impl_->failed) return false;
  if (!impl_->ended) {
    try {
      if (impl_->sonicUsed && !sonicFlushStream(impl_->stream)) { impl_->failed = true; return false; }
      if (impl_->sonicUsed) impl_->collect();
      impl_->ended = true;
    } catch (...) { impl_->failed = true; return false; }
  }
  return !impl_->failed;
}
void TempoProcessor::stop() noexcept { reset(); }
void TempoProcessor::reset() noexcept {
  try { impl_.reset(new Impl); }
  catch (...) {
    if (impl_) { impl_->output.clear(); impl_->failed = true; impl_->ended = true; }
  }
}
bool TempoProcessor::error() const noexcept { return !impl_ || impl_->failed; }
}  // namespace voice_history_detail
