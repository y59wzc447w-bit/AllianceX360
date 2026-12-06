#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

namespace alliance::runtime {

// Transactional guest image mapping primitive. The caller supplies the XEX
// loader's validated image bytes and guest load address, plus address-space
// operations. No host pointer is exposed as a guest address.
enum class XexImageMapStatus : uint8_t {
  Success, InvalidImage, AddressOverflow, ReserveFailed, WriteFailed
};

struct XexMappedImage {
  uint32_t base = 0;
  uint32_t size = 0;
  uint32_t entryPoint = 0;
};

template <typename Reserve, typename Write, typename Release>
XexImageMapStatus MapValidatedXexImage(
    uint32_t loadAddress, uint32_t entryPoint,
    const std::vector<uint8_t>& image,
    Reserve&& reserve, Write&& write, Release&& release,
    XexMappedImage& mapped) {
  mapped = {};
  if (image.empty() || image.size() > UINT32_MAX)
    return XexImageMapStatus::InvalidImage;
  const uint64_t end = uint64_t(loadAddress) + image.size();
  if (!loadAddress || end > 0x100000000ull ||
      entryPoint < loadAddress || uint64_t(entryPoint) >= end)
    return XexImageMapStatus::AddressOverflow;

  if (!reserve(loadAddress, image.size()))
    return XexImageMapStatus::ReserveFailed;
  if (!write(loadAddress, image.data(), image.size())) {
    release(loadAddress);
    return XexImageMapStatus::WriteFailed;
  }

  mapped.base = loadAddress;
  mapped.size = static_cast<uint32_t>(image.size());
  mapped.entryPoint = entryPoint;
  return XexImageMapStatus::Success;
}

} // namespace alliance::runtime
