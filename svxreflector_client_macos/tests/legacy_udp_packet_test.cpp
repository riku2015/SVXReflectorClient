#include "legacy_udp_packet.hpp"

#include <cstdint>
#include <iostream>
#include <stdexcept>
#include <vector>

int main() {
  const uint8_t opus_payload[] = {0xab, 0xcd, 0xef};
  const std::vector<uint8_t> expected_audio = {
      0x00, 0x65, 0x12, 0x34, 0xff, 0xfe, 0x00, 0x03, 0xab, 0xcd, 0xef};
  const auto audio = LegacyUdpPacket::makeAudio(
      0x1234, 0xfffe, opus_payload, sizeof(opus_payload));
  if (audio != expected_audio) {
    throw std::runtime_error("Legacy UDP audio packet encoding is incorrect");
  }

  const std::vector<uint8_t> expected_flush = {
      0x00, 0x66, 0x12, 0x34, 0xff, 0xff};
  const auto flush = LegacyUdpPacket::makeControl(
      LegacyUdpPacket::kFlushSamples, 0x1234, 0xffff);
  if (flush != expected_flush) {
    throw std::runtime_error("Legacy UDP flush packet encoding is incorrect");
  }

  const std::vector<uint8_t> expected_heartbeat = {
      0x00, 0x01, 0x12, 0x34, 0x00, 0x00};
  const auto heartbeat = LegacyUdpPacket::makeControl(
      LegacyUdpPacket::kHeartbeat, 0x1234, 0);
  if (heartbeat != expected_heartbeat) {
    throw std::runtime_error("Legacy UDP heartbeat packet encoding is incorrect");
  }

  std::cout << "Legacy UDP TX packet test passed.\n";
  return 0;
}
