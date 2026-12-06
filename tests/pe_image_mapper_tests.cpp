#include "pe_image_mapper.hpp"

#include <cassert>
#include <cstdint>
#include <vector>
#include <algorithm>

using namespace alliance::runtime;

struct FakeMemory {
  uint32_t base = 0;
  std::vector<uint8_t> bytes;
  bool failWrite = false;
  unsigned releases = 0;

  bool reserve(uint32_t address, size_t size) {
    if (base || !address || !size) return false;
    base = address;
    bytes.assign(size, 0);
    return true;
  }
  bool write(uint32_t address, const uint8_t* data, size_t size) {
    if (failWrite || address != base || size != bytes.size()) return false;
    std::copy_n(data, size, bytes.data());
    return true;
  }
  bool release(uint32_t address) {
    if (address != base) return false;
    ++releases;
    base = 0;
    bytes.clear();
    return true;
  }
  bool read32(uint32_t address, uint32_t& value) const {
    if (address < base || uint64_t(address) + 4 > uint64_t(base) + bytes.size()) return false;
    const auto* p = bytes.data() + (address - base);
    value = uint32_t(p[0]) | (uint32_t(p[1]) << 8) |
            (uint32_t(p[2]) << 16) | (uint32_t(p[3]) << 24);
    return true;
  }
};

static void put16(std::vector<uint8_t>& b, size_t o, uint16_t v) {
  b[o] = uint8_t(v); b[o + 1] = uint8_t(v >> 8);
}
static void put32(std::vector<uint8_t>& b, size_t o, uint32_t v) {
  b[o] = uint8_t(v); b[o + 1] = uint8_t(v >> 8);
  b[o + 2] = uint8_t(v >> 16); b[o + 3] = uint8_t(v >> 24);
}

static std::vector<uint8_t> makePe(uint16_t machine = 0x01f0, uint32_t characteristics = 0x60000020u) {
  std::vector<uint8_t> b(0x400, 0);
  b[0] = 'M'; b[1] = 'Z'; put32(b, 0x3c, 0x80);
  b[0x80] = 'P'; b[0x81] = 'E';
  const size_t coff = 0x84, opt = coff + 20, sh = opt + 224;
  put16(b, coff, machine); put16(b, coff + 2, 1); put16(b, coff + 16, 224);
  put16(b, opt, 0x10b);
  put32(b, opt + 16, 0x1000);       // AddressOfEntryPoint
  put32(b, opt + 28, 0x82000000);   // ImageBase
  put32(b, opt + 56, 0x2000);       // SizeOfImage
  put32(b, opt + 60, 0x200);        // SizeOfHeaders
  put32(b, opt + 92, 16);           // NumberOfRvaAndSizes
  put32(b, sh + 8, 0x1000);         // VirtualSize
  put32(b, sh + 12, 0x1000);        // VirtualAddress
  put32(b, sh + 16, 0x200);         // SizeOfRawData
  put32(b, sh + 20, 0x200);         // PointerToRawData
  put32(b, sh + 36, characteristics);
  return b;
}

static void testMapsValidPowerPcPe() {
  auto image = makePe();
  FakeMemory memory;
  const auto result = PeImageMapper{}.map(image, 0x82000000u, memory);
  assert(result.status == PeMapStatus::Mapped);
  assert(result.base == 0x82000000u && result.size == 0x2000u);
  assert(result.entryPoint == 0x82001000u);
  assert(memory.base == result.base && memory.bytes.size() == result.size);
}

static void testRejectsUnsupportedMachine() {
  auto image = makePe(0x8664);
  FakeMemory memory;
  assert(PeImageMapper{}.map(image, 0x82000000u, memory).status == PeMapStatus::UnsupportedMachine);
  assert(memory.base == 0);
}

static void testRejectsNonExecutableEntryPoint() {
  auto image = makePe(0x01f0, 0x40000040u);
  FakeMemory memory;
  assert(PeImageMapper{}.map(image, 0x82000000u, memory).status == PeMapStatus::InvalidImage);
  assert(memory.base == 0);
}

static void testAppliesHighLowRelocations() {
  auto image = makePe();
  const size_t opt = 0x98;
  put32(image, opt + 96 + 5 * 8, 0x1100);
  put32(image, opt + 96 + 5 * 8 + 4, 10);
  put32(image, 0x220, 0x82001234u);
  put32(image, 0x300, 0x1000); // relocation page RVA
  put32(image, 0x304, 10);     // block size
  put16(image, 0x308, 0x3020); // HIGHLOW at page offset 0x20
  FakeMemory memory;
  const auto result = PeImageMapper{}.map(image, 0x83000000u, memory);
  assert(result.status == PeMapStatus::Mapped);
  uint32_t relocated = 0;
  assert(memory.read32(0x83001020u, relocated));
  assert(relocated == 0x83001234u);
}

static void testRejectsCrossPageRelocation() {
  auto image = makePe();
  const size_t opt = 0x98;
  put32(image, opt + 96 + 5 * 8, 0x1100);
  put32(image, opt + 96 + 5 * 8 + 4, 10);
  put32(image, 0x300, 0x1000);
  put32(image, 0x304, 10);
  put16(image, 0x308, 0x3ffe); // HIGHLOW crosses the 4 KiB page boundary
  FakeMemory memory;
  assert(PeImageMapper{}.map(image, 0x83000000u, memory).status == PeMapStatus::RelocationInvalid);
  assert(memory.base == 0);
}

static void testWriteFailureRollsBackReservation() {
  auto image = makePe();
  FakeMemory memory;
  memory.failWrite = true;
  assert(PeImageMapper{}.map(image, 0x82000000u, memory).status == PeMapStatus::MemoryError);
  assert(memory.base == 0 && memory.bytes.empty() && memory.releases == 1);
}

int main() {
  testMapsValidPowerPcPe();
  testRejectsUnsupportedMachine();
  testRejectsNonExecutableEntryPoint();
  testAppliesHighLowRelocations();
  testRejectsCrossPageRelocation();
  testWriteFailureRollsBackReservation();
  return 0;
}
