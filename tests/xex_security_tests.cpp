#include "../src/xex_normal.hpp"
#include "../src/xex_lzx.hpp"
#include <utility>
#include <array>
#include <cstdint>
#include <iostream>
#include <vector>

static void putBe32(std::vector<uint8_t>& out, size_t at, uint32_t value) {
  out[at] = uint8_t(value >> 24);
  out[at + 1] = uint8_t(value >> 16);
  out[at + 2] = uint8_t(value >> 8);
  out[at + 3] = uint8_t(value);
}

static std::array<uint8_t, 20> hashPageAndDescriptor(
    const std::vector<uint8_t>& page, uint32_t pageCount, uint32_t pageSize,
    uint32_t sectionType, const std::array<uint8_t, 20>& nextHash) {
  std::vector<uint8_t> input = page;
  input.resize(static_cast<size_t>(pageCount) * pageSize, 0);
  const uint32_t info = (pageCount << 4) | (sectionType & 0xF);
  input.push_back(uint8_t(info >> 24));
  input.push_back(uint8_t(info >> 16));
  input.push_back(uint8_t(info >> 8));
  input.push_back(uint8_t(info));
  input.insert(input.end(), nextHash.begin(), nextHash.end());
  std::array<uint8_t, 20> digest{};
  alliance::runtime::ComputeSha1(input.data(), input.size(), digest);
  return digest;
}

