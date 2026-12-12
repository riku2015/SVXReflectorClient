#include "protocol_core.hpp"

#include <stdexcept>

namespace svx::protocol {

MessageReader::MessageReader(const std::vector<uint8_t>& payload)
    : payload_(payload) {}

uint16_t MessageReader::readU16() {
  require(2);
  const uint16_t value = static_cast<uint16_t>(
      (static_cast<uint16_t>(payload_[offset_]) << 8) |
      static_cast<uint16_t>(payload_[offset_ + 1]));
  offset_ += 2;
  return value;
}

std::string MessageReader::readString() {
  const size_t size = readU16();
  require(size);
  std::string value(payload_.begin() + offset_, payload_.begin() + offset_ + size);
  offset_ += size;
  return value;
}

std::vector<std::string> MessageReader::readStringVector() {
  const size_t count = readU16();
  if (count > 4096) {
    throw std::runtime_error("Reflector sent an unreasonable list size");
  }
  std::vector<std::string> values;
  values.reserve(count);
  for (size_t i = 0; i < count; ++i) {
    values.push_back(readString());
  }
  return values;
}

std::vector<uint8_t> MessageReader::readByteVector() {
  const size_t size = readU16();
  require(size);
  std::vector<uint8_t> value(payload_.begin() + offset_,
                             payload_.begin() + offset_ + size);
  offset_ += size;
  return value;
}

size_t MessageReader::remaining() const { return payload_.size() - offset_; }

void MessageReader::require(size_t size) const {
  if (offset_ > payload_.size() || size > payload_.size() - offset_) {
    throw std::runtime_error("Reflector sent a truncated message");
  }
}

void appendU16(std::vector<uint8_t>& output, uint16_t value) {
  output.push_back(static_cast<uint8_t>((value >> 8) & 0xff));
  output.push_back(static_cast<uint8_t>(value & 0xff));
}

void appendU32(std::vector<uint8_t>& output, uint32_t value) {
  output.push_back(static_cast<uint8_t>((value >> 24) & 0xff));
  output.push_back(static_cast<uint8_t>((value >> 16) & 0xff));
  output.push_back(static_cast<uint8_t>((value >> 8) & 0xff));
  output.push_back(static_cast<uint8_t>(value & 0xff));
}

void appendVector(std::vector<uint8_t>& output,
                  const std::vector<uint8_t>& value) {
  if (value.size() > UINT16_MAX) {
    throw std::runtime_error("Protocol byte vector is too large");
  }
  appendU16(output, static_cast<uint16_t>(value.size()));
  output.insert(output.end(), value.begin(), value.end());
}

void appendString(std::vector<uint8_t>& output, const std::string& value) {
  if (value.size() > UINT16_MAX) {
    throw std::runtime_error("Protocol string is too large");
  }
  appendU16(output, static_cast<uint16_t>(value.size()));
  output.insert(output.end(), value.begin(), value.end());
}

uint16_t messageType(const std::vector<uint8_t>& payload) {
  if (payload.size() < 2) {
    throw std::runtime_error("Reflector sent a truncated message");
  }
  return static_cast<uint16_t>((static_cast<uint16_t>(payload[0]) << 8) |
                               static_cast<uint16_t>(payload[1]));
}

const char* messageTypeName(uint16_t type) {
  switch (type) {
    case kMsgHeartbeat: return "MsgHeartbeat";
    case kMsgProtoVer: return "MsgProtoVer";
    case 6: return "MsgProtoVerDowngrade";
    case kMsgAuthChallenge: return "MsgAuthChallenge";
    case kMsgAuthResponse: return "MsgAuthResponse";
    case kMsgAuthOk: return "MsgAuthOk";
    case kMsgError: return "MsgError";
    case kMsgStartEncryptionRequest: return "MsgStartEncryptionRequest";
    case kMsgStartEncryption: return "MsgStartEncryption";
    case 16: return "MsgClientCsrRequest";
    case 17: return "MsgClientCsr";
    case kMsgClientCert: return "MsgClientCert";
    case kMsgCAInfo: return "MsgCAInfo";
    case 20: return "MsgCABundleRequest";
    case 21: return "MsgCABundle";
    case kMsgServerInfo: return "MsgServerInfo";
    case kMsgTalkerStart: return "MsgTalkerStart";
    case kMsgTalkerStop: return "MsgTalkerStop";
    case kMsgNodeList: return "MsgNodeList";
    case kMsgNodeInfo: return "MsgNodeInfo";
    case kMsgStartUdpEncryption: return "MsgStartUdpEncryption";
    default: return "UnknownMessage";
  }
}

std::string frameDescription(const std::vector<uint8_t>& payload) {
  const uint16_t type = messageType(payload);
  return std::string(messageTypeName(type)) + " (type=" +
         std::to_string(type) + ", payload=" +
         std::to_string(payload.size()) + " bytes)";
}

std::string errorMessage(const std::vector<uint8_t>& payload) {
  if (payload.size() < 4) {
    return "malformed error message";
  }
  const size_t size = (static_cast<size_t>(payload[2]) << 8) | payload[3];
  if (size > payload.size() - 4) {
    return "malformed error message";
  }
  return std::string(payload.begin() + 4, payload.begin() + 4 + size);
}

void expectType(const std::vector<uint8_t>& payload, uint16_t expected,
                const std::string& stage) {
  const uint16_t actual = messageType(payload);
  if (actual == kMsgError) {
    throw std::runtime_error(stage + ": reflector error: " + errorMessage(payload));
  }
  if (actual != expected) {
    throw std::runtime_error(stage + ": expected " + messageTypeName(expected) +
                             ", got " + messageTypeName(actual) + " (" +
                             std::to_string(actual) + ")");
  }
}

std::vector<uint8_t> makeV1ProtocolVersionMessage() {
  std::vector<uint8_t> payload;
  appendU16(payload, kMsgProtoVer);
  appendU16(payload, 1);
  appendU16(payload, 0);
  return payload;
}

std::vector<uint8_t> makeV1AuthResponseMessage(
    const std::string& callsign, const std::vector<uint8_t>& hmac_sha1_digest) {
  if (hmac_sha1_digest.size() != 20) {
    throw std::runtime_error("V1 HMAC-SHA1 response must contain 20 bytes");
  }
  std::vector<uint8_t> payload;
  appendU16(payload, kMsgAuthResponse);
  appendString(payload, callsign);
  appendVector(payload, hmac_sha1_digest);
  return payload;
}

std::vector<uint8_t> makeV1UdpHeartbeatMessage(uint16_t client_id,
                                               uint16_t sequence) {
  std::vector<uint8_t> payload;
  appendU16(payload, kMsgUdpHeartbeat);
  appendU16(payload, client_id);
  appendU16(payload, sequence);
  return payload;
}

std::vector<uint8_t> makeV1UdpAudioMessage(uint16_t client_id,
                                           uint16_t sequence,
                                           const uint8_t* opus_payload,
                                           size_t opus_size) {
  if (opus_payload == nullptr || opus_size == 0 || opus_size > UINT16_MAX) {
    throw std::runtime_error("Invalid V1 UDP OPUS payload");
  }
  std::vector<uint8_t> packet;
  packet.reserve(8 + opus_size);
  appendU16(packet, kMsgUdpAudio);
  appendU16(packet, client_id);
  appendU16(packet, sequence);
  appendU16(packet, static_cast<uint16_t>(opus_size));
  packet.insert(packet.end(), opus_payload, opus_payload + opus_size);
  return packet;
}

std::vector<uint8_t> makeV1UdpFlushMessage(uint16_t client_id,
                                           uint16_t sequence) {
  std::vector<uint8_t> packet;
  packet.reserve(6);
  appendU16(packet, kMsgUdpFlushSamples);
  appendU16(packet, client_id);
  appendU16(packet, sequence);
  return packet;
}

std::vector<uint8_t> makeNodeInfo(const std::vector<uint8_t>& iv_rand,
                                  const std::vector<uint8_t>& key) {
  std::vector<uint8_t> payload;
  appendU16(payload, kMsgNodeInfo);
  appendVector(payload, iv_rand);
  appendVector(payload, key);
  appendString(payload, "{}");
  return payload;
}

bool isForwardSequence16(uint16_t sequence, uint16_t previous_sequence) {
  const uint16_t distance = static_cast<uint16_t>(sequence - previous_sequence);
  return distance != 0 && distance < 0x8000;
}

}  // namespace svx::protocol
