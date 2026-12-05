#pragma once

#include "xex_crypto.hpp"
#include "xex_decrypt_stage.hpp"
#include "xex_key_material.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace alliance::runtime {

// Uses an explicitly supplied, already-unwrapped 128-bit XEX image/session
// key. No console master keys are embedded and no key derivation is attempted.
// CBC state is continuous across Basic-compression data blocks, matching the
// XEX loader's block-stream semantics.
inline XexDecryptProvider MakeXexAesCbcProvider(
    const alliance::crypto::XexImageKey& imageKey) {
  return [&imageKey](const XexEncryptionMetadata& metadata,
                     const std::vector<uint8_t>& input,
                     std::vector<uint8_t>& output) -> bool {
    const auto* key = imageKey.get();
    if (!key || metadata.encryptionType != 1 ||
        metadata.compressionType > 2 ||
        !metadata.regionBoundsValidated ||
        metadata.encryptedRegionOffset > input.size() ||
        metadata.encryptedRegionSize > input.size() - metadata.encryptedRegionOffset ||
        metadata.encryptedRegionSize == 0)
      return false;

    const size_t regionOffset = static_cast<size_t>(metadata.encryptedRegionOffset);
    const size_t regionSize = static_cast<size_t>(metadata.encryptedRegionSize);
    const size_t regionEnd = regionOffset + regionSize;
    std::vector<uint8_t> staged;
    try { staged = input; } catch (...) { return false; }

    std::array<uint8_t, 16> iv{};
    if (metadata.compressionType == 1) {
      size_t cursor = regionOffset;
      for (const auto& block : metadata.basicBlocks) {
        const size_t dataSize = block.dataSize;
        if ((dataSize & 15u) != 0 || cursor > regionEnd ||
            dataSize > regionEnd - cursor)
          return false;
        if (dataSize) {
          std::vector<uint8_t> plain;
          if (!alliance::crypto::Aes128Cbc::decrypt(
                  input.data() + cursor, dataSize, *key, iv, plain))
            return false;
          // CBC's next IV is the final ciphertext block, not the plaintext.
          std::copy_n(input.data() + cursor + dataSize - iv.size(),
                      iv.size(), iv.begin());
          std::copy(plain.begin(), plain.end(), staged.begin() + cursor);
        }
        cursor += dataSize;
      }
      if (cursor != regionEnd)
        return false;
    } else {
      if ((regionSize & 15u) != 0)
        return false;
      std::vector<uint8_t> plain;
      if (!alliance::crypto::Aes128Cbc::decrypt(
              input.data() + regionOffset, regionSize, *key, iv, plain))
        return false;
      std::copy(plain.begin(), plain.end(), staged.begin() + regionOffset);
    }

    output.swap(staged);
    return true;
  };
}

// XEX2 Devkit ImageKey unwrap. The XEX2 Devkit wrapping key is the
// all-zero 128-bit key used by the open-source Xenia XEX2 loader. The
// encrypted 16-byte ImageKey is AES-128-CBC decrypted with a zero IV, then the resulting
// per-image key is consumed by the existing CBC payload provider.
// Retail wrapping is intentionally not inferred or attempted here.
inline bool UnwrapXex2DevkitImageKey(
    const std::array<uint8_t,16>& encryptedImageKey,
    alliance::crypto::XexImageKey& imageKey) {
  const std::array<uint8_t,16> devkitWrappingKey{};
  std::vector<uint8_t> plaintext;
  const std::array<uint8_t,16> zeroIv{};
  if (!alliance::crypto::Aes128Cbc::decrypt(
          encryptedImageKey.data(), encryptedImageKey.size(),
          devkitWrappingKey, zeroIv, plaintext) || plaintext.size() != 16)
    return false;
  std::array<uint8_t,16> unwrapped{};
  std::copy(plaintext.begin(), plaintext.end(), unwrapped.begin());
  const bool assigned=imageKey.assign(unwrapped);
  SecureZeroMemory(unwrapped.data(),unwrapped.size());
  SecureZeroMemory(plaintext.data(),plaintext.size());
  return assigned;
}

} // namespace alliance::runtime
