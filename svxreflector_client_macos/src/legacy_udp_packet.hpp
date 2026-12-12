#pragma once

#include <cstddef>
#include <cstdint>
#include <limits>
#include <stdexcept>
#include <vector>

namespace LegacyUdpPacket {

constexpr uint16_t kHeartbeat = 1;
constexpr uint16_t kAudio = 101;
constexpr uint16_t kFlushSamples = 102;
constexpr uint16_t kAllSamplesFlushed = 103;

inline void appendU16(std::vector<uint8_t>& output, uint16_t value) {
  output.push_back(static_cast<uint8_t>((value >> 8) & 0xff));
  output.push_back(static_cast<uint8_t>(value & 0xff));
}

inline std::vector<uint8_t> makeControl(uint16_t type, uint16_t client_id,
                                        uint16_t sequence) {
  if (type != kHeartbeat && type != kFlushSamples) {
    throw std::invalid_argument("Unsupported legacy UDP control type");
  }
  std::vector<uint8_t> packet;
  packet.reserve(6);
  appendU16(packet, type);
  appendU16(packet, client_id);
  appendU16(packet, sequence);
  return packet;
}

inline std::vector<uint8_t> makeAudio(uint16_t client_id, uint16_t sequence,
                                      const uint8_t* encoded,
                                      size_t encoded_size) {
  if (encoded == nullptr || encoded_size == 0 ||
      encoded_size > std::numeric_limits<uint16_t>::max()) {
    throw std::invalid_argument("Invalid legacy UDP audio payload");
  }
  std::vector<uint8_t> packet;
  packet.reserve(8 + encoded_size);
  appendU16(packet, kAudio);
  appendU16(packet, client_id);
  appendU16(packet, sequence);
  appendU16(packet, static_cast<uint16_t>(encoded_size));
  packet.insert(packet.end(), encoded, encoded + encoded_size);
  return packet;
}

}  // namespace LegacyUdpPacket
