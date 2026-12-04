#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace alliance::runtime {

struct XexPageDescriptor {
  uint32_t pageCount = 0;
  uint32_t sectionType = 0;
  std::array<uint8_t, 20> hash{};
};

// Parses the fixed 24-byte big-endian XEX2 security page-descriptor records.
// Unknown section types are preserved. This validates record structure only;
// it does not authenticate the SHA-1 chain against the image payload.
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

}  // namespace alliance::runtime
