#pragma once
#include "xex_decrypt_stage.hpp"
#include <utility>

namespace alliance::runtime {

// Composes the fail-closed decrypt stage with the format-specific extraction
// continuation (Normal/LZX, Basic, or raw image). The continuation is called
// only after a provider succeeds; callers should supply a validated XEX metadata
// record and an implementation with authentic XEX page semantics.
enum class XexPipelineStatus : uint8_t {
  Success, NotEncrypted, DecryptFailure, ExtractionFailure
};

template <typename Continue>
XexPipelineStatus RunEncryptedXexPipeline(
    const XexEncryptionMetadata& metadata,
    const std::vector<uint8_t>& fileBytes,
    const XexDecryptProvider& decrypt,
    Continue&& continueExtraction) {
  std::vector<uint8_t> decrypted;
  const auto stage = RunXexDecryptStage(metadata, fileBytes, decrypt, decrypted);
  if (stage.status == XexDecryptStageStatus::NotEncrypted)
    return XexPipelineStatus::NotEncrypted;
  if (stage.status != XexDecryptStageStatus::Success)
    return XexPipelineStatus::DecryptFailure;
  try {
    return std::forward<Continue>(continueExtraction)(decrypted)
        ? XexPipelineStatus::Success : XexPipelineStatus::ExtractionFailure;
  } catch (...) {
    return XexPipelineStatus::ExtractionFailure;
  }
}
} // namespace alliance::runtime
