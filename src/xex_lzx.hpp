#pragma once

#include <cstddef>
#include <cstdint>
#include <array>
#include <vector>

namespace alliance::runtime {

// LZX stores bits most-significant first within little-endian 16-bit words.
class LzxBitReader {
 public:
  explicit LzxBitReader(const std::vector<uint8_t>& bytes) : bytes_(bytes) {}

  bool readBits(uint32_t count, uint32_t& value) {
    value = 0;
    if (count > 32)
      return false;
    for (uint32_t i = 0; i < count; ++i) {
      if (!bitsRemaining_ && !loadWord())
        return false;
      value = (value << 1) |
              ((word_ >> (bitsRemaining_ - 1)) & 1u);
      --bitsRemaining_;
    }
    return true;
  }

  bool alignToWord() {
    bitsRemaining_ = 0;
    return true;
  }

  bool readAlignedDword(uint32_t& value) {
    value = 0;
    if (bitsRemaining_ != 0 || offset_ > bytes_.size() ||
        bytes_.size() - offset_ < 4)
      return false;
    value = uint32_t(bytes_[offset_]) |
            (uint32_t(bytes_[offset_ + 1]) << 8) |
            (uint32_t(bytes_[offset_ + 2]) << 16) |
            (uint32_t(bytes_[offset_ + 3]) << 24);
    offset_ += 4;
    return true;
  }

  bool readAlignedBytes(size_t count, std::vector<uint8_t>& output) {
    if (bitsRemaining_ != 0 || offset_ > bytes_.size() ||
        count > bytes_.size() - offset_)
      return false;
    output.assign(bytes_.begin() + static_cast<std::ptrdiff_t>(offset_),
                  bytes_.begin() + static_cast<std::ptrdiff_t>(offset_ + count));
    offset_ += count;
    return true;
  }

  bool skipAlignedByte() {
    if (bitsRemaining_ != 0 || offset_ >= bytes_.size())
      return false;
    ++offset_;
    return true;
  }

  size_t byteOffset() const { return offset_; }

 private:
  bool loadWord() {
    if (offset_ > bytes_.size() || bytes_.size() - offset_ < 2)
      return false;
    word_ = uint32_t(bytes_[offset_]) |
            (uint32_t(bytes_[offset_ + 1]) << 8);
    offset_ += 2;
    bitsRemaining_ = 16;
    return true;
  }

  const std::vector<uint8_t>& bytes_;
  size_t offset_ = 0;
  uint32_t word_ = 0;
  uint32_t bitsRemaining_ = 0;
};

struct LzxStreamHeader {
  bool hasIntelTransform = false;
  uint32_t intelFileSize = 0;
  uint32_t firstBlockType = 0;
  uint32_t firstBlockLength = 0;
};

// Reads the LZX stream's Intel-transform flag and first block header.
// This is deliberately not a decompressor: Huffman trees, match decoding,
// window history, and the optional Intel E8 transform are separate stages.
inline bool ParseLzxStreamHeader(const std::vector<uint8_t>& bytes,
                                 LzxStreamHeader& header) {
  header = {};
  LzxBitReader reader(bytes);
  uint32_t value = 0;

  if (!reader.readBits(1, value))
    return false;
  header.hasIntelTransform = value != 0;

  if (header.hasIntelTransform) {
    uint32_t high = 0, low = 0;
    if (!reader.readBits(16, high) || !reader.readBits(16, low))
      return false;
    header.intelFileSize = (high << 16) | low;
  }

  if (!reader.readBits(3, header.firstBlockType) ||
      !reader.readBits(16, value))
    return false;
  header.firstBlockLength = value;

  if (!reader.readBits(8, value))
    return false;
  header.firstBlockLength = (header.firstBlockLength << 8) | value;

  // LZX block types: 1=verbatim, 2=aligned offset, 3=uncompressed.
  if (header.firstBlockType < 1 || header.firstBlockType > 3 ||
      header.firstBlockLength == 0)
    return false;
  return true;
}


struct LzxUncompressedBlock {
  std::array<uint32_t, 3> recentOffsets{};
  std::vector<uint8_t> data;
};

// Decodes exactly the first LZX block when it is uncompressed. The LZX
// stream header and block header are parsed first; the bitstream is then
// aligned to a 16-bit boundary before the three little-endian R registers.
// Odd-length raw blocks carry one alignment byte after their payload.
// This intentionally does not decode subsequent blocks or Huffman blocks.
inline bool DecodeFirstLzxUncompressedBlock(
    const std::vector<uint8_t>& bytes, LzxUncompressedBlock& block,
    size_t maxOutputBytes = 256u * 1024u * 1024u) {
  block = {};
  LzxStreamHeader header{};
  if (!ParseLzxStreamHeader(bytes, header) || header.firstBlockType != 3 ||
      header.firstBlockLength > maxOutputBytes)
    return false;

  LzxBitReader reader(bytes);
  uint32_t value = 0;
  if (!reader.readBits(1, value))
    return false;
  if (value) {
    uint32_t ignoredHigh = 0, ignoredLow = 0;
    if (!reader.readBits(16, ignoredHigh) ||
        !reader.readBits(16, ignoredLow))
      return false;
  }
  uint32_t type = 0, highLength = 0, lowLength = 0;
  if (!reader.readBits(3, type) ||
      !reader.readBits(16, highLength) ||
      !reader.readBits(8, lowLength) || type != 3 ||
      ((highLength << 8) | lowLength) != header.firstBlockLength)
    return false;
  reader.alignToWord();

  for (uint32_t& offset : block.recentOffsets) {
    if (!reader.readAlignedDword(offset)) {
      block = {};
      return false;
    }
  }
  if (!reader.readAlignedBytes(header.firstBlockLength, block.data)) {
    block = {};
    return false;
  }
  if ((header.firstBlockLength & 1u) && !reader.skipAlignedByte()) {
    block = {};
    return false;
  }
  return true;
}

}  // namespace alliance::runtime
