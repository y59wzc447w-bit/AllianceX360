#include "../src/ppc_interpreter.hpp"
#include <cassert>
#include <cstdint>
#include <unordered_map>

int main() {
  using namespace alliance::cpu;
  PpcState s{};
  s.pc = 0x1000;
  std::unordered_map<uint32_t,uint32_t> mem;
  mem[0x1000] = (14u<<26) | (3u<<21) | 7u; // addi r3,0,7
  mem[0x1004] = (14u<<26) | (4u<<21) | (3u<<16) | 0xfffeu; // addi r4,r3,-2
  mem[0x1008] = (24u<<26) | (4u<<21) | (4u<<16) | 0x00a5u; // ori r4,r4,0xa5
  auto read = [&](uint32_t a,uint32_t& v){ auto i=mem.find(a); if(i==mem.end())return false;v=i->second;return true;};
  auto write = [&](uint32_t a,uint32_t v){mem[a]=v;return true;};
  uint32_t executed=0;
  assert(Run(s,3,read,write,executed)==StepStatus::Ok);
  assert(executed==3 && s.instructions==3 && s.pc==0x100c);
  assert(s.gpr[3]==7 && s.gpr[4]==(5u|0xa5u));
  assert(Step(s,read,write)==StepStatus::MemoryFault);
  s.pc=0x1001;
  assert(Step(s,read,write)==StepStatus::AlignmentFault);
  return 0;
}