int main() {
  std::vector<uint8_t> raw(48, 0);
  // 3 code pages followed by 2 data pages; preserve an opaque SHA-1 payload.
  putBe32(raw, 0, (3u << 4) | 1u);
  for (size_t i = 0; i < 20; ++i) raw[4 + i] = uint8_t(i + 1);
  putBe32(raw, 24, (2u << 4) | 2u);
  for (size_t i = 0; i < 20; ++i) raw[28 + i] = uint8_t(0xA0 + i);

  std::vector<alliance::runtime::XexPageDescriptor> descriptors;
  std::array<uint32_t, 4> byType{};
  uint32_t total = 0;
  if (!alliance::runtime::ParseXexPageDescriptors(raw, 2, descriptors, byType, total) ||
      descriptors.size() != 2 || descriptors[0].pageCount != 3 ||
      descriptors[0].sectionType != 1 || descriptors[0].hash[19] != 20 ||
      descriptors[1].pageCount != 2 || descriptors[1].sectionType != 2 ||
      descriptors[1].hash[0] != 0xA0 || total != 5 ||
      byType[1] != 3 || byType[2] != 2) {
    std::cerr << "XEX page-descriptor decode test failed\n";
    return 1;
  }

  // Unknown four-bit section types are retained, not rejected.
  putBe32(raw, 0, (1u << 4) | 0xFu);
  if (!alliance::runtime::ParseXexPageDescriptors(
          std::vector<uint8_t>(raw.begin(), raw.begin() + 24), 1,
          descriptors, byType, total) ||
      descriptors[0].sectionType != 0xF || total != 1) {
    std::cerr << "XEX unknown section-type preservation test failed\n";
    return 2;
  }

  // Reject truncated tables and zero-page records.
  if (alliance::runtime::ParseXexPageDescriptors(
          std::vector<uint8_t>(raw.begin(), raw.begin() + 23), 1,
          descriptors, byType, total)) {
    std::cerr << "XEX truncated descriptor-table rejection test failed\n";
    return 3;
  }
  putBe32(raw, 0, 1u);
  if (alliance::runtime::ParseXexPageDescriptors(
          std::vector<uint8_t>(raw.begin(), raw.begin() + 24), 1,
          descriptors, byType, total)) {
    std::cerr << "XEX zero-page descriptor rejection test failed\n";
    return 4;
  }

  // Build a two-descriptor chain from the end backwards, then verify it.
  constexpr uint32_t pageSize = 0x1000;
  std::vector<uint8_t> image(pageSize * 2);
  for (size_t i = 0; i < image.size(); ++i)
    image[i] = static_cast<uint8_t>((i * 13u + 7u) & 0xFFu);
  std::vector<alliance::runtime::XexPageDescriptor> chain(2);
  chain[0].pageCount = 1;
  chain[0].sectionType = 1;
  chain[1].pageCount = 1;
  chain[1].sectionType = 2;
  chain[1].hash.fill(0);  // Terminal descriptor hash is not consumed.
  const std::vector<uint8_t> secondPage(image.begin() + pageSize, image.end());
  const std::vector<uint8_t> firstPage(image.begin(), image.begin() + pageSize);
  chain[0].hash = hashPageAndDescriptor(secondPage, 1, pageSize, 2, chain[1].hash);
  const auto imageHash =
      hashPageAndDescriptor(firstPage, 1, pageSize, 1, chain[0].hash);

  if (!alliance::runtime::VerifyXexPageDescriptorChain(
          image, chain, imageHash, pageSize)) {
    std::cerr << "XEX page-descriptor SHA-1 chain acceptance failed\n";
    return 5;
  }
  image[pageSize + 17] ^= 0x80;
  if (alliance::runtime::VerifyXexPageDescriptorChain(
          image, chain, imageHash, pageSize)) {
    std::cerr << "XEX page-descriptor SHA-1 corruption rejection failed\n";
    return 6;
  }

  // A short final page is zero-padded to the descriptor's declared size.
  std::vector<uint8_t> shortImage(pageSize + 23, 0x5A);
  std::vector<alliance::runtime::XexPageDescriptor> shortChain(1);
  shortChain[0].pageCount = 2;
  shortChain[0].sectionType = 3;
  const auto shortHash = hashPageAndDescriptor(
      shortImage, 2, pageSize, 3, shortChain[0].hash);
  if (!alliance::runtime::VerifyXexPageDescriptorChain(
          shortImage, shortChain, shortHash, pageSize)) {
    std::cerr << "XEX final-page zero-padding test failed\n";
    return 7;
  }
  if (alliance::runtime::VerifyXexPageDescriptorChain(
          shortImage, shortChain, shortHash, 0x2000)) {
    std::cerr << "XEX invalid page-size rejection failed\n";
    return 8;
  }

  // Build two hash-linked Normal/LZX container blocks. Each block begins
  // with the next block's size/hash, followed by length-prefixed chunks.
  auto makeBlock = [](uint32_t nextSize,
                      const std::array<uint8_t, 20>& nextHash,
                      uint8_t payloadByte) {
    std::vector<uint8_t> block(24, 0);
    putBe32(block, 0, nextSize);
    for (size_t i = 0; i < nextHash.size(); ++i)
      block[4 + i] = nextHash[i];
    block.push_back(0);
    block.push_back(3);
    block.push_back(payloadByte);
    block.push_back(static_cast<uint8_t>(payloadByte + 1));
    block.push_back(static_cast<uint8_t>(payloadByte + 2));
    block.push_back(0);
    block.push_back(0);
    return block;
  };

  const std::array<uint8_t, 20> terminalHash{};
  const auto lastBlock = makeBlock(0, terminalHash, 0x70);
  std::array<uint8_t, 20> lastBlockHash{};
  if (!alliance::runtime::ComputeSha1(
          lastBlock.data(), lastBlock.size(), lastBlockHash)) return 9;
  const auto firstBlock = makeBlock(
      static_cast<uint32_t>(lastBlock.size()), lastBlockHash, 0x30);
  std::array<uint8_t, 20> firstBlockHash{};
  if (!alliance::runtime::ComputeSha1(
          firstBlock.data(), firstBlock.size(), firstBlockHash)) return 10;
  std::vector<uint8_t> blockStream = firstBlock;
  blockStream.insert(blockStream.end(), lastBlock.begin(), lastBlock.end());

  size_t verifiedBlockBytes = 0;
  if (!alliance::runtime::VerifyXexNormalBlockChain(
          blockStream, static_cast<uint32_t>(firstBlock.size()),
          firstBlockHash, &verifiedBlockBytes) ||
      verifiedBlockBytes != blockStream.size()) {
    std::cerr << "XEX Normal block-chain acceptance failed\n";
    return 11;
  }

  // Extraction strips each block header and 16-bit chunk length while
  // preserving the LZX payload byte-for-byte across block boundaries.
  std::vector<uint8_t> lzxStream;
  const std::vector<uint8_t> expectedLzx = {
      0x30, 0x31, 0x32, 0x70, 0x71, 0x72};
  if (!alliance::runtime::ExtractXexNormalLzxStream(
          blockStream, static_cast<uint32_t>(firstBlock.size()),
          firstBlockHash, lzxStream) ||
      lzxStream != expectedLzx) {
    std::cerr << "XEX Normal LZX stream extraction failed\n";
    return 14;
  }

  // The caller-supplied output cap is enforced and failures leave no partial
  // stream behind.
  if (alliance::runtime::ExtractXexNormalLzxStream(
          blockStream, static_cast<uint32_t>(firstBlock.size()),
          firstBlockHash, lzxStream, expectedLzx.size() - 1) ||
      !lzxStream.empty()) {
    std::cerr << "XEX Normal extraction output-limit test failed\n";
    return 15;
  }

  // The verifier reports the authenticated prefix, leaving any trailing
  // container padding to the caller's file-format policy.
  blockStream.push_back(0);
  verifiedBlockBytes = 0;
  if (!alliance::runtime::VerifyXexNormalBlockChain(
          blockStream, static_cast<uint32_t>(firstBlock.size()),
          firstBlockHash, &verifiedBlockBytes) ||
      verifiedBlockBytes != blockStream.size() - 1) {
    std::cerr << "XEX Normal trailing-byte accounting failed\n";
    return 12;
  }

  blockStream[verifiedBlockBytes - 1] ^= 1;
  if (alliance::runtime::VerifyXexNormalBlockChain(
          blockStream, static_cast<uint32_t>(firstBlock.size()),
          firstBlockHash)) {
    std::cerr << "XEX Normal block-chain corruption rejection failed\n";
    return 13;
  }

  // Build LZX bitstreams in MSB-first order inside little-endian 16-bit words.
  auto makeLzxBits = [](const std::vector<std::pair<uint32_t, uint32_t>>& fields) {
    std::vector<uint8_t> bytes;
    uint16_t word = 0;
    uint32_t used = 0;
    for (const auto& field : fields) {
      const uint32_t value = field.first;
      const uint32_t count = field.second;
      for (uint32_t bit = 0; bit < count; ++bit) {
        word = static_cast<uint16_t>(
            (word << 1) | ((value >> (count - bit - 1)) & 1u));
        if (++used == 16) {
          bytes.push_back(static_cast<uint8_t>(word));
          bytes.push_back(static_cast<uint8_t>(word >> 8));
          word = 0;
          used = 0;
        }
      }
    }
    if (used) {
      word = static_cast<uint16_t>(word << (16 - used));
      bytes.push_back(static_cast<uint8_t>(word));
      bytes.push_back(static_cast<uint8_t>(word >> 8));
    }
    return bytes;
  };

  const auto lzxVerbatim = makeLzxBits({
      {0, 1}, {1, 3}, {1, 16}, {0x23, 8}});
  alliance::runtime::LzxStreamHeader lzxHeader{};
  if (!alliance::runtime::ParseLzxStreamHeader(lzxVerbatim, lzxHeader) ||
      lzxHeader.hasIntelTransform || lzxHeader.firstBlockType != 1 ||
      lzxHeader.firstBlockLength != 0x123) {
    std::cerr << "LZX verbatim stream-header parsing failed\n";
    return 16;
  }

  const auto lzxIntel = makeLzxBits({
      {1, 1}, {0x1234, 16}, {0x5678, 16}, {3, 3}, {1, 16}, {0, 8}});
  if (!alliance::runtime::ParseLzxStreamHeader(lzxIntel, lzxHeader) ||
      !lzxHeader.hasIntelTransform ||
      lzxHeader.intelFileSize != 0x12345678 ||
      lzxHeader.firstBlockType != 3 ||
      lzxHeader.firstBlockLength != 0x100) {
    std::cerr << "LZX Intel-transform header parsing failed\n";
    return 17;
  }

  const auto lzxInvalidType = makeLzxBits({
      {0, 1}, {7, 3}, {0, 16}, {1, 8}});
  if (alliance::runtime::ParseLzxStreamHeader(lzxInvalidType, lzxHeader)) {
    std::cerr << "LZX invalid block-type rejection failed\n";
    return 18;
  }
  if (alliance::runtime::ParseLzxStreamHeader(
          std::vector<uint8_t>{0x00}, lzxHeader)) {
    std::cerr << "LZX truncated-header rejection failed\n";
    return 19;
  }


  // An uncompressed LZX block is word-aligned, followed by three
  // little-endian recent-offset DWORDs, raw bytes, and odd-byte padding.
  auto makeUncompressedLzx = [&](const std::vector<uint8_t>& payload,
                                 bool includeOddPadding) {
    auto stream = makeLzxBits({
        {0, 1}, {3, 3},
        {static_cast<uint32_t>(payload.size() >> 8), 16},
        {static_cast<uint32_t>(payload.size() & 0xFF), 8}});
    const uint32_t offsets[3] = {1, 0x12345678, 0xFFFFFFFF};
    for (uint32_t offset : offsets) {
      stream.push_back(static_cast<uint8_t>(offset));
      stream.push_back(static_cast<uint8_t>(offset >> 8));
      stream.push_back(static_cast<uint8_t>(offset >> 16));
      stream.push_back(static_cast<uint8_t>(offset >> 24));
    }
    stream.insert(stream.end(), payload.begin(), payload.end());
    if ((payload.size() & 1u) && includeOddPadding)
      stream.push_back(0);
    return stream;
  };

  const std::vector<uint8_t> rawEven = {0x10, 0x20, 0x30, 0x40};
  auto uncompressedEven = makeUncompressedLzx(rawEven, true);
  alliance::runtime::LzxUncompressedBlock decodedBlock{};
  if (!alliance::runtime::DecodeFirstLzxUncompressedBlock(
          uncompressedEven, decodedBlock) ||
      decodedBlock.recentOffsets !=
          std::array<uint32_t, 3>{1, 0x12345678, 0xFFFFFFFF} ||
      decodedBlock.data != rawEven) {
    std::cerr << "LZX uncompressed block decoding failed\\n";
    return 20;
  }

  const std::vector<uint8_t> rawOdd = {0xA1, 0xB2, 0xC3};
  auto uncompressedOdd = makeUncompressedLzx(rawOdd, true);
  if (!alliance::runtime::DecodeFirstLzxUncompressedBlock(
          uncompressedOdd, decodedBlock) ||
      decodedBlock.data != rawOdd) {
    std::cerr << "LZX odd-length uncompressed block decoding failed\\n";
    return 21;
  }
  uncompressedOdd.pop_back();
  if (alliance::runtime::DecodeFirstLzxUncompressedBlock(
          uncompressedOdd, decodedBlock) || !decodedBlock.data.empty()) {
    std::cerr << "LZX missing odd-byte padding rejection failed\\n";
    return 22;
  }
  if (alliance::runtime::DecodeFirstLzxUncompressedBlock(
          uncompressedEven, decodedBlock, rawEven.size() - 1) ||
      !decodedBlock.data.empty()) {
    std::cerr << "LZX uncompressed output-limit rejection failed\\n";
    return 23;
  }

  std::cout << "XEX security, Normal extraction, and LZX header and uncompressed-block tests passed\n";
  return 0;
}
