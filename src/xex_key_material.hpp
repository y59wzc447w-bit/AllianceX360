#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string_view>

namespace alliance::crypto {

// Explicitly supplied 128-bit image key. This is key-material plumbing only:
// it does not derive retail/devkit keys or imply a particular XEX page cipher.
enum class XexImageKeyParseStatus : uint8_t { NotConfigured, InvalidFormat, Ready };

class XexImageKey {
  std::array<uint8_t, 16> bytes_{};
  bool valid_ = false;

  static uint8_t nibble(char c) {
    if (c >= '0' && c <= '9') return static_cast<uint8_t>(c - '0');
    if (c >= 'a' && c <= 'f') return static_cast<uint8_t>(c - 'a' + 10);
    if (c >= 'A' && c <= 'F') return static_cast<uint8_t>(c - 'A' + 10);
    return 0xff;
  }
  void wipe() noexcept {
    volatile uint8_t* p = bytes_.data();
    for (size_t i = 0; i < bytes_.size(); ++i) p[i] = 0;
    valid_ = false;
  }

public:
  XexImageKey() = default;
  XexImageKey(const XexImageKey&) = delete;
  XexImageKey& operator=(const XexImageKey&) = delete;
  XexImageKey(XexImageKey&& other) noexcept : bytes_(other.bytes_), valid_(other.valid_) {
    other.wipe();
  }
  XexImageKey& operator=(XexImageKey&& other) noexcept {
    if (this != &other) {
      wipe();
      bytes_ = other.bytes_;
      valid_ = other.valid_;
      other.wipe();
    }
    return *this;
  }
  ~XexImageKey() { wipe(); }

  // Accept exactly 32 hexadecimal characters (no prefixes or separators).
  bool parseHex(std::string_view text) noexcept {
    wipe();
    if (text.size() != 32) return false;
    for (size_t i = 0; i < bytes_.size(); ++i) {
      const uint8_t hi = nibble(text[i * 2]);
      const uint8_t lo = nibble(text[i * 2 + 1]);
      if (hi == 0xff || lo == 0xff) {
        wipe();
        return false;
      }
      bytes_[i] = static_cast<uint8_t>((hi << 4) | lo);
    }
    valid_ = true;
    return true;
  }

  bool assign(const std::array<uint8_t, 16>& bytes) noexcept {
    wipe();
    bytes_ = bytes;
    valid_ = true;
    return true;
  }

  bool valid() const noexcept { return valid_; }
  const std::array<uint8_t, 16>* get() const noexcept {
    return valid_ ? &bytes_ : nullptr;
  }
};

// Distinguish an absent setting from malformed key material. Failed parses
// leave the destination key wiped and invalid.
inline XexImageKeyParseStatus ParseXexImageKeySetting(std::string_view value,
                                                       XexImageKey& key) noexcept {
  if (value.empty()) {
    key.parseHex({});
    return XexImageKeyParseStatus::NotConfigured;
  }
  return key.parseHex(value) ? XexImageKeyParseStatus::Ready
                             : XexImageKeyParseStatus::InvalidFormat;
}

} // namespace alliance::crypto
