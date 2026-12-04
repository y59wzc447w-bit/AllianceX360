#include "../src/ppc_guest_runner.hpp"
#include <cassert>
#include <unordered_map>
#include <array>
#include <cstdint>

int main() {
  using namespace alliance::cpu;
  PpcState cpu{}; cpu.pc=0x1000;
  std::unordered_map<uint32_t,uint32_t> guest;
  guest[0x1000]=(14u<<26)|(3u<<21)|9u; // addi r3,0,9
  guest[0x1004]=(18u<<26)|1u;          // b to itself (at 0x1004)
  auto rd=[&](uint32_t a,uint32_t&v){auto i=guest.find(a);if(i==guest.end())return false;v=i->second;return true;};
  auto wr=[&](uint32_t a,uint32_t v){guest[a]=v;return true;};
  auto first=ExecuteGuestSlice(cpu,1,rd,wr);
  assert(first.status==StepStatus::Ok&&first.executed==1&&cpu.gpr[3]==9&&cpu.pc==0x1004);
  auto loop=ExecuteGuestSlice(cpu,8,rd,wr);
  assert(loop.status==StepStatus::Ok&&loop.executed==8&&cpu.pc==0x1004);

  struct Context { std::array<uint64_t,32> gpr{}; uint32_t pc=0,lr=0,ctr=0,xer=0,cr=0; } ctx;
  std::array<uint8_t,16> bytes{};
  const uint32_t addi=(14u<<26)|(4u<<21)|0x2au;
  bytes[0]=uint8_t(addi>>24);bytes[1]=uint8_t(addi>>16);bytes[2]=uint8_t(addi>>8);bytes[3]=uint8_t(addi);
  auto rb=[&](uint32_t a,void*out,size_t n){if(a>bytes.size()||n>bytes.size()-a)return false;auto*p=static_cast<uint8_t*>(out);for(size_t i=0;i<n;++i)p[i]=bytes[a+i];return true;};
  auto wb=[&](uint32_t a,const void*in,size_t n){if(a>bytes.size()||n>bytes.size()-a)return false;auto*p=static_cast<const uint8_t*>(in);for(size_t i=0;i<n;++i)bytes[a+i]=p[i];return true;};
  auto bridged=ExecutePpcContextSlice(ctx,1,rb,wb);
  assert(bridged.status==StepStatus::Ok&&bridged.executed==1&&ctx.gpr[4]==42&&ctx.pc==4);
  return 0;
}
