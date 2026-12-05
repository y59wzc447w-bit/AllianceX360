#include "../src/xex_key_material.hpp"
#include <iostream>
#include <string_view>

int main() {
  alliance::crypto::XexImageKey key;
  if (key.valid() || key.get()) return 1;
  if (!key.parseHex("00112233445566778899aAbBcCdDeEfF") || !key.valid() || !key.get()) return 2;
  if (key.parseHex("001122") || key.valid() || key.get()) return 3;
  if (key.parseHex("00112233445566778899aabbccddeefg") || key.valid()) return 4;
  if (!key.parseHex("00112233445566778899aabbccddeeff") || !key.valid()) return 5;
  if (alliance::crypto::ParseXexImageKeySetting("", key) != alliance::crypto::XexImageKeyParseStatus::NotConfigured || key.valid()) return 6;
  if (alliance::crypto::ParseXexImageKeySetting("bad", key) != alliance::crypto::XexImageKeyParseStatus::InvalidFormat || key.valid()) return 7;
  if (alliance::crypto::ParseXexImageKeySetting("00112233445566778899aabbccddeeff", key) != alliance::crypto::XexImageKeyParseStatus::Ready || !key.valid()) return 8;
  std::cout << "XEX explicit key-material validation tests passed\\n";
  return 0;
}
