#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

namespace alliance::runtime {

struct Xex2OptionalHeader {
  uint32_t key = 0;
  uint32_t value = 0;
};

struct Xex2HeaderView {
  uint32_t moduleFlags = 0;
  uint32_t peDataOffset = 0;
  uint32_t securityInfoOffset = 0;
  std::vector<Xex2OptionalHeader> optionalHeaders;
};

inline uint32_t ReadXex2Be32(const uint8_t* p) {
  return (uint32_t(p[0]) << 24) | (uint32_t(p[1]) << 16) |
         (uint32_t(p[2]) << 8) | uint32_t(p[3]);
}

// Parses the fixed XEX2 header and optional-header table without assuming
// that the image is decrypted or executable. Offsets are file-relative.
inline bool ParseXex2Header(const std::vector<uint8_t>& file,
                            Xex2HeaderView& out,
                            uint32_t maxOptionalHeaders = 4096) {
  out = {};
  constexpr size_t kFixedSize = 0x18;
  if (file.size() < kFixedSize || file[0] != 'X' || file[1] != 'E' ||
      file[2] != 'X' || file[3] != '2')
    return false;

  const uint32_t count = ReadXex2Be32(file.data() + 0x14);
  if (count > maxOptionalHeaders ||
      size_t(count) > (file.size() - kFixedSize) / 8)
    return false;

  Xex2HeaderView staged;
  staged.moduleFlags = ReadXex2Be32(file.data() + 0x04);
  staged.peDataOffset = ReadXex2Be32(file.data() + 0x08);
  staged.securityInfoOffset = ReadXex2Be32(file.data() + 0x10);
  // XEX2 permits zero-valued offsets in headers where the corresponding
  // structure is absent/unused. Validate nonzero offsets without rejecting
  // such metadata-only or partial containers.
  if ((staged.peDataOffset && staged.peDataOffset >= file.size()) ||
      (staged.securityInfoOffset &&
       uint64_t(staged.securityInfoOffset) + 4 > file.size()))
    return false;

  try {
    staged.optionalHeaders.reserve(count);
    for (uint32_t i = 0; i < count; ++i) {
      const size_t at = kFixedSize + size_t(i) * 8;
      staged.optionalHeaders.push_back(
          {ReadXex2Be32(file.data() + at),
           ReadXex2Be32(file.data() + at + 4)});
    }
  } catch (...) {
    return false;
  }
  out = static_cast<Xex2HeaderView&&>(staged);
  return true;
}

} // namespace alliance::runtime
