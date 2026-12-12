#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace svx::protocol {

inline constexpr uint16_t kMsgHeartbeat = 1;
inline constexpr uint16_t kMsgProtoVer = 5;
inline constexpr uint16_t kMsgAuthChallenge = 10;
inline constexpr uint16_t kMsgAuthResponse = 11;
inline constexpr uint16_t kMsgAuthOk = 12;
inline constexpr uint16_t kMsgError = 13;
inline constexpr uint16_t kMsgStartEncryptionRequest = 14;
inline constexpr uint16_t kMsgStartEncryption = 15;
inline constexpr uint16_t kMsgClientCert = 18;
inline constexpr uint16_t kMsgCAInfo = 19;
inline constexpr uint16_t kMsgServerInfo = 100;
inline constexpr uint16_t kMsgNodeList = 101;
inline constexpr uint16_t kMsgTalkerStart = 104;
inline constexpr uint16_t kMsgTalkerStop = 105;
inline constexpr uint16_t kMsgNodeInfo = 111;
inline constexpr uint16_t kMsgStartUdpEncryption = 114;
inline constexpr uint16_t kMsgUdpHeartbeat = 1;
inline constexpr uint16_t kMsgUdpAudio = 101;
inline constexpr uint16_t kMsgUdpFlushSamples = 102;
inline constexpr uint16_t kMsgUdpAllSamplesFlushed = 103;

class MessageReader final {
 public:
  explicit MessageReader(const std::vector<uint8_t>& payload);

  uint16_t readU16();
  std::string readString();
  std::vector<std::string> readStringVector();
  std::vector<uint8_t> readByteVector();
  size_t remaining() const;

 private:
  void require(size_t size) const;

  const std::vector<uint8_t>& payload_;
  size_t offset_ = 2;
};

void appendU16(std::vector<uint8_t>& output, uint16_t value);
void appendU32(std::vector<uint8_t>& output, uint32_t value);
void appendVector(std::vector<uint8_t>& output,
                  const std::vector<uint8_t>& value);
void appendString(std::vector<uint8_t>& output, const std::string& value);

uint16_t messageType(const std::vector<uint8_t>& payload);
const char* messageTypeName(uint16_t type);
std::string frameDescription(const std::vector<uint8_t>& payload);
std::string errorMessage(const std::vector<uint8_t>& payload);
void expectType(const std::vector<uint8_t>& payload, uint16_t expected,
                const std::string& stage);

std::vector<uint8_t> makeV1ProtocolVersionMessage();
std::vector<uint8_t> makeV1AuthResponseMessage(
    const std::string& callsign, const std::vector<uint8_t>& hmac_sha1_digest);
std::vector<uint8_t> makeV1UdpHeartbeatMessage(uint16_t client_id,
                                               uint16_t sequence);
std::vector<uint8_t> makeV1UdpAudioMessage(uint16_t client_id,
                                           uint16_t sequence,
                                           const uint8_t* opus_payload,
                                           size_t opus_size);
std::vector<uint8_t> makeV1UdpFlushMessage(uint16_t client_id,
                                           uint16_t sequence);
std::vector<uint8_t> makeNodeInfo(const std::vector<uint8_t>& iv_rand,
                                  const std::vector<uint8_t>& key);
bool isForwardSequence16(uint16_t sequence, uint16_t previous_sequence);

}  // namespace svx::protocol
