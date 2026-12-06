#pragma once

#include "xex_security.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <vector>

namespace alliance::runtime {

// Validates the hash-linked XEX2 Normal container, then removes its block and
// chunk framing to produce the single CAB-style LZX bitstream. This does not
// decompress LZX; the caller must provide already-decrypted container bytes.
// maxOutputBytes bounds allocation when processing untrusted XEX input.
inline bool ExtractXexNormalLzxStream(
    const std::vector<uint8_t>& decryptedData, uint32_t firstBlockSize,
    const std::array<uint8_t, 20>& firstBlockHash,
    std::vector<uint8_t>& lzxStream,
    size_t maxOutputBytes = 256u * 1024u * 1024u) {
  lzxStream.clear();

  if (maxOutputBytes == 0)
    return false;

  size_t verifiedBytes = 0;
  if (!VerifyXexNormalBlockChain(decryptedData, firstBlockSize,
                                 firstBlockHash, &verifiedBytes))
    return false;

  std::vector<uint8_t> extracted;
  try {
    size_t offset = 0;
    size_t blockSize = firstBlockSize;
    while (true) {
      if (blockSize < 26 || offset > verifiedBytes ||
          blockSize > verifiedBytes - offset)
        return false;

      const size_t blockEnd = offset + blockSize;
      const uint8_t* block = decryptedData.data() + offset;
      const uint32_t nextBlockSize =
          (uint32_t(block[0]) << 24) | (uint32_t(block[1]) << 16) |
          (uint32_t(block[2]) << 8) | uint32_t(block[3]);

      size_t cursor = offset + 24;
      bool terminated = false;
      while (cursor + 2 <= blockEnd) {
        const uint16_t chunkSize =
            static_cast<uint16_t>((uint16_t(decryptedData[cursor]) << 8) |
                                  uint16_t(decryptedData[cursor + 1]));
        cursor += 2;
        if (!chunkSize) {
          terminated = true;
          break;
        }
        if (chunkSize > blockEnd - cursor ||
            chunkSize > maxOutputBytes - extracted.size())
          return false;
        extracted.insert(extracted.end(),
                         decryptedData.begin() + cursor,
                         decryptedData.begin() + cursor + chunkSize);
        cursor += chunkSize;
      }

      if (!terminated)
        return false;

      offset = blockEnd;
      if (!nextBlockSize)
        break;
      blockSize = nextBlockSize;
    }
  } catch (...) {
    return false;
  }

  if (extracted.empty())
    return false;
  lzxStream.swap(extracted);
  return true;
}

}  // namespace alliance::runtime
