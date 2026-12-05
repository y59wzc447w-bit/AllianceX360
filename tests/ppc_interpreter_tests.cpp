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
  // bclr obeys BO/BI and captures its old LR target before LK writes.
  s.pc=0x1000; s.lr=0x2000; s.cr=0; s.ctr=2;
  mem[0x1000]=(19u<<26)|(20u<<21)|(0u<<16)|(16u<<1); // bclr with CTR/CR ignored
  assert(Step(s,read,write)==StepStatus::Ok && s.pc==0x2000);
  // A CR-required branch with the bit clear is not taken.
  s.pc=0x1000; s.lr=0x2000; s.cr=0; s.ctr=2;
  mem[0x1000]=(19u<<26)|(12u<<21)|(0u<<16)|(16u<<1);
  // BO=4 ignores CTR but requires the selected CR bit.
  mem[0x1000]=(19u<<26)|(4u<<21)|(0u<<16)|(16u<<1);
  assert(Step(s,read,write)==StepStatus::Ok && s.pc==0x1004);
  // LK must store fall-through while branch target uses the captured old LR.
  s.pc=0x1000; s.lr=0x2000; s.cr=0; s.ctr=2;
  mem[0x1000]=(19u<<26)|(20u<<21)|(0u<<16)|(16u<<1)|1u;
  assert(Step(s,read,write)==StepStatus::Ok && s.pc==0x2000 && s.lr==0x1004);
  // bc decrements CTR and branches while the post-decrement CTR is nonzero (bdnz-style).
  s.pc=0x1000; s.ctr=2; s.cr=0;
  mem[0x1000]=(16u<<26)|(0u<<21)|(0u<<16)|8u;
  assert(Step(s,read,write)==StepStatus::Ok && s.ctr==1 && s.pc==0x1008);
  s.pc=0x1000; s.ctr=1; s.cr=0;
  assert(Step(s,read,write)==StepStatus::Ok && s.ctr==0 && s.pc==0x1004);
  // cmpwi writes the selected CR field, including sticky XER[SO].
  s.pc=0x1000; s.gpr[5]=0xffffffffu; s.xer=0x80000000u; s.cr=0;
  mem[0x1000]=(11u<<26)|(2u<<23)|(5u<<16)|1u; // cmpwi cr2,r5,1
  assert(Step(s,read,write)==StepStatus::Ok);
  assert(((s.cr>>20)&0xfu)==9u); // LT | SO
  s.pc=0x1000; s.gpr[5]=1; s.xer=0; s.cr=0;
  mem[0x1000]=(11u<<26)|(2u<<23)|(5u<<16)|1u;
  assert(Step(s,read,write)==StepStatus::Ok && ((s.cr>>20)&0xfu)==2u);
  // cmplwi compares unsigned values and updates only its selected CR field.
  s.pc=0x1000; s.gpr[6]=0xffffffffu; s.xer=0; s.cr=0x12345678u;
  mem[0x1000]=(10u<<26)|(1u<<23)|(6u<<16)|0xffffu; // cmplwi cr1,r6,65535
  assert(Step(s,read,write)==StepStatus::Ok);
  assert(((s.cr>>24)&0xfu)==4u && (s.cr&0x00ffffffu)==0x00345678u);
  s.pc=0x1000; s.gpr[6]=65535u; s.cr=0;
  mem[0x1000]=(10u<<26)|(1u<<23)|(6u<<16)|0xffffu;
  assert(Step(s,read,write)==StepStatus::Ok && ((s.cr>>24)&0xfu)==2u);
  // addic. produces carry and records the signed result in CR0.
  s.pc=0x1000; s.gpr[7]=0xffffffffu; s.xer=0x80000000u; s.cr=0;
  mem[0x1000]=(13u<<26)|(8u<<21)|(7u<<16)|1u; // addic. r8,r7,1
  assert(Step(s,read,write)==StepStatus::Ok);
  assert(s.gpr[8]==0u && (s.xer&(1u<<29)) && ((s.cr>>28)&0xfu)==3u); // EQ|SO
  s.pc=0x1000; s.gpr[7]=5; s.xer=0; s.cr=0;
  mem[0x1000]=(12u<<26)|(8u<<21)|(7u<<16)|3u; // addic r8,r7,3
  assert(Step(s,read,write)==StepStatus::Ok && s.gpr[8]==8u && !(s.xer&(1u<<29)));
  // andi. / andis. mask immediate and update CR0 while preserving CR1-CR7.
  s.pc=0x1000; s.gpr[9]=0xf1234567u; s.xer=0x80000000u; s.cr=0x01234567u;
  mem[0x1000]=(28u<<26)|(9u<<21)|(10u<<16)|0x00ffu; // andi. r10,r9,0xff
  assert(Step(s,read,write)==StepStatus::Ok);
  assert(s.gpr[10]==0x67u && ((s.cr>>28)&0xfu)==5u && (s.cr&0x0fffffffu)==0x01234567u);
  s.pc=0x1000; s.gpr[9]=0x80010000u; s.xer=0; s.cr=0;
  mem[0x1000]=(29u<<26)|(9u<<21)|(10u<<16)|0x8000u; // andis. r10,r9,0x8000
  assert(Step(s,read,write)==StepStatus::Ok && s.gpr[10]==0x80000000u && ((s.cr>>28)&0xfu)==8u);
  // subfic computes SIMM-rA and sets CA iff no unsigned borrow occurs.
  s.pc=0x1000; s.gpr[11]=3; s.xer=1u<<29; s.cr=0;
  mem[0x1000]=(8u<<26)|(12u<<21)|(11u<<16)|10u; // subfic r12,r11,10
  assert(Step(s,read,write)==StepStatus::Ok && s.gpr[12]==7u && (s.xer&(1u<<29)));
  s.pc=0x1000; s.gpr[11]=11; s.xer=1u<<29;
  mem[0x1000]=(8u<<26)|(12u<<21)|(11u<<16)|10u;
  assert(Step(s,read,write)==StepStatus::Ok && s.gpr[12]==0xffffffffu && !(s.xer&(1u<<29)));
  s.pc=0x1000; s.gpr[11]=0xffffffffu; s.xer=0;
  mem[0x1000]=(8u<<26)|(12u<<21)|(11u<<16)|0xffffu; // -1 - 0xffffffff = 0
  assert(Step(s,read,write)==StepStatus::Ok && s.gpr[12]==0u && (s.xer&(1u<<29)));
  // mulli uses signed operands and retains the low 32 bits; XER/CR are untouched.
  s.pc=0x1000; s.gpr[13]=0xfffffffeu; s.xer=0x20000000u; s.cr=0x76543210u;
  mem[0x1000]=(7u<<26)|(14u<<21)|(13u<<16)|3u; // mulli r14,r13,3
  assert(Step(s,read,write)==StepStatus::Ok && s.gpr[14]==0xfffffffau);
  assert(s.xer==0x20000000u && s.cr==0x76543210u);
  s.pc=0x1000; s.gpr[13]=0x40000000u;
  mem[0x1000]=(7u<<26)|(14u<<21)|(13u<<16)|4u;
  assert(Step(s,read,write)==StepStatus::Ok && s.gpr[14]==0u);
  // Extended subf (rB-rA) and neg (0-rA), without record-bit side effects.
  s.pc=0x1000; s.gpr[15]=9; s.gpr[16]=4; s.cr=0x12345678u; s.xer=0x40000000u;
  mem[0x1000]=(31u<<26)|(17u<<21)|(15u<<16)|(16u<<11)|(40u<<1); // subf r17,r15,r16
  assert(Step(s,read,write)==StepStatus::Ok && s.gpr[17]==0xfffffffbu);
  assert(s.cr==0x12345678u && s.xer==0x40000000u);
  s.pc=0x1000; s.gpr[15]=7;
  mem[0x1000]=(31u<<26)|(18u<<21)|(15u<<16)|(104u<<1); // neg r18,r15
  assert(Step(s,read,write)==StepStatus::Ok && s.gpr[18]==0xfffffff9u);
  // rlwimi inserts only the selected rotated bits and preserves the rest.
  s.pc=0x1000; s.gpr[1]=0x12345678u; s.gpr[2]=0xaabbccddu; s.cr=0x12345678u;
  mem[0x1000]=(20u<<26)|(1u<<21)|(2u<<16)|(8u<<11)|(8u<<6)|(15u<<1);
  assert(Step(s,read,write)==StepStatus::Ok && s.gpr[2]==0xaa56ccddu && s.cr==0x12345678u);
  // rlwnm uses the low five bits of RB as the rotate count.
  s.pc=0x1000; s.gpr[3]=0x12345678u; s.gpr[4]=0; s.gpr[5]=4; s.xer=0; s.cr=0x01234567u;
  mem[0x1000]=(23u<<26)|(3u<<21)|(4u<<16)|(5u<<11)|(0u<<6)|(7u<<1)|1u;
  assert(Step(s,read,write)==StepStatus::Ok && s.gpr[4]==0x23000000u);
  assert(((s.cr>>28)&0xfu)==4u && (s.cr&0x0fffffffu)==0x01234567u);
  // xori/xoris immediate forms preserve unrelated state and shift xoris by 16.
  s.pc=0x1000; s.gpr[6]=0x12345678u; s.cr=0x87654321u; s.xer=0x20000000u;
  mem[0x1000]=(26u<<26)|(6u<<21)|(7u<<16)|0x00ffu;
  assert(Step(s,read,write)==StepStatus::Ok && s.gpr[7]==0x12345687u);
  s.pc=0x1000;
  mem[0x1000]=(27u<<26)|(6u<<21)|(8u<<16)|0x00ffu;
  assert(Step(s,read,write)==StepStatus::Ok && s.gpr[8]==0x12cb5678u);
  assert(s.cr==0x87654321u && s.xer==0x20000000u);
  // Logical word shifts zero-fill and treat counts >= 32 as zero.
  s.pc=0x1000; s.gpr[9]=0x80000001u; s.gpr[10]=1u;
  mem[0x1000]=(31u<<26)|(11u<<21)|(9u<<16)|(10u<<11)|(24u<<1); // slw r11,r9,r10
  assert(Step(s,read,write)==StepStatus::Ok && s.gpr[11]==2u);
  s.pc=0x1000; s.gpr[10]=32u;
  mem[0x1000]=(31u<<26)|(11u<<21)|(9u<<16)|(10u<<11)|(536u<<1); // srw r11,r9,r10
  assert(Step(s,read,write)==StepStatus::Ok && s.gpr[11]==0u);
  // Arithmetic shifts sign-extend and set CA only for negative values with shifted-out 1s.
  s.pc=0x1000; s.gpr[9]=0x80000003u; s.gpr[10]=1u; s.xer=0;
  mem[0x1000]=(31u<<26)|(11u<<21)|(9u<<16)|(10u<<11)|(792u<<1); // sraw r11,r9,r10
  assert(Step(s,read,write)==StepStatus::Ok && s.gpr[11]==0xc0000001u && (s.xer&(1u<<29)));
  s.pc=0x1000; s.gpr[9]=0x80000000u; s.xer=1u<<29;
  mem[0x1000]=(31u<<26)|(11u<<21)|(9u<<16)|(1u<<11)|(824u<<1); // srawi r11,r9,1
  assert(Step(s,read,write)==StepStatus::Ok && s.gpr[11]==0xc0000000u && !(s.xer&(1u<<29)));
  // Register compares select CR fields; cmpw is signed, cmplw unsigned.
  s.pc=0x1000; s.gpr[12]=0xffffffffu; s.gpr[13]=1u; s.xer=0x80000000u; s.cr=0x01234567u;
  mem[0x1000]=(31u<<26)|(3u<<23)|(12u<<16)|(13u<<11)|(0u<<1); // cmpw cr3,r12,r13
  assert(Step(s,read,write)==StepStatus::Ok);
  assert(((s.cr>>16)&0xfu)==9u && (s.cr&0x0000ffffu)==0x4567u);
  s.pc=0x1000; s.xer=0; s.cr=0;
  mem[0x1000]=(31u<<26)|(3u<<23)|(12u<<16)|(13u<<11)|(32u<<1); // cmplw cr3,r12,r13
  assert(Step(s,read,write)==StepStatus::Ok && ((s.cr>>16)&0xfu)==4u);
  s.pc=0x1000; s.gpr[12]=9u; s.gpr[13]=9u;
  mem[0x1000]=(31u<<26)|(12u<<16)|(13u<<11)|(0u<<1); // cmpw cr0,r12,r13
  assert(Step(s,read,write)==StepStatus::Ok && ((s.cr>>28)&0xfu)==2u);
  // Carry-in arithmetic family: addze/addme and subtract-from-zero variants.
  s.pc=0x1000; s.gpr[4]=0xffffffffu; s.xer=1u<<29; s.cr=0x12345678u;
  mem[0x1000]=(31u<<26)|(3u<<21)|(4u<<16)|(202u<<1); // addze r3,r4
  assert(Step(s,read,write)==StepStatus::Ok && s.gpr[3]==0u && (s.xer&(1u<<29)));
  s.pc=0x1000; s.gpr[4]=7u; s.xer=0;
  mem[0x1000]=(31u<<26)|(3u<<21)|(4u<<16)|(202u<<1);
  assert(Step(s,read,write)==StepStatus::Ok && s.gpr[3]==7u && !(s.xer&(1u<<29)));
  s.pc=0x1000; s.gpr[5]=4u; s.xer=1u<<29;
  mem[0x1000]=(31u<<26)|(6u<<21)|(5u<<16)|(234u<<1); // addme r6,r5
  assert(Step(s,read,write)==StepStatus::Ok && s.gpr[6]==4u && (s.xer&(1u<<29)));
  s.pc=0x1000; s.gpr[5]=4u; s.xer=0;
  assert(Step(s,read,write)==StepStatus::Ok && s.gpr[6]==3u && (s.xer&(1u<<29)));
  s.pc=0x1000; s.gpr[7]=0u; s.xer=1u<<29;
  mem[0x1000]=(31u<<26)|(8u<<21)|(7u<<16)|(200u<<1); // subfze r8,r7
  assert(Step(s,read,write)==StepStatus::Ok && s.gpr[8]==0u && (s.xer&(1u<<29)));
  s.pc=0x1000; s.gpr[7]=0u; s.xer=0;
  assert(Step(s,read,write)==StepStatus::Ok && s.gpr[8]==0xffffffffu && !(s.xer&(1u<<29)));
  s.pc=0x1000; s.gpr[9]=0u; s.xer=1u<<29;
  mem[0x1000]=(31u<<26)|(10u<<21)|(9u<<16)|(232u<<1); // subfme r10,r9
  assert(Step(s,read,write)==StepStatus::Ok && s.gpr[10]==0u && (s.xer&(1u<<29)));
  s.pc=0x1000; s.gpr[9]=0u; s.xer=0;
  assert(Step(s,read,write)==StepStatus::Ok && s.gpr[10]==0xffffffffu && !(s.xer&(1u<<29)));
  // X-form multiply/divide arithmetic tests.
  s.pc=0x1000; s.gpr[11]=0xfffffffeu; s.gpr[12]=3u; s.cr=0x12345678u; s.xer=0x20000000u;
  mem[0x1000]=(31u<<26)|(10u<<21)|(11u<<16)|(12u<<11)|(235u<<1); // mullw
  assert(Step(s,read,write)==StepStatus::Ok && s.gpr[10]==0xfffffffau);
  assert(s.cr==0x12345678u && s.xer==0x20000000u);
  s.pc=0x1000; s.gpr[11]=0xfffffff9u; s.gpr[12]=2u;
  mem[0x1000]=(31u<<26)|(10u<<21)|(11u<<16)|(12u<<11)|(491u<<1); // divw -7/2
  assert(Step(s,read,write)==StepStatus::Ok && s.gpr[10]==0xfffffffdu);
  s.pc=0x1000; s.gpr[11]=0xffffffffu; s.gpr[12]=2u;
  mem[0x1000]=(31u<<26)|(10u<<21)|(11u<<16)|(12u<<11)|(459u<<1); // divwu
  assert(Step(s,read,write)==StepStatus::Ok && s.gpr[10]==0x7fffffffu);
  s.pc=0x1000; s.gpr[10]=0xfeedfaceu; s.gpr[12]=0u;
  mem[0x1000]=(31u<<26)|(10u<<21)|(11u<<16)|(12u<<11)|(491u<<1);
  assert(Step(s,read,write)==StepStatus::UnsupportedInstruction);
  assert(s.gpr[10]==0xfeedfaceu && s.pc==0x1000);
  s.gpr[11]=0x80000000u; s.gpr[12]=0xffffffffu;
  mem[0x1000]=(31u<<26)|(10u<<21)|(11u<<16)|(12u<<11)|(491u<<1);
  assert(Step(s,read,write)==StepStatus::UnsupportedInstruction);
  assert(s.gpr[10]==0xfeedfaceu && s.pc==0x1000);
  return 0;
}
