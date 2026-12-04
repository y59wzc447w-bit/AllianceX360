#include "../src/xex_sha1.hpp"

#include <array>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <string>

static bool check(const char* input, const char* expected) {
  std::array<uint8_t, 20> digest{};
  if (!alliance::runtime::ComputeSha1(
          reinterpret_cast<const uint8_t*>(input), std::strlen(input), digest))
    return false;
  static constexpr char hex[] = "0123456789abcdef";
  std::string actual;
  for (uint8_t b : digest) { actual.push_back(hex[b >> 4]); actual.push_back(hex[b & 15]); }
  if (actual != expected) {
    std::cerr << "SHA-1 mismatch: " << actual << "\n";
    return false;
  }
  return true;
}

int main() {
  if (!check("", "da39a3ee5e6b4b0d3255bfef95601890afd80709")) return 1;
  if (!check("abc", "a9993e364706816aba3e25717850c26c9cd0d89d")) return 2;
  if (!check("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq",
             "84983e441c3bd26ebaae4aa1f95129e5e54670f1")) return 3;
  std::array<uint8_t, 20> digest{};
  if (alliance::runtime::ComputeSha1(nullptr, 1, digest)) return 4;
  std::cout << "SHA-1 known-answer tests passed\n";
  return 0;
}
