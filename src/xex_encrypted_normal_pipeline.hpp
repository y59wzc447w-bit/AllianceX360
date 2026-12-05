#pragma once

#include "xex_decrypt_pipeline.hpp"
#include "xex_loader.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace alliance::runtime {

// Connects the validated decrypt stage to the existing Normal/LZX loader.
// The provider returns a same-sized XEX copy with the validated encrypted
// region decrypted. This adapter extracts that region before validating the
// Normal block chain. Cipher/key/page semantics remain provider-owned.
inline XexPipelineStatus RunEncryptedXexNormalLzxPipeline(
    const XexEncryptionMetadata& metadata,
    const std::vector<uint8_t>& fileBytes,
    const XexDecryptProvider& decrypt,
    uint32_t firstBlockSize,
    const std::array<uint8_t, 20>& firstBlockHash,
    uint32_t windowBits,
    std::vector<uint8_t>& image,
    size_t maxOutputBytes = 256u * 1024u * 1024u) {
  std::vector<uint8_t> stagedImage;
  const auto status = RunEncryptedXexPipeline(
      metadata, fileBytes, decrypt, [&](const std::vector<uint8_t>& decryptedFile) {
        if (metadata.encryptedRegionOffset > decryptedFile.size() ||
            metadata.encryptedRegionSize > decryptedFile.size() - metadata.encryptedRegionOffset ||
            metadata.encryptedRegionSize > maxOutputBytes)
          return false;
        const auto begin = decryptedFile.begin() + static_cast<std::ptrdiff_t>(metadata.encryptedRegionOffset);
        const auto end = begin + static_cast<std::ptrdiff_t>(metadata.encryptedRegionSize);
        std::vector<uint8_t> container(begin, end);
        return LoadXexNormalLzxImage(container, firstBlockSize, firstBlockHash,
                                     windowBits, stagedImage, maxOutputBytes);
      });
  if (status == XexPipelineStatus::Success)
    image.swap(stagedImage);
  return status;
}

} // namespace alliance::runtime
