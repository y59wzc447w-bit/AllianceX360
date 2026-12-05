#pragma once

#include <cstddef>
#include <cstdint>
#include <array>
#include <algorithm>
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

    // A failed read must not leave the stream half-consumed. This matters
    // when callers probe optional fields or reject a truncated block.
    const size_t savedOffset = offset_;
    const uint32_t savedWord = word_;
    const uint32_t savedBitsRemaining = bitsRemaining_;
    uint32_t decoded = 0;
    for (uint32_t i = 0; i < count; ++i) {
      if (!bitsRemaining_ && !loadWord()) {
        offset_ = savedOffset;
        word_ = savedWord;
        bitsRemaining_ = savedBitsRemaining;
        return false;
      }
      decoded = (decoded << 1) |
                ((word_ >> (bitsRemaining_ - 1)) & 1u);
      --bitsRemaining_;
    }
    value = decoded;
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

  struct Checkpoint {
    size_t offset = 0;
    uint32_t word = 0;
    uint32_t bitsRemaining = 0;
  };

  Checkpoint checkpoint() const { return {offset_, word_, bitsRemaining_}; }
  void restore(const Checkpoint& state) {
    offset_ = state.offset;
    word_ = state.word;
    bitsRemaining_ = state.bitsRemaining;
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

// Canonical Huffman primitive for LZX code-length alphabets.
class LzxHuffmanTable {
 public:
  bool build(const std::vector<uint8_t>& lengths, uint32_t maxBits = 16) {
    counts_.assign(maxBits + 1, 0);
    firstCode_.assign(maxBits + 1, 0);
    firstSymbol_.assign(maxBits + 1, 0);
    symbols_.clear();
    if (lengths.empty() || maxBits == 0 || maxBits > 32) return false;
    uint32_t used = 0;
    for (uint8_t len : lengths) {
      if (len > maxBits) return false;
      if (len) { ++counts_[len]; ++used; }
    }
    if (!used) return false;
    uint64_t code = 0;
    uint32_t base = 0;
    for (uint32_t bits = 1; bits <= maxBits; ++bits) {
      code = (code + (bits > 1 ? counts_[bits - 1] : 0)) << 1;
      if (code + counts_[bits] > (uint64_t(1) << bits)) return false;
      firstCode_[bits] = static_cast<uint32_t>(code);
      firstSymbol_[bits] = base;
      base += counts_[bits];
    }
    symbols_.reserve(used);
    for (uint32_t bits = 1; bits <= maxBits; ++bits)
      for (uint32_t sym = 0; sym < lengths.size(); ++sym)
        if (lengths[sym] == bits) symbols_.push_back(sym);
    maxBits_ = maxBits;
    return symbols_.size() == used;
  }

  bool decode(LzxBitReader& reader, uint32_t& symbol) const {
    if (symbols_.empty()) return false;
    uint32_t code = 0;
    for (uint32_t bits = 1; bits <= maxBits_; ++bits) {
      uint32_t bit = 0;
      if (!reader.readBits(1, bit)) return false;
      code = (code << 1) | bit;
      const uint32_t first = firstCode_[bits], count = counts_[bits];
      if (code >= first && code - first < count) {
        const uint64_t index = uint64_t(firstSymbol_[bits]) + code - first;
        if (index >= symbols_.size()) return false;
        symbol = symbols_[static_cast<size_t>(index)];
        return true;
      }
    }
    return false;
  }
 private:
  uint32_t maxBits_ = 0;
  std::vector<uint32_t> counts_, firstCode_, firstSymbol_, symbols_;
};

 
// Reads an LZX pretree and expands a code-length range using the LZX
// run-length symbols (17/18 = zero runs, 19 = repeated delta).
inline bool DecodeLzxCodeLengths(LzxBitReader& reader,
                                std::vector<uint8_t>& lengths,
                                size_t first, size_t last) {
  if (first > last || last > lengths.size()) return false;
  std::vector<uint8_t> pretreeLengths(20);
  uint32_t value = 0;
  for (auto& len : pretreeLengths) {
    if (!reader.readBits(4, value)) return false;
    len = static_cast<uint8_t>(value);
  }
  LzxHuffmanTable pretree;
  if (!pretree.build(pretreeLengths, 16)) return false;

  size_t pos = first;
  while (pos < last) {
    uint32_t sym = 0;
    if (!pretree.decode(reader, sym)) return false;
    if (sym <= 16) {
      lengths[pos] = static_cast<uint8_t>((lengths[pos] + 17u - sym) % 17u);
      ++pos;
    } else if (sym == 17 || sym == 18) {
      uint32_t extra = 0;
      const uint32_t runBase = sym == 17 ? 4u : 20u;
      const uint32_t extraBits = sym == 17 ? 4u : 5u;
      if (!reader.readBits(extraBits, extra)) return false;
      const size_t run = runBase + extra;
      if (run > last - pos) return false;
      std::fill(lengths.begin() + static_cast<std::ptrdiff_t>(pos),
                lengths.begin() + static_cast<std::ptrdiff_t>(pos + run), 0);
      pos += run;
    } else if (sym == 19) {
      // The repeat count bit precedes the repeated delta symbol in LZX.
      uint32_t extra = 0, delta = 0;
      if (!reader.readBits(1, extra) || !pretree.decode(reader, delta) ||
          delta > 16) return false;
      const size_t run = 4u + extra;
      if (run > last - pos) return false;
      const uint8_t decoded =
          static_cast<uint8_t>((lengths[pos] + 17u - delta) % 17u);
      std::fill(lengths.begin() + static_cast<std::ptrdiff_t>(pos),
                lengths.begin() + static_cast<std::ptrdiff_t>(pos + run),
                decoded);
      pos += run;
    } else {
      return false;
    }
  }
  return true;
}


// Sliding LZX history window. Match copies deliberately read one byte at a
// time so overlapping back-references (distance 1, for example) expand correctly.
class LzxHistoryWindow {
 public:
  explicit LzxHistoryWindow(uint32_t windowBits)
      : capacity_(windowBits >= 15 && windowBits <= 21
                      ? (size_t(1) << windowBits)
                      : 0), ring_(capacity_, 0) {}

  bool valid() const { return capacity_ != 0; }
  size_t produced() const { return produced_; }
  size_t capacity() const { return capacity_; }

  bool appendLiteral(uint8_t value, size_t outputLimit) {
    if (!valid() || produced_ >= outputLimit) return false;
    ring_[produced_ % capacity_] = value;
    ++produced_;
    return true;
  }

  bool copyMatch(uint32_t distance, size_t length, size_t outputLimit,
                std::vector<uint8_t>& output) {
    if (!valid() || distance == 0 || distance > capacity_ ||
        distance > produced_ || length > outputLimit - std::min(outputLimit, produced_) ||
        length > output.max_size() - output.size())
      return false;
    for (size_t i = 0; i < length; ++i) {
      const uint8_t value = ring_[(produced_ - distance) % capacity_];
      ring_[produced_ % capacity_] = value;
      output.push_back(value);
      ++produced_;
    }
    return true;
  }

 private:
  size_t capacity_ = 0;
  std::vector<uint8_t> ring_;
  size_t produced_ = 0;
};

struct LzxBlockHeader {
  uint32_t type = 0;
  uint32_t length = 0;
  std::array<uint8_t, 8> alignedLengths{};
};

// Parses a block header and its optional ALIGNED offset tree. This consumes
// only the header/tree lengths; main and length trees are decoded separately.
inline bool ParseLzxBlockHeader(LzxBitReader& reader, uint32_t windowBits,
                                LzxBlockHeader& header) {
  header = {};
  const auto saved = reader.checkpoint();
  if (windowBits < 15 || windowBits > 21) return false;
  uint32_t type = 0, high = 0, low = 0;
  if (!reader.readBits(3, type) || !reader.readBits(16, high) ||
      !reader.readBits(8, low) || type < 1 || type > 3) {
    reader.restore(saved);
    return false;
  }
  const uint32_t length = (high << 8) | low;
  if (!length) {
    reader.restore(saved);
    return false;
  }
  header.type = type;
  header.length = length;
  if (type == 2) {
    for (auto& len : header.alignedLengths) {
      uint32_t value = 0;
      if (!reader.readBits(3, value)) {
        header = {};
        reader.restore(saved);
        return false;
      }
      len = static_cast<uint8_t>(value);
    }
    LzxHuffmanTable aligned;
    if (!aligned.build(std::vector<uint8_t>(header.alignedLengths.begin(),
                                             header.alignedLengths.end()), 7)) {
      header = {};
      reader.restore(saved);
      return false;
    }
  }
  return true;
}

inline bool BuildLzxMainAndLengthTrees(
    LzxBitReader& reader, uint32_t windowBits,
    std::vector<uint8_t>& mainLengths,
    std::vector<uint8_t>& lengthLengths) {
  if (windowBits < 15 || windowBits > 21) return false;
  const size_t positionSlots = 2u * windowBits - 2u;
  const size_t mainElements = 256u + 8u * positionSlots;
  const size_t lengthElements = 249u;
  std::vector<uint8_t> main(mainElements, 0), lengths(lengthElements, 0);
  if (!DecodeLzxCodeLengths(reader, main, 0, mainElements) ||
      !DecodeLzxCodeLengths(reader, lengths, 0, lengthElements))
    return false;
  LzxHuffmanTable mainTree, lengthTree;
  if (!mainTree.build(main, 16) || !lengthTree.build(lengths, 16))
    return false;
  mainLengths.swap(main);
  lengthLengths.swap(lengths);
  return true;
}

// LZX position slot base/extra-bit calculation (regular LZX windows).
// Slot tables follow the canonical recurrence: extraBits=0 for slots 0..3,
// floor(slot/2)-1 for 4..35, then 17 for extended slots.
inline bool GetLzxPositionSlot(uint32_t slot, uint32_t windowBits,
                               uint32_t& base, uint32_t& extraBits) {
  base = 0;
  extraBits = 0;
  if (windowBits < 15 || windowBits > 21) return false;
  const uint32_t slots = 2u * windowBits - 2u;
  if (slot >= slots) return false;
  uint64_t positionBase = 0;
  for (uint32_t i = 1; i <= slot; ++i) {
    uint32_t bits = 0;
    if (i < 4) bits = 0;
    else if (i < 36) bits = (i >> 1) - 1;
    else bits = 17;
    positionBase += uint64_t(1) << bits;
  }
  uint32_t bits = 0;
  if (slot < 4) bits = 0;
  else if (slot < 36) bits = (slot >> 1) - 1;
  else bits = 17;
  if (positionBase > UINT32_MAX) return false;
  base = static_cast<uint32_t>(positionBase);
  extraBits = bits;
  return true;
}

// Reconstructs a normal LZX match distance from its position slot and
// verbatim offset bits. Repeat-offset slots 0..2 are handled separately.
inline bool DecodeLzxMatchDistance(uint32_t slot, uint32_t windowBits,
                                  uint32_t verbatimBits,
                                  uint32_t& distance) {
  uint32_t base = 0, extra = 0;
  distance = 0;
  if (slot < 3 || !GetLzxPositionSlot(slot, windowBits, base, extra) ||
      extra > 17 || (extra < 32 && verbatimBits >= (1u << extra)))
    return false;
  const uint64_t value = uint64_t(base) - 2u + verbatimBits;
  if (value > UINT32_MAX) return false;
  distance = static_cast<uint32_t>(value);
  return true;
}

struct LzxCompressedBlockTrees {
  LzxHuffmanTable mainTree;
  LzxHuffmanTable lengthTree;
  LzxHuffmanTable alignedTree;
  std::vector<uint8_t> mainLengths;
  std::vector<uint8_t> lengthLengths;
};

// Decode all three code trees required by a compressed block. LZX reuses
// the previous main/length lengths across blocks, so callers may pass their
// retained arrays; this helper updates them transactionally on success.
inline bool DecodeLzxCompressedBlockTrees(
    LzxBitReader& reader, uint32_t windowBits, const LzxBlockHeader& blockHeader,
    std::vector<uint8_t>& retainedMainLengths,
    std::vector<uint8_t>& retainedLengthLengths,
    LzxCompressedBlockTrees& trees) {
  trees = {};
  const uint32_t blockType = blockHeader.type;
  if ((blockType != 1 && blockType != 2) ||
      windowBits < 15 || windowBits > 21)
    return false;
  const size_t slots = 2u * windowBits - 2u;
  const size_t mainCount = 256u + 8u * slots;
  constexpr size_t lengthCount = 249u;
  std::vector<uint8_t> main(mainCount, 0), lengths(lengthCount, 0);
  if (retainedMainLengths.size() == mainCount)
    main = retainedMainLengths;
  if (retainedLengthLengths.size() == lengthCount)
    lengths = retainedLengthLengths;

  const auto saved = reader.checkpoint();
  if (!DecodeLzxCodeLengths(reader, main, 0, 256) ||
      !DecodeLzxCodeLengths(reader, main, 256, mainCount) ||
      !DecodeLzxCodeLengths(reader, lengths, 0, lengthCount)) {
    reader.restore(saved);
    return false;
  }
  LzxHuffmanTable mainTree, lengthTree, alignedTree;
  if (!mainTree.build(main, 16) || !lengthTree.build(lengths, 16)) {
    reader.restore(saved);
    return false;
  }
  if (blockType == 2) {
    // ALIGNED lengths were already consumed by ParseLzxBlockHeader;
    // do not read them a second time after the main/length trees.
    const std::vector<uint8_t> aligned(blockHeader.alignedLengths.begin(),
                                       blockHeader.alignedLengths.end());
    if (!alignedTree.build(aligned, 7)) {
      reader.restore(saved);
      return false;
    }
  }
  trees.mainTree = std::move(mainTree);
  trees.lengthTree = std::move(lengthTree);
  trees.alignedTree = std::move(alignedTree);
  trees.mainLengths = main;
  trees.lengthLengths = lengths;
  retainedMainLengths.swap(main);
  retainedLengthLengths.swap(lengths);
  return true;
}

struct LzxMainSymbol {
  bool isLiteral = false;
  uint8_t literal = 0;
  uint32_t matchSymbol = 0;
};

// Decode one main-tree symbol and classify literal vs match. The reader is
// restored on malformed/truncated symbols, making this safe for block-level
// error handling and tests.
inline bool DecodeLzxMainSymbol(const LzxHuffmanTable& mainTree,
                                LzxBitReader& reader, uint32_t windowBits,
                                LzxMainSymbol& result) {
  result = {};
  if (windowBits < 15 || windowBits > 21) return false;
  const auto saved = reader.checkpoint();
  uint32_t symbol = 0;
  const uint32_t mainCount = 256u + 8u * (2u * windowBits - 2u);
  if (!mainTree.decode(reader, symbol) || symbol >= mainCount) {
    reader.restore(saved);
    return false;
  }
  if (symbol < 256u) {
    result.isLiteral = true;
    result.literal = static_cast<uint8_t>(symbol);
  } else {
    result.matchSymbol = symbol;
  }
  return true;
}

struct LzxMatchCode {
  uint32_t offsetSlot = 0;
  uint32_t primaryLength = 0;
};

// Main-tree match symbols encode (offset slot << 3) | primary length.
// The 3-bit length value 7 is extended by a secondary-tree footer.
// This helper only decodes the symbol fields; offset reconstruction and
// R0/R1/R2 state updates are intentionally caller-owned.
inline bool DecodeLzxMatchCode(uint32_t mainSymbol, uint32_t positionSlots,
                              LzxHuffmanTable const& lengthTree,
                              LzxBitReader& reader, LzxMatchCode& match) {
  match = {};
  if (mainSymbol < 256 || positionSlots == 0) return false;
  const uint32_t packed = mainSymbol - 256;
  const uint32_t slot = packed >> 3;
  const uint32_t primary = packed & 7u;
  if (slot >= positionSlots) return false;
  uint32_t length = primary;
  if (primary == 7u) {
    uint32_t footer = 0;
    if (!lengthTree.decode(reader, footer) || footer >= 249u) return false;
    length += footer;
  }
  match.offsetSlot = slot;
  match.primaryLength = length + 2u;
  return true;
}


// Stateful LZX repeated-offset registers. A regular decoded distance is
// supplied for slots >= 3; slots 0..2 select R0/R1/R2 without extra bits.
class LzxRecentOffsets {
 public:
  uint32_t r0() const { return offsets_[0]; }
  uint32_t r1() const { return offsets_[1]; }
  uint32_t r2() const { return offsets_[2]; }
  bool set(uint32_t r0, uint32_t r1, uint32_t r2) {
    if (!r0 || !r1 || !r2) return false;
    offsets_ = {{r0, r1, r2}};
    return true;
  }

  bool resolve(uint32_t slot, uint32_t regularDistance, uint32_t& distance) {
    distance = 0;
    if (slot > 2 && regularDistance == 0) return false;
    switch (slot) {
      case 0:
        distance = offsets_[0];
        break;
      case 1:
        distance = offsets_[1];
        offsets_[1] = offsets_[0];
        offsets_[0] = distance;
        break;
      case 2:
        distance = offsets_[2];
        offsets_[2] = offsets_[1];
        offsets_[1] = offsets_[0];
        offsets_[0] = distance;
        break;
      default:
        distance = regularDistance;
        offsets_[2] = offsets_[1];
        offsets_[1] = offsets_[0];
        offsets_[0] = distance;
        break;
    }
    return distance != 0;
  }

 private:
  std::array<uint32_t, 3> offsets_{{1, 1, 1}};
};

 
// End-to-end offset resolution for one decoded match symbol. Repeat slots
// consume no offset bits; regular slots read the slot's verbatim bits and
// update the R0/R1/R2 LRU registers only after a valid distance is obtained.
// Block-type-aware distance resolver. ALIGNED blocks split offsets with more
// than three extra bits into a verbatim high part and a 3-bit Huffman suffix.
inline bool ResolveLzxMatchDistance(uint32_t slot, uint32_t windowBits,
                                   uint32_t blockType,
                                   const LzxHuffmanTable& alignedTree,
                                   LzxBitReader& reader,
                                   LzxRecentOffsets& recent,
                                   uint32_t& distance) {
  distance = 0;
  if (blockType != 1 && blockType != 2) return false;
  if (slot <= 2) return recent.resolve(slot, 0, distance);
  uint32_t base = 0, extraBits = 0;
  if (!GetLzxPositionSlot(slot, windowBits, base, extraBits)) return false;
  const auto saved = reader.checkpoint();
  uint32_t combined = 0;
  if (blockType == 2 && extraBits > 3) {
    uint32_t high = 0, low = 0;
    if (!reader.readBits(extraBits - 3, high) ||
        !alignedTree.decode(reader, low) || low > 7u) {
      reader.restore(saved);
      return false;
    }
    combined = (high << 3) | low;
  } else if (!reader.readBits(extraBits, combined)) {
    reader.restore(saved);
    return false;
  }
  uint32_t regularDistance = 0;
  if (!DecodeLzxMatchDistance(slot, windowBits, combined, regularDistance) ||
      !recent.resolve(slot, regularDistance, distance)) {
    reader.restore(saved);
    distance = 0;
    return false;
  }
  return true;
}

inline bool ResolveLzxMatchDistance(uint32_t slot, uint32_t windowBits,
                                   LzxBitReader& reader,
                                   LzxRecentOffsets& recent,
                                   uint32_t& distance) {
  return ResolveLzxMatchDistance(slot, windowBits, 1, LzxHuffmanTable{},
                                reader, recent, distance);
}
struct LzxDecodedMatch {
  uint32_t length = 0;
  uint32_t distance = 0;
};

// Decode a complete match's length and distance fields from one main-tree
// match symbol. Offset registers are copied and committed only after all
// fields decode successfully.
inline bool DecodeLzxMatch(
    uint32_t mainSymbol, uint32_t windowBits, uint32_t blockType,
    const LzxHuffmanTable& lengthTree, const LzxHuffmanTable& alignedTree,
    LzxBitReader& reader, LzxRecentOffsets& recent,
    LzxDecodedMatch& decoded) {
  decoded = {};
  if (windowBits < 15 || windowBits > 21 || mainSymbol < 256u ||
      (blockType != 1 && blockType != 2))
    return false;
  const auto savedReader = reader.checkpoint();
  LzxRecentOffsets stagedRecent = recent;
  const uint32_t slots = 2u * windowBits - 2u;
  LzxMatchCode code{};
  if (!DecodeLzxMatchCode(mainSymbol, slots, lengthTree, reader, code)) {
    reader.restore(savedReader);
    return false;
  }
  uint32_t distance = 0;
  if (!ResolveLzxMatchDistance(code.offsetSlot, windowBits, blockType,
                               alignedTree, reader, stagedRecent, distance)) {
    reader.restore(savedReader);
    return false;
  }
  decoded.length = code.primaryLength;
  decoded.distance = distance;
  recent = stagedRecent;
  return true;
}



// Decode and apply one compressed-block token (literal or match) atomically.
// The history, output bytes, recent offsets and bit reader are committed only
// when the token is valid and fits the caller's output limit.
inline bool DecodeLzxCompressedSymbol(
    const LzxHuffmanTable& mainTree, const LzxHuffmanTable& lengthTree,
    const LzxHuffmanTable& alignedTree, uint32_t windowBits,
    uint32_t blockType, LzxBitReader& reader, LzxHistoryWindow& history,
    LzxRecentOffsets& recent, std::vector<uint8_t>& output,
    size_t outputLimit) {
  const auto savedReader = reader.checkpoint();
  LzxHistoryWindow stagedHistory = history;
  LzxRecentOffsets stagedRecent = recent;
  std::vector<uint8_t> stagedOutput = output;
  LzxMainSymbol symbol{};
  if (!DecodeLzxMainSymbol(mainTree, reader, windowBits, symbol)) {
    reader.restore(savedReader);
    return false;
  }
  if (symbol.isLiteral) {
    if (!stagedHistory.appendLiteral(symbol.literal, outputLimit)) {
      reader.restore(savedReader);
      return false;
    }
    stagedOutput.push_back(symbol.literal);
  } else {
    LzxDecodedMatch match{};
    if (!DecodeLzxMatch(symbol.matchSymbol, windowBits, blockType,
                        lengthTree, alignedTree, reader, stagedRecent, match) ||
        !stagedHistory.copyMatch(match.distance, match.length, outputLimit,
                                stagedOutput)) {
      reader.restore(savedReader);
      return false;
    }
  }
  history = std::move(stagedHistory);
  recent = stagedRecent;
  output.swap(stagedOutput);
  return true;
}


// Decode a complete VERBATIM/ALIGNED compressed block using already parsed
// code trees. Tokens are bounded to the declared block output length; all
// mutable decoder state is committed only if the entire block succeeds.
inline bool DecodeLzxCompressedBlock(
    const LzxBlockHeader& blockHeader,
    const LzxCompressedBlockTrees& trees, uint32_t windowBits,
    LzxBitReader& reader, LzxHistoryWindow& history,
    LzxRecentOffsets& recent, std::vector<uint8_t>& output,
    size_t outputLimit) {
  if ((blockHeader.type != 1 && blockHeader.type != 2) ||
      blockHeader.length == 0 || !history.valid())
    return false;
  const size_t startProduced = history.produced();
  if (blockHeader.length > outputLimit - std::min(outputLimit, startProduced) ||
      blockHeader.length > output.max_size() - output.size())
    return false;
  const size_t blockEnd = startProduced + blockHeader.length;
  const auto savedReader = reader.checkpoint();
  LzxHistoryWindow stagedHistory = history;
  LzxRecentOffsets stagedRecent = recent;
  std::vector<uint8_t> stagedOutput = output;
  while (stagedHistory.produced() < blockEnd) {
    const size_t before = stagedHistory.produced();
    if (!DecodeLzxCompressedSymbol(
            trees.mainTree, trees.lengthTree, trees.alignedTree, windowBits,
            blockHeader.type, reader, stagedHistory, stagedRecent,
            stagedOutput, blockEnd) ||
        stagedHistory.produced() <= before ||
        stagedHistory.produced() > blockEnd) {
      reader.restore(savedReader);
      return false;
    }
  }
  history = std::move(stagedHistory);
  recent = stagedRecent;
  output.swap(stagedOutput);
  return true;
}


// Undo the LZX Intel E8 call-address transform. The CAB/LZX algorithm
// examines at most the first 0xD00000 bytes and only rewrites operands whose
// absolute target lies inside the declared uncompressed file.
inline bool ApplyLzxIntelE8Transform(std::vector<uint8_t>& image,
                                     uint32_t intelFileSize) {
  if (intelFileSize == 0 || image.size() < 10 ||
      intelFileSize > image.size())
    return intelFileSize == 0;
  const size_t limit = std::min<size_t>(image.size() - 10, 0xD00000u);
  for (size_t i = 0; i < limit; ) {
    if (image[i] != 0xE8) { ++i; continue; }
    uint32_t raw = uint32_t(image[i+1]) | (uint32_t(image[i+2])<<8) |
                   (uint32_t(image[i+3])<<16) | (uint32_t(image[i+4])<<24);
    int32_t target = static_cast<int32_t>(raw);
    const int64_t pos = static_cast<int64_t>(i);
    if (target >= -pos && target < static_cast<int64_t>(intelFileSize)) {
      const int64_t adjusted = target >= 0 ? int64_t(target)-pos
                                           : int64_t(target)+intelFileSize;
      const uint32_t encoded = static_cast<uint32_t>(static_cast<int32_t>(adjusted));
      image[i+1]=uint8_t(encoded); image[i+2]=uint8_t(encoded>>8);
      image[i+3]=uint8_t(encoded>>16); image[i+4]=uint8_t(encoded>>24);
    }
    i += 5;
  }
  return true;
}

// Decode a sequence of LZX blocks from the stream payload. The stream header
// (Intel transform flag and optional file size) is consumed first. This stage
// supports raw and Huffman-compressed blocks, preserves trees/history across
// blocks, and fails atomically on malformed/truncated input. Intel E8 rewriting
// remains a separate post-decompression transform.
inline bool DecodeLzxStreamPayload(
    const std::vector<uint8_t>& bytes, uint32_t windowBits,
    std::vector<uint8_t>& output,
    size_t maxOutputBytes = 256u * 1024u * 1024u) {
  if (windowBits < 15 || windowBits > 21) return false;
  LzxBitReader reader(bytes);
  const auto initialReader = reader.checkpoint();
  uint32_t intelFlag = 0;
  if (!reader.readBits(1, intelFlag)) return false;
  uint32_t intelFileSize = 0;
  if (intelFlag) {
    uint32_t high = 0, low = 0;
    if (!reader.readBits(16, high) || !reader.readBits(16, low)) {
      reader.restore(initialReader);
      return false;
    }
    intelFileSize = (high << 16) | low;
  }
  (void)intelFileSize; // consumed and retained for the later E8 transform stage

  LzxHistoryWindow history(windowBits);
  LzxRecentOffsets recent;
  std::vector<uint8_t> decoded;
  std::vector<uint8_t> retainedMain, retainedLength;
  while (reader.byteOffset() < bytes.size() || decoded.empty()) {
    LzxBlockHeader header{};
    if (!ParseLzxBlockHeader(reader, windowBits, header) ||
        header.length > maxOutputBytes - std::min(maxOutputBytes, decoded.size()))
      return false;
    if (header.type == 3) {
      reader.alignToWord();
      uint32_t r0 = 0, r1 = 0, r2 = 0;
      if (!reader.readAlignedDword(r0) || !reader.readAlignedDword(r1) ||
          !reader.readAlignedDword(r2) || !recent.set(r0, r1, r2))
        return false;
      // Raw blocks carry the recent-offset registers for following blocks.
      std::vector<uint8_t> raw;
      if (!reader.readAlignedBytes(header.length, raw)) return false;
      for (uint8_t byte : raw)
        if (!history.appendLiteral(byte, maxOutputBytes)) return false;
      decoded.insert(decoded.end(), raw.begin(), raw.end());
      if ((header.length & 1u) && !reader.skipAlignedByte()) return false;
    } else {
      LzxCompressedBlockTrees trees{};
      if (!DecodeLzxCompressedBlockTrees(reader, windowBits, header,
                                         retainedMain, retainedLength, trees) ||
          !DecodeLzxCompressedBlock(header, trees, windowBits, reader,
                                   history, recent, decoded, maxOutputBytes))
        return false;
    }
    // LZX payloads may be padded to a word boundary. If no further complete
    // block header exists, accept only zero padding (up to 15 bits).
    if (reader.byteOffset() >= bytes.size()) break;
    const auto probe = reader.checkpoint();
    LzxBlockHeader next{};
    if (!ParseLzxBlockHeader(reader, windowBits, next)) {
      reader.restore(probe);
      uint32_t pad = 0;
      if (reader.readBits(1, pad) && pad == 0 && reader.byteOffset() >= bytes.size())
        break;
      return false;
    }
    reader.restore(probe);
  }
  if (decoded.empty()) return false;
  if (intelFlag && intelFileSize &&
      !ApplyLzxIntelE8Transform(decoded, intelFileSize)) return false;
  output.swap(decoded);
  return true;
}


}  // namespace alliance::runtime
