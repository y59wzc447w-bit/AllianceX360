#pragma once
#include "ppc_guest_runner.hpp"
#include <cstdint>

namespace alliance::cpu {
// Bridges byte-addressable guest memory (read/write(address, buffer, length))
// to the interpreter's big-endian word callbacks. Memory remains owned by
// the runtime; no guest address is ever converted to a host pointer.
template<class GuestMemory>
ReadWord MakeBigEndianReadWord(GuestMemory& memory) {
  return [&memory](uint32_t address, uint32_t& value) {
    uint8_t bytes[4]{};
    if ((address & 3u) != 0 || !memory.read(address, bytes, sizeof(bytes)))
      return false;
    value = (uint32_t(bytes[0]) << 24) | (uint32_t(bytes[1]) << 16) |
            (uint32_t(bytes[2]) << 8) | uint32_t(bytes[3]);
    return true;
  };
}

template<class GuestMemory>
WriteWord MakeBigEndianWriteWord(GuestMemory& memory) {
  return [&memory](uint32_t address, uint32_t value) {
    const uint8_t bytes[4] = {uint8_t(value >> 24), uint8_t(value >> 16),
                              uint8_t(value >> 8), uint8_t(value)};
    return (address & 3u) == 0 && memory.write(address, bytes, sizeof(bytes));
  };
}
} // namespace alliance::cpu
