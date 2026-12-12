#include "protocol_core.hpp"

#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

void require(bool condition, const std::string& message) {
  if (!condition) {
    throw std::runtime_error(message);
  }
}

template <typename Function>
void requireThrows(Function&& function, const std::string& message) {
  try {
    function();
  } catch (const std::runtime_error&) {
    return;
  }
  throw std::runtime_error(message);
}

}  // namespace

int main() {
  using namespace svx::protocol;

  const std::vector<uint8_t> expected_version = {0, 5, 0, 1, 0, 0};
  const auto version = makeV1ProtocolVersionMessage();
  require(version == expected_version, "V1 version frame payload changed");
  require(messageType(version) == kMsgProtoVer, "V1 message type was decoded incorrectly");
  require(frameDescription(version) == "MsgProtoVer (type=5, payload=6 bytes)",
          "Frame description was formatted incorrectly");

  const std::vector<uint8_t> digest(20, 0xa5);
  const auto auth_response = makeV1AuthResponseMessage("DEMO1", digest);
  MessageReader auth_reader(auth_response);
  require(messageType(auth_response) == kMsgAuthResponse,
          "V1 auth response message type changed");
  require(auth_reader.readString() == "DEMO1",
          "V1 auth response callsign was encoded incorrectly");
  require(auth_reader.readByteVector() == digest && auth_reader.remaining() == 0,
          "V1 auth response digest was encoded incorrectly");
  requireThrows([&]() { (void)makeV1AuthResponseMessage("DEMO1", {1, 2, 3}); },
                "Invalid V1 HMAC-SHA1 digest was accepted");

  const auto udp_heartbeat = makeV1UdpHeartbeatMessage(0x1234, 0xabcd);
  require(udp_heartbeat ==
              std::vector<uint8_t>({0, 1, 0x12, 0x34, 0xab, 0xcd}),
          "V1 UDP heartbeat header was encoded incorrectly");
  const std::vector<uint8_t> opus_payload = {0x55, 0xaa, 0x01};
  const auto udp_audio = makeV1UdpAudioMessage(
      0x1234, 0xabcd, opus_payload.data(), opus_payload.size());
  require(udp_audio == std::vector<uint8_t>(
                           {0, 101, 0x12, 0x34, 0xab, 0xcd, 0, 3,
                            0x55, 0xaa, 0x01}),
          "V1 UDP audio packet was encoded incorrectly");
  const auto udp_flush = makeV1UdpFlushMessage(0x1234, 0xabcd);
  require(udp_flush ==
              std::vector<uint8_t>({0, 102, 0x12, 0x34, 0xab, 0xcd}),
          "V1 UDP flush packet was encoded incorrectly");
  requireThrows(
      [&]() { (void)makeV1UdpAudioMessage(0x1234, 0xabcd, nullptr, 0); },
      "Invalid V1 UDP audio payload was accepted");

  std::vector<uint8_t> server_info;
  appendU16(server_info, kMsgServerInfo);
  appendU16(server_info, 7);
  appendU16(server_info, 42);
  appendU16(server_info, 2);
  appendString(server_info, "NODE1");
  appendString(server_info, "NODE2");
  appendU16(server_info, 1);
  appendString(server_info, "OPUS");
  MessageReader reader(server_info);
  require(reader.readU16() == 7, "ServerInfo reserved field changed");
  require(reader.readU16() == 42, "ServerInfo client ID was decoded incorrectly");
  require(reader.readStringVector() == std::vector<std::string>{"NODE1", "NODE2"},
          "ServerInfo node list was decoded incorrectly");
  require(reader.readStringVector() == std::vector<std::string>{"OPUS"},
          "ServerInfo codec list was decoded incorrectly");
  require(reader.remaining() == 0, "ServerInfo parser left trailing bytes");

  const std::vector<uint8_t> error_payload = {0, 13, 0, 3, 'b', 'a', 'd'};
  require(errorMessage(error_payload) == "bad", "Error payload was decoded incorrectly");
  requireThrows([&]() { expectType(error_payload, kMsgAuthOk, "login"); },
                "Reflector error was not rejected by expectType");
  requireThrows([&]() { (void)messageType({0}); },
                "Truncated message type was accepted");
  requireThrows([&]() {
    MessageReader truncated({0, 1, 0, 4, 'x'});
    (void)truncated.readByteVector();
  }, "Truncated byte vector was accepted");

  const auto node_info = makeNodeInfo({1, 2, 3}, {4, 5});
  require(messageType(node_info) == kMsgNodeInfo, "NodeInfo type was incorrect");
  MessageReader node_reader(node_info);
  require(node_reader.readByteVector() == std::vector<uint8_t>{1, 2, 3},
          "NodeInfo IV bytes were encoded incorrectly");
  require(node_reader.readByteVector() == std::vector<uint8_t>{4, 5},
          "NodeInfo key bytes were encoded incorrectly");
  require(node_reader.readString() == "{}", "NodeInfo metadata was encoded incorrectly");
  require(node_reader.remaining() == 0, "NodeInfo parser left trailing bytes");

  require(isForwardSequence16(0, 65535), "Sequence wraparound was rejected");
  require(!isForwardSequence16(10, 10), "Repeated sequence was accepted");
  require(!isForwardSequence16(9, 10), "Backward sequence was accepted");

  std::cout << "Portable protocol core test passed.\n";
  return 0;
}
