#pragma once

#include "third_party/mspack/system.h"
#include "third_party/mspack/lzx.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <vector>

namespace alliance::runtime {
namespace mspack_detail {
struct MemoryFile {
  const uint8_t* input = nullptr;
  size_t inputSize = 0;
  size_t inputOffset = 0;
  uint8_t* output = nullptr;
  size_t outputSize = 0;
  size_t outputOffset = 0;
};

inline int readMemory(mspack_file* raw, void* buffer, int bytes) {
  if (!raw || !buffer || bytes < 0) return -1;
  auto* file = reinterpret_cast<MemoryFile*>(raw);
  const size_t count = std::min(static_cast<size_t>(bytes),
                                file->inputSize - std::min(file->inputOffset, file->inputSize));
  if (count) std::memcpy(buffer, file->input + file->inputOffset, count);
  file->inputOffset += count;
  return static_cast<int>(count);
}
inline int writeMemory(mspack_file* raw, void* buffer, int bytes) {
  if (!raw || !buffer || bytes < 0) return -1;
  auto* file = reinterpret_cast<MemoryFile*>(raw);
  const size_t count = static_cast<size_t>(bytes);
  if (file->outputOffset > file->outputSize ||
      count > file->outputSize - file->outputOffset) return -1;
  std::memcpy(file->output + file->outputOffset, buffer, count);
  file->outputOffset += count;
  return bytes;
}
inline void* allocate(mspack_system*, size_t bytes) { return std::calloc(1, bytes); }
inline void release(void* ptr) { std::free(ptr); }
inline void copyMemory(void* src, void* dest, size_t bytes) { std::memcpy(dest, src, bytes); }
}  // namespace mspack_detail

// Uses the reference libmspack LZX decoder used by Xenia. The output length
// must come from the XEX image-size field; maxOutputBytes is an independent cap.
inline bool DecodeLzxWithMspack(const std::vector<uint8_t>& stream,
                                uint32_t windowBits,
                                size_t expectedOutputBytes,
                                std::vector<uint8_t>& output,
                                size_t maxOutputBytes = 256u * 1024u * 1024u) {
  if (stream.empty() || windowBits < 15 || windowBits > 21 ||
      expectedOutputBytes == 0 || expectedOutputBytes > maxOutputBytes ||
      expectedOutputBytes > static_cast<size_t>(std::numeric_limits<off_t>::max()) ||
      stream.size() > static_cast<size_t>(std::numeric_limits<int>::max()) ||
      expectedOutputBytes > static_cast<size_t>(std::numeric_limits<int>::max()))
    return false;

  std::vector<uint8_t> staged;
  try { staged.resize(expectedOutputBytes); } catch (...) { return false; }

  mspack_detail::MemoryFile input{stream.data(), stream.size(), 0, nullptr, 0, 0};
  mspack_detail::MemoryFile dest{nullptr, 0, 0, staged.data(), staged.size(), 0};
  mspack_system system{};
  system.read = &mspack_detail::readMemory;
  system.write = &mspack_detail::writeMemory;
  system.alloc = &mspack_detail::allocate;
  system.free = &mspack_detail::release;
  system.copy = &mspack_detail::copyMemory;

  auto* decoder = lzxd_init(&system,
      reinterpret_cast<mspack_file*>(&input),
      reinterpret_cast<mspack_file*>(&dest),
      static_cast<int>(windowBits), 0, 0x8000,
      static_cast<off_t>(expectedOutputBytes), 0);
  if (!decoder) return false;
  const int result = lzxd_decompress(decoder, static_cast<off_t>(expectedOutputBytes));
  lzxd_free(decoder);
  if (result != MSPACK_ERR_OK || dest.outputOffset != expectedOutputBytes)
    return false;
  output.swap(staged);
  return true;
}
}  // namespace alliance::runtime
