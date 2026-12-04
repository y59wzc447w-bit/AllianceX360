#include "../src/ppc_guest_runner.hpp"
#include <cassert>
#include <unordered_map>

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
  return 0;
}
