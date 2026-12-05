#include "../src/xex_lzx.hpp"
#include <cassert>
#include <cstdint>
#include <vector>

int main() {
  alliance::runtime::LzxHuffmanTable table;
  assert(table.build({1, 2, 2}));
  // LSB-first byte storage of a little-endian 16-bit LZX bit word:
  // word 0x4000 is consumed as bits 0,1,0 -> symbols 0,1.
  std::vector<uint8_t> bits{0x00, 0x40};
  alliance::runtime::LzxBitReader reader(bits);
  uint32_t symbol = 99;
  assert(table.decode(reader, symbol) && symbol == 0);
  assert(table.decode(reader, symbol) && symbol == 1);

  alliance::runtime::LzxHuffmanTable invalid;
  assert(!invalid.build({0, 0, 0}));
  assert(!invalid.build({1, 1, 1})); // oversubscribed one-bit tree
  assert(!invalid.build({17}, 16));
  return 0;
}
