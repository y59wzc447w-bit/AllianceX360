#include "../src/xex_security.hpp"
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

  std::cout << "XEX page-descriptor tests passed\n";
  return 0;
}
