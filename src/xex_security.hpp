#pragma once

#include "xex_sha1.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <vector>

namespace alliance::runtime {

struct XexPageDescriptor {
  uint32_t pageCount = 0;
  uint32_t sectionType = 0;
  std::array<uint8_t, 20> hash{};
};

// Parses the fixed 24-byte big-endian XEX2 security page-descriptor records.
// Unknown section types are preserved. This validates record structure only.
inline bool ParseXexPageDescriptors(
    const std::vector<uint8_t>& bytes, uint32_t count,
    std::vector<XexPageDescriptor>& descriptors,
    std::array<uint32_t, 4>& pageCountsByType,
    uint32_t& totalPages) {
  descriptors.clear();
  pageCountsByType.fill(0);
  totalPages = 0;
  if (count > 65536 || bytes.size() != static_cast<size_t>(count) * 24)
    return false;

  try {
    descriptors.reserve(count);
    for (uint32_t i = 0; i < count; ++i) {
      const uint8_t* raw = bytes.data() + static_cast<size_t>(i) * 24;
      const uint32_t info = (uint32_t(raw[0]) << 24) |
                            (uint32_t(raw[1]) << 16) |
                            (uint32_t(raw[2]) << 8) | uint32_t(raw[3]);
      XexPageDescriptor item{};
      item.pageCount = info >> 4;
      item.sectionType = info & 0x0fu;
      if (!item.pageCount || item.pageCount > UINT32_MAX - totalPages) {
        descriptors.clear();
        pageCountsByType.fill(0);
        totalPages = 0;
        return false;
      }
      for (size_t j = 0; j < item.hash.size(); ++j)
        item.hash[j] = raw[4 + j];
      totalPages += item.pageCount;
      if (item.sectionType < pageCountsByType.size())
        pageCountsByType[item.sectionType] += item.pageCount;
      descriptors.push_back(item);
    }
  } catch (...) {
    descriptors.clear();
    pageCountsByType.fill(0);
    totalPages = 0;
    return false;
  }
  return true;
}

// Verifies the hypervisor-style SHA-1 chain over the decompressed PE image.
// For each descriptor: SHA1(page bytes, zero-padded to its declared page
// length, followed by the exact 24-byte descriptor) must equal the current
// expected digest. The descriptor's stored hash becomes the next expected
// digest. pageSize must be the XEX-declared 4 KiB or 64 KiB page size.
inline bool VerifyXexPageDescriptorChain(
    const std::vector<uint8_t>& image,
    const std::vector<XexPageDescriptor>& descriptors,
    const std::array<uint8_t, 20>& imageHash,
    uint32_t pageSize) {
  if (descriptors.empty() || (pageSize != 0x1000 && pageSize != 0x10000) ||
      image.empty())
    return false;

  uint64_t totalPages = 0;
  for (const auto& descriptor : descriptors) {
    if (!descriptor.pageCount || descriptor.pageCount > 0x0FFFFFFFu)
      return false;
    totalPages += descriptor.pageCount;
    if (totalPages > std::numeric_limits<size_t>::max() / pageSize)
      return false;
  }

  const size_t declaredImageSize = static_cast<size_t>(totalPages) * pageSize;
  const size_t roundedImageSize =
      image.size() > std::numeric_limits<size_t>::max() - (pageSize - 1)
          ? 0
          : ((image.size() + pageSize - 1) / pageSize) * pageSize;
  // Descriptors cover the image rounded up to a page boundary, never an
  // arbitrary amount of attacker-controlled padding.
  if (!roundedImageSize || declaredImageSize != roundedImageSize)
    return false;

  std::array<uint8_t, 20> expected = imageHash;
  size_t imageOffset = 0;
  try {
    for (const auto& descriptor : descriptors) {
      const size_t descriptorLength =
          static_cast<size_t>(descriptor.pageCount) * pageSize;
      const size_t available =
          imageOffset < image.size()
              ? std::min(descriptorLength, image.size() - imageOffset)
              : 0;
      std::vector<uint8_t> hashInput;
      if (descriptorLength > hashInput.max_size() - 24)
        return false;
      hashInput.reserve(descriptorLength + 24);
      if (available)
        hashInput.insert(hashInput.end(), image.begin() + imageOffset,
                         image.begin() + imageOffset + available);
      hashInput.resize(descriptorLength, 0);

      const uint32_t info =
          (descriptor.pageCount << 4) | (descriptor.sectionType & 0x0fu);
      hashInput.push_back(static_cast<uint8_t>(info >> 24));
      hashInput.push_back(static_cast<uint8_t>(info >> 16));
      hashInput.push_back(static_cast<uint8_t>(info >> 8));
      hashInput.push_back(static_cast<uint8_t>(info));
      hashInput.insert(hashInput.end(), descriptor.hash.begin(),
                       descriptor.hash.end());

      std::array<uint8_t, 20> computed{};
      if (!ComputeSha1(hashInput.data(), hashInput.size(), computed) ||
          computed != expected)
        return false;
      expected = descriptor.hash;
      imageOffset += available;
    }
  } catch (...) {
    return false;
  }
  return imageOffset == image.size();
}


// Verifies the hash-linked container blocks used by XEX2 Normal/LZX
// compression. The caller must pass the already-decrypted image stream and
// the first block's size/hash from FILE_FORMAT_INFO. This validates framing
// and integrity only; it does not decompress the LZX payload. If supplied,
// consumedBytes receives the end of the verified chain; trailing container
// padding is left to the caller to validate according to its file context.
inline bool VerifyXexNormalBlockChain(
    const std::vector<uint8_t>& decryptedData,
    uint32_t firstBlockSize,
    const std::array<uint8_t, 20>& firstBlockHash,
    size_t* consumedBytes = nullptr) {
  if (consumedBytes)
    *consumedBytes = 0;
  if (decryptedData.empty() || firstBlockSize < 26)
    return false;

  size_t offset = 0;
  size_t blockSize = firstBlockSize;
  std::array<uint8_t, 20> expectedHash = firstBlockHash;

  while (true) {
    if (blockSize < 26 || offset > decryptedData.size() ||
        blockSize > decryptedData.size() - offset)
      return false;
    const size_t blockEnd = offset + blockSize;

    std::array<uint8_t, 20> computedHash{};
    if (!ComputeSha1(decryptedData.data() + offset, blockSize, computedHash) ||
        computedHash != expectedHash)
      return false;

    const uint8_t* block = decryptedData.data() + offset;
    const uint32_t nextBlockSize =
        (uint32_t(block[0]) << 24) | (uint32_t(block[1]) << 16) |
        (uint32_t(block[2]) << 8) | uint32_t(block[3]);
    std::array<uint8_t, 20> nextBlockHash{};
    for (size_t i = 0; i < nextBlockHash.size(); ++i)
      nextBlockHash[i] = block[4 + i];

    // Validate the 16-bit big-endian chunk framing after the 24-byte
    // next-block descriptor. A zero-sized chunk terminates this block.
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
      if (chunkSize > blockEnd - cursor)
        return false;
      cursor += chunkSize;
    }
    if (!terminated)
      return false;

    offset = blockEnd;
    if (!nextBlockSize) {
      if (consumedBytes)
        *consumedBytes = offset;
      return true;
    }

    if (nextBlockSize < 26 || offset >= decryptedData.size() ||
        nextBlockSize > decryptedData.size() - offset)
      return false;
    blockSize = nextBlockSize;
    expectedHash = nextBlockHash;
  }
}

}  // namespace alliance::runtime
