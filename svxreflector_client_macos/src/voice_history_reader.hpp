#pragma once
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace voice_history_detail {
class OggOpusReader {
 public:
  OggOpusReader();
  ~OggOpusReader();
  OggOpusReader(OggOpusReader&&) noexcept;
  OggOpusReader& operator=(OggOpusReader&&) noexcept;
  OggOpusReader(const OggOpusReader&) = delete;
  OggOpusReader& operator=(const OggOpusReader&) = delete;
  bool open(const std::string& path, std::string& error);
  bool read(std::vector<int16_t>& pcm, size_t max_samples, bool& eos, std::string& error);
 private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};
}
