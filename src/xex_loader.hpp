#pragma once

#include "xex_lzx.hpp"
#include "xex_lzx_mspack.hpp"
#include "xex_normal.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace alliance::runtime {

// XEX2 Normal/LZX loading pipeline for already-decrypted container bytes.
// Validates the hash-linked Normal block chain, strips chunk framing, then
// decompresses the resulting CAB-style LZX stream. Output is transactional:
// callers retain their previous image on any framing/decompression failure.
// Retail XEX encryption/key acquisition remains the responsibility of the
// platform security layer and is intentionally not bypassed here.
inline bool LoadXexNormalLzxImage(
    const std::vector<uint8_t>& decryptedContainer,
    uint32_t firstBlockSize,
    const std::array<uint8_t, 20>& firstBlockHash,
    uint32_t windowBits,
    std::vector<uint8_t>& image,
    size_t maxOutputBytes = 256u * 1024u * 1024u,
    size_t expectedOutputBytes = 0) {
  if (maxOutputBytes == 0)
    return false;

  std::vector<uint8_t> lzxStream;
  if (!ExtractXexNormalLzxStream(decryptedContainer, firstBlockSize,
                                 firstBlockHash, lzxStream, maxOutputBytes))
    return false;

  std::vector<uint8_t> stagedImage;
  const bool decoded = expectedOutputBytes
      ? DecodeLzxWithMspack(lzxStream, windowBits, expectedOutputBytes,
                            stagedImage, maxOutputBytes)
      : DecodeLzxStreamPayload(lzxStream, windowBits, stagedImage,
                               maxOutputBytes);
  if (!decoded || stagedImage.empty() ||
      stagedImage.size() > maxOutputBytes ||
      (expectedOutputBytes && stagedImage.size() != expectedOutputBytes))
    return false;

  image.swap(stagedImage);
  return true;
}

}  // namespace alliance::runtime
