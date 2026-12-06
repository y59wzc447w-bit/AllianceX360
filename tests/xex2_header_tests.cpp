#include "../src/xex2_header.hpp"
#include <cassert>
#include <cstdint>
#include <vector>

static void Put32(std::vector<uint8_t>& b, size_t at, uint32_t v) {
  b[at]=uint8_t(v>>24); b[at+1]=uint8_t(v>>16);
  b[at+2]=uint8_t(v>>8); b[at+3]=uint8_t(v);
}
int main() {
  std::vector<uint8_t> b(0x40,0);
  b[0]='X'; b[1]='E'; b[2]='X'; b[3]='2';
  Put32(b,4,1); Put32(b,8,0x30); Put32(b,0x10,0x20);
  Put32(b,0x14,2); Put32(b,0x18,0x000002ff); Put32(b,0x1c,0x28);
  Put32(b,0x20,0x000003ff); Put32(b,0x24,0x2c);
  alliance::runtime::Xex2HeaderView view;
  assert(alliance::runtime::ParseXex2Header(b,view));
  assert(view.moduleFlags==1 && view.peDataOffset==0x30);
  assert(view.securityInfoOffset==0x20 && view.optionalHeaders.size()==2);
  assert(view.optionalHeaders[1].key==0x3ff && view.optionalHeaders[1].value==0x2c);
  // Optional offsets may legally be absent (zero), but nonzero security
  // metadata must point to a complete four-byte structure prefix.
  auto zeroOffsets=b; Put32(zeroOffsets,8,0); Put32(zeroOffsets,0x10,0);
  assert(alliance::runtime::ParseXex2Header(zeroOffsets,view));
  auto badSecurity=b; Put32(badSecurity,0x10,0x3e);
  assert(!alliance::runtime::ParseXex2Header(badSecurity,view));
  auto bad=b; Put32(bad,0x14,0xffffffff); assert(!alliance::runtime::ParseXex2Header(bad,view));
  bad=b; bad[0]='N'; assert(!alliance::runtime::ParseXex2Header(bad,view));
  return 0;
}
