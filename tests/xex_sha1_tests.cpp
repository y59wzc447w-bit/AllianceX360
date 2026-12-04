#include "../src/xex_sha1.hpp"

#include <array>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <string>
#include <vector>

static std::string toHex(const std::array<uint8_t, 20>& digest) {
  static constexpr char hex[] = "0123456789abcdef";
  std::string result;
  for (uint8_t b : digest) {
    result.push_back(hex[b >> 4]);
    result.push_back(hex[b & 15]);
  }
  return result;
}

static bool check(const uint8_t* input, size_t size, const char* expected) {
  std::array<uint8_t, 20> digest{};
  if (!alliance::runtime::ComputeSha1(input, size, digest)) return false;
  const std::string actual = toHex(digest);
  if (actual != expected) {
    std::cerr << "SHA-1 mismatch (length " << size << "): " << actual
              << " expected " << expected << "\\n";
    return false;
  }
  return true;
}

static bool checkText(const char* input, const char* expected) {
  return check(reinterpret_cast<const uint8_t*>(input), std::strlen(input), expected);
}

static bool checkRepeatedA(size_t size, const char* expected) {
  const std::vector<uint8_t> input(size, static_cast<uint8_t>('a'));
  return check(input.data(), input.size(), expected);
}

int main() {
  if (!checkText("", "da39a3ee5e6b4b0d3255bfef95601890afd80709")) return 1;
  if (!checkText("abc", "a9993e364706816aba3e25717850c26c9cd0d89d")) return 2;
  if (!checkText("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq",
                 "84983e441c3bd26ebaae4aa1f95129e5e54670f1")) return 3;

  // Padding and block-boundary regression vectors (repeated 'a').
  if (!checkRepeatedA(55, "c1c8bbdc22796e28c0e15163d20899b65621d65a")) return 4;
  if (!checkRepeatedA(56, "c2db330f6083854c99d4b5bfb6e8f29f201be699")) return 5;
  if (!checkRepeatedA(63, "03f09f5b158a7a8cdad920bddc29b81c18a551f5")) return 6;
  if (!checkRepeatedA(64, "0098ba824b5c16427bd7a1122a5a442a25ec644d")) return 7;
  if (!checkRepeatedA(65, "11655326c708d70319be2610e8a57d9a5b959d3b")) return 8;
  if (!checkRepeatedA(1000, "291e9a6c66994949b57ba5e650361e98fc36b1ba")) return 9;

  std::array<uint8_t, 20> digest{};
  if (alliance::runtime::ComputeSha1(nullptr, 1, digest)) return 10;
  if (!alliance::runtime::ComputeSha1(nullptr, 0, digest) ||
      toHex(digest) != "da39a3ee5e6b4b0d3255bfef95601890afd80709") return 11;

  std::cout << "SHA-1 known-answer and block-boundary tests passed\\n";
  return 0;
}
