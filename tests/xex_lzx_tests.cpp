#include "../src/xex_loader.hpp"
#include <cassert>
#include <cstdint>
#include <vector>

static std::vector<uint8_t> packLzxBits(const std::vector<uint8_t>& bits) {
  std::vector<uint8_t> bytes;
  for (size_t base = 0; base < bits.size(); base += 16) {
    uint16_t word = 0;
    for (size_t i = 0; i < 16 && base + i < bits.size(); ++i)
      word |= uint16_t(bits[base + i] & 1u) << (15u - i);
    bytes.push_back(static_cast<uint8_t>(word));
    bytes.push_back(static_cast<uint8_t>(word >> 8));
  }
  return bytes;
}

int main() {
  // Failed bit reads are transactional: the caller can retry from the
  // same stream position rather than inheriting a partially consumed word.
  alliance::runtime::LzxBitReader atomicReader(std::vector<uint8_t>{0x34, 0x12});
  uint32_t atomicValue = 0xdeadbeef;
  assert(!atomicReader.readBits(17, atomicValue));
  assert(atomicValue == 0);
  assert(atomicReader.byteOffset() == 0);
  assert(atomicReader.readBits(16, atomicValue));
  assert(atomicValue == 0x3412);

  alliance::runtime::LzxHuffmanTable table;
  assert(table.build({1, 2, 2}));
  // LZX words are little-endian, but bits are consumed MSB-first.
  std::vector<uint8_t> bits{0x00, 0x40};
  alliance::runtime::LzxBitReader reader(bits);
  uint32_t symbol = 99;
  assert(table.decode(reader, symbol) && symbol == 0);
  assert(table.decode(reader, symbol) && symbol == 1);

  alliance::runtime::LzxHuffmanTable invalid;
  assert(!invalid.build({0, 0, 0}));
  assert(!invalid.build({1, 1, 1})); // oversubscribed one-bit tree
  assert(!invalid.build({17}, 16));

  // Pretree with two one-bit codes: symbol 0 => code 0,
  // symbol 17 => code 1. Symbol 17 followed by four zero extra
  // bits expands to a four-entry zero run.
  std::vector<uint8_t> packedBits;
  auto append = [&packedBits](uint32_t value, uint32_t count) {
    for (uint32_t bit = count; bit; --bit)
      packedBits.push_back(static_cast<uint8_t>((value >> (bit - 1)) & 1u));
  };
  for (uint32_t i = 0; i < 20; ++i)
    append((i == 0 || i == 17) ? 1u : 0u, 4);
  append(1, 1); // pretree symbol 17
  append(0, 4); // run length = 4
  auto codeLengthBytes = packLzxBits(packedBits);
  alliance::runtime::LzxBitReader codeLengthReader(codeLengthBytes);
  std::vector<uint8_t> codeLengths(4, 9);
  assert(alliance::runtime::DecodeLzxCodeLengths(
      codeLengthReader, codeLengths, 0, codeLengths.size()));
  for (uint8_t length : codeLengths)
    assert(length == 0);

  // LZX symbol 19 reads its one-bit run count before the delta symbol.
  std::vector<uint8_t> repeatBits;
  auto appendRepeat = [&repeatBits](uint32_t value, uint32_t count) {
    for (uint32_t bit = count; bit; --bit)
      repeatBits.push_back(static_cast<uint8_t>((value >> (bit - 1)) & 1u));
  };
  for (uint32_t i = 0; i < 20; ++i)
    appendRepeat((i == 0 || i == 19) ? 1u : 0u, 4);
  appendRepeat(1, 1); // symbol 19
  appendRepeat(0, 1); // repeat four entries
  appendRepeat(0, 1); // delta symbol 0 (after the run count)
  auto repeatBytes = packLzxBits(repeatBits);
  alliance::runtime::LzxBitReader repeatReader(repeatBytes);
  std::vector<uint8_t> repeatedLengths(4, 5);
  assert(alliance::runtime::DecodeLzxCodeLengths(
      repeatReader, repeatedLengths, 0, repeatedLengths.size()));
  for (uint8_t length : repeatedLengths) assert(length == 5);

  // Main-tree match symbol split: slot in upper bits, 3-bit length header.
  alliance::runtime::LzxHuffmanTable footerTree;
  assert(footerTree.build({1}));
  alliance::runtime::LzxBitReader footerReader(std::vector<uint8_t>{0, 0});
  alliance::runtime::LzxMatchCode decodedMatch{};
  assert(alliance::runtime::DecodeLzxMatchCode(
      256u + (1u << 3) + 7u, 30, footerTree, footerReader, decodedMatch));
  assert(decodedMatch.offsetSlot == 1 && decodedMatch.primaryLength == 9);
  assert(!alliance::runtime::DecodeLzxMatchCode(
      255, 30, footerTree, footerReader, decodedMatch));

  // Position-slot bases/extras and distance reconstruction sanity.
  uint32_t slotBase = 0, slotExtra = 0, distance = 0;
  assert(alliance::runtime::GetLzxPositionSlot(4, 15, slotBase, slotExtra));
  assert(slotBase == 4 && slotExtra == 1);
  assert(alliance::runtime::GetLzxPositionSlot(5, 15, slotBase, slotExtra));
  assert(slotBase == 6 && slotExtra == 1);
  assert(alliance::runtime::DecodeLzxMatchDistance(4, 15, 0, distance));
  assert(distance == 2);
  assert(!alliance::runtime::DecodeLzxMatchDistance(30, 15, 0, distance));

  // Truncated pretree must fail cleanly rather than partially decode.
  const std::vector<uint8_t> emptyBytes;
  alliance::runtime::LzxBitReader truncated(emptyBytes);
  std::vector<uint8_t> unchanged(4, 3);
  assert(!alliance::runtime::DecodeLzxCodeLengths(
      truncated, unchanged, 0, unchanged.size()));
  // VERBATIM block header: type 1, length 5.
  std::vector<uint8_t> headerBits;
  auto appendHeader = [&headerBits](uint32_t value, uint32_t count) {
    for (uint32_t bit = count; bit; --bit)
      headerBits.push_back(static_cast<uint8_t>((value >> (bit - 1)) & 1u));
  };
  appendHeader(1, 3);
  appendHeader(0, 16);
  appendHeader(5, 8);
  auto headerBytes = packLzxBits(headerBits);
  alliance::runtime::LzxBitReader headerReader(headerBytes);
  alliance::runtime::LzxBlockHeader parsed{};
  assert(alliance::runtime::ParseLzxBlockHeader(headerReader, 15, parsed));
  assert(parsed.type == 1 && parsed.length == 5);

  // A truncated ALIGNED header must restore the reader and clear output.
  std::vector<uint8_t> alignedBits;
  auto appendAligned = [&alignedBits](uint32_t value, uint32_t count) {
    for (uint32_t bit = count; bit; --bit)
      alignedBits.push_back(static_cast<uint8_t>((value >> (bit - 1)) & 1u));
  };
  appendAligned(2, 3);
  appendAligned(0, 16);
  appendAligned(3, 8);
  appendAligned(0, 3); // only one of the eight aligned lengths present
  auto truncatedAlignedBytes = packLzxBits(alignedBits);
  alliance::runtime::LzxBitReader truncatedAlignedReader(truncatedAlignedBytes);
  const auto initialOffset = truncatedAlignedReader.byteOffset();
  alliance::runtime::LzxBlockHeader failedHeader{};
  assert(!alliance::runtime::ParseLzxBlockHeader(
      truncatedAlignedReader, 15, failedHeader));
  assert(failedHeader.type == 0 && failedHeader.length == 0);
  assert(truncatedAlignedReader.byteOffset() == initialOffset);

  // Back-reference copying is overlap-safe: distance 1 repeats the byte.
  alliance::runtime::LzxHistoryWindow history(15);
  assert(history.valid() && history.capacity() == 32768);
  assert(history.appendLiteral('A', 16));
  std::vector<uint8_t> expanded{'A'};
  assert(history.copyMatch(1, 5, 16, expanded));
  assert(expanded.size() == 6);
  for (uint8_t byte : expanded) assert(byte == 'A');
  assert(!history.copyMatch(0, 1, 16, expanded));
  assert(!history.copyMatch(7, 1, 16, expanded));
  assert(!history.copyMatch(1, 20, 16, expanded));


  // R0/R1/R2 begin at distance one and rotate on repeat/regular slots.
  alliance::runtime::LzxRecentOffsets recent;
  uint32_t recentDistance = 0;
  assert(recent.r0() == 1 && recent.r1() == 1 && recent.r2() == 1);
  assert(recent.resolve(0, 0, recentDistance) && recentDistance == 1);
  assert(recent.resolve(3, 5, recentDistance) && recentDistance == 5);
  assert(recent.r0() == 5 && recent.r1() == 1 && recent.r2() == 1);
  assert(recent.resolve(1, 0, recentDistance) && recentDistance == 1);
  assert(recent.r0() == 1 && recent.r1() == 5 && recent.r2() == 1);
  assert(recent.resolve(2, 0, recentDistance) && recentDistance == 1);
  assert(recent.r0() == 1 && recent.r1() == 1 && recent.r2() == 5);
  assert(recent.resolve(4, 9, recentDistance) && recentDistance == 9);
  assert(recent.r0() == 9 && recent.r1() == 1 && recent.r2() == 1);
  assert(!recent.resolve(3, 0, recentDistance));

  // Integrated match-distance resolver consumes slot-specific extra bits
  // and performs the required R-register rotation for regular offsets.
  alliance::runtime::LzxRecentOffsets integratedRecent;
  alliance::runtime::LzxBitReader regularOffsetReader(std::vector<uint8_t>{0x00, 0x80});
  uint32_t integratedDistance = 0;
  assert(alliance::runtime::ResolveLzxMatchDistance(
      4, 15, regularOffsetReader, integratedRecent, integratedDistance));
  assert(integratedDistance == 3 && integratedRecent.r0() == 3);
  alliance::runtime::LzxBitReader repeatOffsetReader(std::vector<uint8_t>{});
  assert(alliance::runtime::ResolveLzxMatchDistance(
      1, 15, repeatOffsetReader, integratedRecent, integratedDistance));
  assert(integratedDistance == 1 && integratedRecent.r0() == 1 &&
         integratedRecent.r1() == 3);

  // Truncated regular-offset bits must fail without mutating recent registers.
  alliance::runtime::LzxRecentOffsets unchangedRecent;
  alliance::runtime::LzxBitReader truncatedOffsetReader(std::vector<uint8_t>{});
  assert(!alliance::runtime::ResolveLzxMatchDistance(
      4, 15, truncatedOffsetReader, unchangedRecent, integratedDistance));
  assert(unchangedRecent.r0() == 1 && unchangedRecent.r1() == 1 &&
         unchangedRecent.r2() == 1);

  // Compressed-tree parsing is transactional on truncation and rejects
  // block types that do not carry Huffman trees.
  alliance::runtime::LzxCompressedBlockTrees compressedTrees;
  std::vector<uint8_t> retainedMain(10, 2), retainedLengths(7, 3);
  alliance::runtime::LzxBitReader truncatedTrees(std::vector<uint8_t>{});
  const auto treeCheckpoint = truncatedTrees.checkpoint();
  alliance::runtime::LzxBlockHeader verbatimHeader{};
  verbatimHeader.type = 1;
  assert(!alliance::runtime::DecodeLzxCompressedBlockTrees(
      truncatedTrees, 15, verbatimHeader, retainedMain, retainedLengths, compressedTrees));
  assert(truncatedTrees.byteOffset() == treeCheckpoint.offset);
  assert(retainedMain.size() == 10 && retainedMain[0] == 2);
  assert(retainedLengths.size() == 7 && retainedLengths[0] == 3);
  alliance::runtime::LzxBlockHeader unsupportedHeader{};
  unsupportedHeader.type = 3;
  assert(!alliance::runtime::DecodeLzxCompressedBlockTrees(
      truncatedTrees, 15, unsupportedHeader, retainedMain, retainedLengths, compressedTrees));

  // Main-tree symbol dispatch: literals remain byte values; symbols >=256
  // are passed onward to match decoding.
  std::vector<uint8_t> dispatchLengths(256u + 8u * (2u * 15u - 2u), 0);
  dispatchLengths[65] = 1;
  dispatchLengths[256] = 1;
  alliance::runtime::LzxHuffmanTable dispatchTree;
  assert(dispatchTree.build(dispatchLengths, 16));
  alliance::runtime::LzxMainSymbol decodedMain{};
  alliance::runtime::LzxBitReader literalBits(std::vector<uint8_t>{0x00, 0x00});
  assert(alliance::runtime::DecodeLzxMainSymbol(
      dispatchTree, literalBits, 15, decodedMain));
  assert(decodedMain.isLiteral && decodedMain.literal == 65);
  alliance::runtime::LzxBitReader matchBits(std::vector<uint8_t>{0x00, 0x80});
  assert(alliance::runtime::DecodeLzxMainSymbol(
      dispatchTree, matchBits, 15, decodedMain));
  assert(!decodedMain.isLiteral && decodedMain.matchSymbol == 256);

  // End-to-end match decode combines extended length and recent-distance
  // resolution, committing R-registers only after success.
  std::vector<uint8_t> oneLength(249, 0);
  oneLength[0] = 1;
  alliance::runtime::LzxHuffmanTable oneLengthTree;
  assert(oneLengthTree.build(oneLength, 16));
  alliance::runtime::LzxRecentOffsets completeRecent;
  alliance::runtime::LzxDecodedMatch completeMatch{};
  // main symbol 256: slot 0, primary length 0 => length 2, distance R0=1.
  alliance::runtime::LzxBitReader noFooterBits(std::vector<uint8_t>{});
  assert(alliance::runtime::DecodeLzxMatch(
      256, 15, 1, oneLengthTree, oneLengthTree, noFooterBits,
      completeRecent, completeMatch));
  assert(completeMatch.length == 2 && completeMatch.distance == 1);
  assert(completeRecent.r0() == 1);
  alliance::runtime::LzxRecentOffsets transactionalRecent;
  alliance::runtime::LzxDecodedMatch failedMatch{};
  alliance::runtime::LzxBitReader missingFooter(std::vector<uint8_t>{});
  // Symbol 263 requires a secondary length symbol; empty input fails cleanly.
  assert(!alliance::runtime::DecodeLzxMatch(
      263, 15, 1, oneLengthTree, oneLengthTree, missingFooter,
      transactionalRecent, failedMatch));
  assert(transactionalRecent.r0() == 1 && transactionalRecent.r1() == 1 &&
         transactionalRecent.r2() == 1);

  // ALIGNED distance slots with >3 extra bits decode high verbatim bits
  // plus a 3-bit aligned Huffman suffix.
  std::vector<uint8_t> alignedLengths(8, 3);
  alliance::runtime::LzxHuffmanTable alignedOffsetTree;
  assert(alignedOffsetTree.build(alignedLengths, 7));
  alliance::runtime::LzxRecentOffsets alignedRecent;
  alliance::runtime::LzxBitReader alignedOffsetBits(std::vector<uint8_t>{0, 0});
  uint32_t alignedDistance = 0;
  assert(alliance::runtime::ResolveLzxMatchDistance(
      10, 15, 2, alignedOffsetTree, alignedOffsetBits,
      alignedRecent, alignedDistance));
  uint32_t slot10Base = 0, slot10Extra = 0;
  assert(alliance::runtime::GetLzxPositionSlot(
      10, 15, slot10Base, slot10Extra));
  assert(slot10Extra == 4 && alignedDistance == slot10Base - 2);

  // Complete token path: literal dispatch writes one byte, then a match
  // token copies overlapping history and advances the same output stream.
  alliance::runtime::LzxHistoryWindow tokenHistory(15);
  alliance::runtime::LzxRecentOffsets tokenRecent;
  std::vector<uint8_t> tokenOutput;
  alliance::runtime::LzxBitReader tokenLiteralBits(std::vector<uint8_t>{0, 0});
  assert(alliance::runtime::DecodeLzxCompressedSymbol(
      dispatchTree, oneLengthTree, oneLengthTree, 15, 1,
      tokenLiteralBits, tokenHistory, tokenRecent, tokenOutput, 16));
  assert(tokenOutput.size() == 1 && tokenOutput[0] == 65);
  alliance::runtime::LzxBitReader tokenMatchBits(std::vector<uint8_t>{0, 0x80});
  assert(alliance::runtime::DecodeLzxCompressedSymbol(
      dispatchTree, oneLengthTree, oneLengthTree, 15, 1,
      tokenMatchBits, tokenHistory, tokenRecent, tokenOutput, 16));
  assert(tokenOutput.size() == 3 && tokenOutput[1] == 65 &&
         tokenOutput[2] == 65 && tokenHistory.produced() == 3);

  // Whole-block decoder consumes exactly the declared output size and
  // commits the block atomically.
  std::vector<uint8_t> blockMainLengths(256u + 8u * (2u * 15u - 2u), 0);
  blockMainLengths[65] = 1; // single-symbol tree: every zero bit is 'A'
  alliance::runtime::LzxCompressedBlockTrees blockTrees{};
  assert(blockTrees.mainTree.build(blockMainLengths, 16));
  std::vector<uint8_t> blockLengthLengths(249, 0);
  blockLengthLengths[0] = 1;
  assert(blockTrees.lengthTree.build(blockLengthLengths, 16));
  alliance::runtime::LzxBlockHeader threeByteBlock{};
  threeByteBlock.type = 1;
  threeByteBlock.length = 3;
  alliance::runtime::LzxBitReader threeLiteralBits(std::vector<uint8_t>{0, 0});
  alliance::runtime::LzxHistoryWindow blockHistory(15);
  alliance::runtime::LzxRecentOffsets blockRecent;
  std::vector<uint8_t> blockOutput;
  assert(alliance::runtime::DecodeLzxCompressedBlock(
      threeByteBlock, blockTrees, 15, threeLiteralBits, blockHistory,
      blockRecent, blockOutput, 32));
  assert(blockHistory.produced() == 3 && blockOutput.size() == 3);
  for (uint8_t byte : blockOutput) assert(byte == 65);

  // A match that would exceed the declared block length must roll back all
  // decoder state and output rather than leave a partially decoded block.
  alliance::runtime::LzxCompressedBlockTrees matchBlockTrees{};
  std::vector<uint8_t> onlyMatchLengths(blockMainLengths.size(), 0);
  onlyMatchLengths[256] = 1;
  assert(matchBlockTrees.mainTree.build(onlyMatchLengths, 16));
  assert(matchBlockTrees.lengthTree.build(blockLengthLengths, 16));
  alliance::runtime::LzxBlockHeader tooShortBlock{};
  tooShortBlock.type = 1;
  tooShortBlock.length = 1;
  alliance::runtime::LzxBitReader oversizedMatchBits(std::vector<uint8_t>{0, 0});
  alliance::runtime::LzxHistoryWindow rollbackHistory(15);
  alliance::runtime::LzxRecentOffsets rollbackRecent;
  std::vector<uint8_t> rollbackOutput{0x5a};
  assert(!alliance::runtime::DecodeLzxCompressedBlock(
      tooShortBlock, matchBlockTrees, 15, oversizedMatchBits, rollbackHistory,
      rollbackRecent, rollbackOutput, 32));
  assert(rollbackHistory.produced() == 0 && rollbackOutput.size() == 1 &&
         rollbackOutput[0] == 0x5a);
  assert(rollbackRecent.r0() == 1 && rollbackRecent.r1() == 1 &&
         rollbackRecent.r2() == 1);
  assert(oversizedMatchBits.byteOffset() == 0);

  // Recent-offset registers can be restored from an uncompressed block.
  alliance::runtime::LzxRecentOffsets restoredRecent;
  assert(restoredRecent.set(7, 11, 13));
  assert(restoredRecent.r0() == 7 && restoredRecent.r1() == 11 &&
         restoredRecent.r2() == 13);
  assert(!restoredRecent.set(0, 1, 1));

  // Intel E8 transform: in-range absolute call target becomes relative;
  // out-of-range operands and non-opcode bytes remain untouched.
  std::vector<uint8_t> e8Image(32, 0x90);
  e8Image[4] = 0xE8;
  e8Image[5] = 12; e8Image[6] = 0; e8Image[7] = 0; e8Image[8] = 0;
  e8Image[14] = 0xE8;
  e8Image[15] = 0x7f; e8Image[16] = 0; e8Image[17] = 0; e8Image[18] = 0;
  assert(alliance::runtime::ApplyLzxIntelE8Transform(e8Image, 32));
  assert(e8Image[5] == 8 && e8Image[6] == 0 && e8Image[7] == 0 &&
         e8Image[8] == 0);
  assert(e8Image[15] == 0x7f); // 127 is outside declared image size
  assert(!alliance::runtime::ApplyLzxIntelE8Transform(e8Image, 33));

  return 0;
}
