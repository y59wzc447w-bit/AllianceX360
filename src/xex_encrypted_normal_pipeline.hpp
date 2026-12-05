#pragma once

#include "xex_decrypt_pipeline.hpp"
#include "xex_loader.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace alliance::runtime {

// Connects the validated decrypt stage to the existing Normal/LZX loader.
// The provider must return the complete decrypted Normal container (not just
// the encrypted byte slice), because block hashes and framing are verified
// against the full container. This is an integration seam: cipher/key/page
// semantics remain provider-owned and are not guessed here.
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
      metadata, fileBytes, decrypt, [&](const std::vector<uint8_t>& container) {
        return LoadXexNormalLzxImage(container, firstBlockSize, firstBlockHash,
                                     windowBits, stagedImage, maxOutputBytes);
      });
  if (status == XexPipelineStatus::Success)
    image.swap(stagedImage);
  return status;
}

} // namespace alliance::runtime
