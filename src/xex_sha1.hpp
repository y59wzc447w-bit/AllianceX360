#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>

namespace alliance::runtime {

inline uint32_t Sha1RotateLeft(uint32_t value, unsigned count) {
  return (value << count) | (value >> (32u - count));
}

// Computes the SHA-1 digest of an in-memory byte range.
// This primitive does not define or validate XEX-specific hash coverage.
inline bool ComputeSha1(const uint8_t* data, size_t size,
                        std::array<uint8_t, 20>& digest) {
  if (!data && size != 0) return false;

  uint32_t h0 = 0x67452301u, h1 = 0xEFCDAB89u;
  uint32_t h2 = 0x98BADCFEu, h3 = 0x10325476u, h4 = 0xC3D2E1F0u;
  auto process = [&](const uint8_t* block) {
    uint32_t w[80]{};
    for (unsigned i = 0; i < 16; ++i) {
      const size_t p = static_cast<size_t>(i) * 4;
      w[i] = (uint32_t(block[p]) << 24) | (uint32_t(block[p + 1]) << 16) |
             (uint32_t(block[p + 2]) << 8) | uint32_t(block[p + 3]);
    }
    for (unsigned i = 16; i < 80; ++i)
      w[i] = Sha1RotateLeft(w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1);
    uint32_t a = h0, b = h1, c = h2, d = h3, e = h4;
    for (unsigned i = 0; i < 80; ++i) {
      uint32_t f, k;
      if (i < 20) { f = (b & c) | ((~b) & d); k = 0x5A827999u; }
      else if (i < 40) { f = b ^ c ^ d; k = 0x6ED9EBA1u; }
      else if (i < 60) { f = (b & c) | (b & d) | (c & d); k = 0x8F1BBCDCu; }
      else { f = b ^ c ^ d; k = 0xCA62C1D6u; }
      const uint32_t temp = Sha1RotateLeft(a, 5) + f + e + k + w[i];
      e = d; d = c; c = Sha1RotateLeft(b, 30); b = a; a = temp;
    }
    h0 += a; h1 += b; h2 += c; h3 += d; h4 += e;
  };

  size_t offset = 0;
  while (size - offset >= 64) { process(data + offset); offset += 64; }
  uint8_t tail[128]{};
  const size_t remaining = size - offset;
  if (remaining) std::memcpy(tail, data + offset, remaining);
  tail[remaining] = 0x80;
  const size_t padded = remaining < 56 ? 64 : 128;
  const uint64_t bitLength = static_cast<uint64_t>(size) * 8u;
  for (unsigned i = 0; i < 8; ++i)
    tail[padded - 1 - i] = static_cast<uint8_t>(bitLength >> (i * 8));
  process(tail);
  if (padded == 128) process(tail + 64);

  const uint32_t words[5] = {h0, h1, h2, h3, h4};
  for (unsigned i = 0; i < 5; ++i)
    for (unsigned j = 0; j < 4; ++j)
      digest[i * 4 + j] = static_cast<uint8_t>(words[i] >> (24 - j * 8));
  return true;
}

}  // namespace alliance::runtime
