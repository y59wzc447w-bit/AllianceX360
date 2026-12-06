#include "../src/ppc_address_space_adapter.hpp"
#include <array>
#include <cassert>
#include <cstdint>

struct TestMemory {
  std::array<uint8_t,64> bytes{};
  bool read(uint32_t a,void*out,size_t n) const {
    if(a>bytes.size()||n>bytes.size()-a)return false;
    auto*p=static_cast<uint8_t*>(out);for(size_t i=0;i<n;++i)p[i]=bytes[a+i];return true;
  }
  bool write(uint32_t a,const void*in,size_t n) {
    if(a>bytes.size()||n>bytes.size()-a)return false;
    auto*p=static_cast<const uint8_t*>(in);for(size_t i=0;i<n;++i)bytes[a+i]=p[i];return true;
  }
};
int main(){
  using namespace alliance::cpu;
  TestMemory mem;
  auto rd=MakeBigEndianReadWord(mem);auto wr=MakeBigEndianWriteWord(mem);
  assert(wr(4,0x38600009u));
  uint32_t v=0;assert(rd(4,v)&&v==0x38600009u);
  assert(!rd(3,v));assert(!wr(61,0x12345678));
  PpcState cpu{};cpu.pc=4;
  mem.write(8,mem.bytes.data()+4,4);
  auto slice=ExecuteGuestSlice(cpu,1,rd,wr);
  assert(slice.status==StepStatus::Ok&&slice.executed==1&&cpu.gpr[3]==9);
  return 0;
}
