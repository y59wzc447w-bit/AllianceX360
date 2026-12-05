#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <vector>

namespace alliance::runtime {

// Format metadata is parsed separately from cryptographic policy. In particular,
// encryptionType != 0 is a signal that encrypted content exists, not a cipher ID.
struct XexBasicBlockInfo { uint32_t dataSize = 0; uint32_t zeroSize = 0; };

struct XexEncryptionMetadata {
  uint32_t encryptionType = 0;
  uint32_t compressionType = 0;
  uint64_t encryptedRegionOffset = 0;
  uint64_t encryptedRegionSize = 0;
  std::vector<XexBasicBlockInfo> basicBlocks;
  bool regionBoundsValidated = false;

  bool encrypted() const noexcept { return encryptionType != 0; }
};

enum class XexDecryptStageStatus : uint8_t {
  Success,
  NotEncrypted,
  MissingKeyProvider,
  UnsupportedEncryptionType,
  InvalidRegion,
  DecryptFailed,
  OutputRejected
};

struct XexDecryptStageResult {
  XexDecryptStageStatus status = XexDecryptStageStatus::InvalidRegion;
  size_t outputBytes = 0;
};

// The caller owns XEX-specific key acquisition, page/cipher semantics, and
// authentication/integrity policy. The callback receives the full XEX file and
// must return a same-sized copy with only the validated encrypted region
// transformed. Keeping offsets stable lets later stages safely extract the
// decrypted container without losing headers or security metadata.
using XexDecryptProvider = std::function<bool(
    const XexEncryptionMetadata&, const std::vector<uint8_t>& input,
    std::vector<uint8_t>& plaintext)>;

inline XexDecryptStageResult RunXexDecryptStage(
    const XexEncryptionMetadata& metadata,
    const std::vector<uint8_t>& input,
    const XexDecryptProvider& provider,
    std::vector<uint8_t>& output) {
  if (!metadata.encrypted())
    return {XexDecryptStageStatus::NotEncrypted, 0};
  if (!metadata.regionBoundsValidated ||
      metadata.encryptedRegionOffset > input.size() ||
      metadata.encryptedRegionSize > input.size() - metadata.encryptedRegionOffset ||
      metadata.encryptedRegionSize == 0)
    return {XexDecryptStageStatus::InvalidRegion, 0};
  if (!provider)
    return {XexDecryptStageStatus::MissingKeyProvider, 0};

  std::vector<uint8_t> staged;
  try {
    if (!provider(metadata, input, staged))
      return {XexDecryptStageStatus::DecryptFailed, 0};
  } catch (...) {
    return {XexDecryptStageStatus::DecryptFailed, 0};
  }
  if (staged.size() != input.size())
    return {XexDecryptStageStatus::OutputRejected, 0};
  const size_t bytes = staged.size();
  output.swap(staged);
  return {XexDecryptStageStatus::Success, bytes};
}

} // namespace alliance::runtime
