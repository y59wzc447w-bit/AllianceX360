#pragma once

#include <array>
#include <cstdint>
#include <functional>
#include <string>

namespace alliance::cpu {

// Small, deterministic interpreter foundation. Guest memory access is injected;
// the core never casts guest addresses to host pointers.
enum class StepStatus : uint8_t {
  Ok, InvalidOpcode, MemoryFault, AlignmentFault, UnsupportedInstruction
};

struct PpcState {
  std::array<uint32_t, 32> gpr{};
  uint32_t pc = 0;
  uint32_t lr = 0;
  uint32_t ctr = 0;
  uint32_t xer = 0;
  uint32_t cr = 0;
  uint64_t instructions = 0;
};

using ReadWord = std::function<bool(uint32_t, uint32_t&)>;
using WriteWord = std::function<bool(uint32_t, uint32_t)>;

inline int32_t SignExtend16(uint32_t value) {
  return static_cast<int16_t>(value & 0xffffu);
}

inline bool BranchCondition(PpcState& s, uint32_t bo, uint32_t bi) {
  bool ctrOk = true;
  if ((bo & 4u) == 0) {
    --s.ctr;
    // BO[3]=1 requests CTR==0; BO[3]=0 requests CTR!=0.
    ctrOk = ((s.ctr != 0u) != ((bo & 2u) != 0));
  }
  const bool crBit = ((s.cr >> (31u - bi)) & 1u) != 0;
  const bool crOk = (bo & 16u) != 0 || crBit == ((bo & 8u) != 0);
  return ctrOk && crOk;
}

inline StepStatus Step(PpcState& s, const ReadWord& read,
                       const WriteWord& write) {
  uint32_t insn = 0;
  if ((s.pc & 3u) != 0)
    return StepStatus::AlignmentFault;
  if (!read || !read(s.pc, insn))
    return StepStatus::MemoryFault;

  const uint32_t oldPc = s.pc;
  const uint32_t nextPc = oldPc + 4u;
  const uint32_t opcode = insn >> 26;
  const uint32_t rt = (insn >> 21) & 31u;
  const uint32_t ra = (insn >> 16) & 31u;
  const uint32_t rb = (insn >> 11) & 31u;
  const int32_t imm = SignExtend16(insn);
  auto base = [&]() -> uint32_t { return ra ? s.gpr[ra] : 0u; };

  switch (opcode) {
    case 11: { // cmpwi crfD,rA,SIMM
      if (insn & (1u << 21)) return StepStatus::InvalidOpcode; // L reserved in PPC32
      const uint32_t bf = (insn >> 23) & 7u;
      const int32_t lhs = static_cast<int32_t>(s.gpr[ra]);
      const int32_t rhs = imm;
      uint32_t nibble = (lhs < rhs) ? 8u : ((lhs > rhs) ? 4u : 2u);
      if (s.xer & 0x80000000u) nibble |= 1u; // XER[SO]
      const uint32_t shift = (7u - bf) * 4u;
      s.cr = (s.cr & ~(0xfu << shift)) | (nibble << shift);
      break;
    }
    case 12: // addic (immediate, carry)
    case 13: { // addic. (also records CR0)
      const uint32_t rhs = static_cast<uint32_t>(imm);
      const uint64_t sum = uint64_t(s.gpr[ra]) + rhs;
      s.gpr[rt] = static_cast<uint32_t>(sum);
      // XER[CA] is bit 29 in the conventional 32-bit XER view.
      s.xer = (s.xer & ~(1u << 29)) | ((sum >> 32) ? (1u << 29) : 0u);
      if (opcode == 13) {
        const int32_t result = static_cast<int32_t>(s.gpr[rt]);
        uint32_t nibble = (result < 0) ? 8u : ((result > 0) ? 4u : 2u);
        if (s.xer & 0x80000000u) nibble |= 1u;
        s.cr = (s.cr & 0x0fffffffu) | (nibble << 28);
      }
      break;
    }
    case 7: { // mulli rD,rA,SIMM (signed multiply, low 32 bits)
      const int64_t product = int64_t(static_cast<int32_t>(s.gpr[ra])) * int64_t(imm);
      s.gpr[rt] = static_cast<uint32_t>(product);
      break;
    }
    case 8: { // subfic rD,rA,SIMM: SIMM - rA, CA = no borrow
      const uint32_t rhs = static_cast<uint32_t>(imm);
      const uint32_t lhs = s.gpr[ra];
      const uint32_t result = rhs - lhs;
      s.gpr[rt] = result;
      // PPC CA is set when the unsigned subtraction does not borrow.
      s.xer = (s.xer & ~(1u << 29)) | ((rhs >= lhs) ? (1u << 29) : 0u);
      break;
    }
    case 14: // addi
      s.gpr[rt] = base() + static_cast<uint32_t>(imm);
      break;
    case 15: // addis
      s.gpr[rt] = base() + (static_cast<uint32_t>(imm) << 16);
      break;
    case 10: { // cmplwi crfD,rA,UIMM
      if (insn & (1u << 21)) return StepStatus::InvalidOpcode; // L reserved
      const uint32_t bf = (insn >> 23) & 7u;
      const uint32_t lhs = s.gpr[ra];
      const uint32_t rhs = insn & 0xffffu;
      uint32_t nibble = (lhs < rhs) ? 8u : ((lhs > rhs) ? 4u : 2u);
      if (s.xer & 0x80000000u) nibble |= 1u;
      const uint32_t shift = (7u - bf) * 4u;
      s.cr = (s.cr & ~(0xfu << shift)) | (nibble << shift);
      break;
    }
    case 20: { // rlwimi rA,rS,SH,MB,ME: insert rotated masked bits
      const uint32_t rs = rt;
      const uint32_t sh = (insn >> 11) & 31u;
      const uint32_t mb = (insn >> 6) & 31u;
      const uint32_t me = (insn >> 1) & 31u;
      const uint32_t rotated = sh ? ((s.gpr[rs] << sh) | (s.gpr[rs] >> (32u - sh))) : s.gpr[rs];
      uint32_t mask = 0;
      for (uint32_t bit = mb;; bit = (bit + 1u) & 31u) {
        mask |= 1u << (31u - bit);
        if (bit == me) break;
      }
      s.gpr[ra] = (s.gpr[ra] & ~mask) | (rotated & mask);
      if (insn & 1u) {
        const int32_t value = static_cast<int32_t>(s.gpr[ra]);
        uint32_t nibble = value < 0 ? 8u : (value > 0 ? 4u : 2u);
        if (s.xer & 0x80000000u) nibble |= 1u;
        s.cr = (s.cr & 0x0fffffffu) | (nibble << 28);
      }
      break;
    }
    case 23: { // rlwnm rA,rS,rB,MB,ME
      const uint32_t rs = rt;
      const uint32_t sh = s.gpr[rb] & 31u;
      const uint32_t mb = (insn >> 6) & 31u;
      const uint32_t me = (insn >> 1) & 31u;
      const uint32_t rotated = sh ? ((s.gpr[rs] << sh) | (s.gpr[rs] >> (32u - sh))) : s.gpr[rs];
      uint32_t mask = 0;
      for (uint32_t bit = mb;; bit = (bit + 1u) & 31u) {
        mask |= 1u << (31u - bit);
        if (bit == me) break;
      }
      s.gpr[ra] = rotated & mask;
      if (insn & 1u) {
        const int32_t value = static_cast<int32_t>(s.gpr[ra]);
        uint32_t nibble = value < 0 ? 8u : (value > 0 ? 4u : 2u);
        if (s.xer & 0x80000000u) nibble |= 1u;
        s.cr = (s.cr & 0x0fffffffu) | (nibble << 28);
      }
      break;
    }
    case 21: { // rlwinm rA,rS,SH,MB,ME
      const uint32_t rs = rt;
      const uint32_t sh = (insn >> 11) & 31u;
      const uint32_t mb = (insn >> 6) & 31u;
      const uint32_t me = (insn >> 1) & 31u;
      const uint32_t rotated = sh ? ((s.gpr[rs] << sh) | (s.gpr[rs] >> (32u - sh))) : s.gpr[rs];
      uint32_t mask = 0;
      for (uint32_t bit = mb;; bit = (bit + 1u) & 31u) {
        mask |= 1u << (31u - bit); // PPC mask bit numbering is MSB-first
        if (bit == me) break;
      }
      s.gpr[ra] = rotated & mask;
      if (insn & 1u) {
        const int32_t value = static_cast<int32_t>(s.gpr[ra]);
        uint32_t nibble = value < 0 ? 8u : (value > 0 ? 4u : 2u);
        if (s.xer & 0x80000000u) nibble |= 1u;
        s.cr = (s.cr & 0x0fffffffu) | (nibble << 28);
      }
      break;
    }
    case 28: // andi. (RS & UIMM -> RA, record CR0)
    case 29: { // andis. (RS & UIMM<<16 -> RA, record CR0)
      const uint32_t rs = rt;
      const uint32_t mask = (insn & 0xffffu) << (opcode == 29 ? 16u : 0u);
      s.gpr[ra] = s.gpr[rs] & mask;
      const int32_t result = static_cast<int32_t>(s.gpr[ra]);
      uint32_t nibble = result < 0 ? 8u : (result > 0 ? 4u : 2u);
      if (s.xer & 0x80000000u) nibble |= 1u;
      s.cr = (s.cr & 0x0fffffffu) | (nibble << 28);
      break;
    }
    case 24: // ori
      s.gpr[ra] = s.gpr[rt] | (insn & 0xffffu);
      break;
    case 25: // oris
      s.gpr[ra] = s.gpr[rt] | ((insn & 0xffffu) << 16);
      break;
    case 26: { // xori rA,rS,UIMM
      const uint32_t rs = rt;
      s.gpr[ra] = s.gpr[rs] ^ (insn & 0xffffu);
      break;
    }
    case 27: { // xoris rA,rS,UIMM
      const uint32_t rs = rt;
      s.gpr[ra] = s.gpr[rs] ^ ((insn & 0xffffu) << 16);
      break;
    }
    case 32: // lwz
    case 33: { // lwzu
      const uint32_t addr = base() + static_cast<uint32_t>(imm);
      if (addr & 3u) return StepStatus::AlignmentFault;
      uint32_t value = 0;
      if (!read(addr, value)) return StepStatus::MemoryFault;
      s.gpr[rt] = value;
      if (opcode == 33) {
        if (!ra || ra == rt) return StepStatus::InvalidOpcode;
        s.gpr[ra] = addr;
      }
      break;
    }
    case 36: // stw
    case 37: { // stwu
      const uint32_t addr = base() + static_cast<uint32_t>(imm);
      if (addr & 3u) return StepStatus::AlignmentFault;
      if (!write || !write(addr, s.gpr[rt])) return StepStatus::MemoryFault;
      if (opcode == 37) {
        if (!ra || ra == rt) return StepStatus::InvalidOpcode;
        s.gpr[ra] = addr;
      }
      break;
    }
    case 16: { // bc / bcl (conditional relative/absolute)
      const uint32_t bo = (insn >> 21) & 31u;
      const uint32_t bi = (insn >> 16) & 31u;
      int32_t disp = static_cast<int32_t>(insn & 0x0000fffcu);
      if (disp & 0x00008000) disp |= static_cast<int32_t>(0xffff0000u);
      const bool taken = BranchCondition(s, bo, bi);
      if (insn & 1u) s.lr = nextPc;
      s.pc = taken ? ((insn & 2u) ? static_cast<uint32_t>(disp)
                                  : oldPc + static_cast<uint32_t>(disp))
                    : nextPc;
      ++s.instructions;
      return StepStatus::Ok;
    }
    case 18: { // b / bl, AA=0 only (branch displacement sign-extended)
      int32_t disp = static_cast<int32_t>(insn & 0x03fffffcu);
      if (disp & 0x02000000) disp |= static_cast<int32_t>(0xfc000000u);
      if (insn & 1u) s.lr = nextPc;
      s.pc = (insn & 2u) ? static_cast<uint32_t>(disp)
                         : oldPc + static_cast<uint32_t>(disp);
      ++s.instructions;
      return StepStatus::Ok;
    }
    case 19: { // XL-form bclr (XO=16), conditional LR target
      const uint32_t xo = (insn >> 1) & 0x3ffu;
      if (xo != 16) return StepStatus::UnsupportedInstruction;
      const uint32_t bo = (insn >> 21) & 31u;
      const uint32_t bi = (insn >> 16) & 31u;
      const uint32_t target = s.lr & ~3u; // capture before LK updates LR
      const bool taken = BranchCondition(s, bo, bi);
      if (insn & 1u) s.lr = nextPc;
      s.pc = taken ? target : nextPc;
      ++s.instructions;
      return StepStatus::Ok;
    }
    case 31: { // extended opcodes: nop-like OR and basic add
      const uint32_t xo = (insn >> 1) & 0x3ffu;
      auto recordCr0 = [&](uint32_t value) {
        const int32_t signedValue = static_cast<int32_t>(value);
        uint32_t nibble = signedValue < 0 ? 8u : (signedValue > 0 ? 4u : 2u);
        if (s.xer & 0x80000000u) nibble |= 1u; // XER[SO]
        s.cr = (s.cr & 0x0fffffffu) | (nibble << 28);
      };
      uint32_t result = 0;
      bool writesResult = true;
      if (xo == 0u || xo == 32u) { // cmpw / cmplw
        if (insn & (1u << 21)) return StepStatus::InvalidOpcode; // L reserved in PPC32
        const uint32_t bf = (insn >> 23) & 7u;
        const uint32_t lhsU = s.gpr[ra], rhsU = s.gpr[rb];
        const bool less = xo == 0u
            ? static_cast<int32_t>(lhsU) < static_cast<int32_t>(rhsU)
            : lhsU < rhsU;
        const bool greater = xo == 0u
            ? static_cast<int32_t>(lhsU) > static_cast<int32_t>(rhsU)
            : lhsU > rhsU;
        uint32_t nibble = less ? 8u : (greater ? 4u : 2u);
        if (s.xer & 0x80000000u) nibble |= 1u;
        const uint32_t shift = (7u - bf) * 4u;
        s.cr = (s.cr & ~(0xfu << shift)) | (nibble << shift);
        break;
      }
      if (xo == 444) { // or rA,rS,rB (fields differ from D-form)
        const uint32_t rs = rt;
        const uint32_t rA = ra;
        result = s.gpr[rs] | s.gpr[rb];
        s.gpr[rA] = result;
      } else if (xo == 28) { // and rA,rS,rB
        const uint32_t rs = rt, rA = ra;
        result = s.gpr[rs] & s.gpr[rb];
        s.gpr[rA] = result;
      } else if (xo == 60) { // andc rA,rS,rB
        const uint32_t rs = rt, rA = ra;
        result = s.gpr[rs] & ~s.gpr[rb];
        s.gpr[rA] = result;
      } else if (xo == 316) { // xor rA,rS,rB
        const uint32_t rs = rt, rA = ra;
        result = s.gpr[rs] ^ s.gpr[rb];
        s.gpr[rA] = result;
      } else if (xo == 284) { // eqv rA,rS,rB
        const uint32_t rs = rt, rA = ra;
        result = ~(s.gpr[rs] ^ s.gpr[rb]);
        s.gpr[rA] = result;
      } else if (xo == 124) { // nor rA,rS,rB
        const uint32_t rs = rt, rA = ra;
        result = ~(s.gpr[rs] | s.gpr[rb]);
        s.gpr[rA] = result;
      } else if (xo == 476) { // nand rA,rS,rB
        const uint32_t rs = rt, rA = ra;
        result = ~(s.gpr[rs] & s.gpr[rb]);
        s.gpr[rA] = result;
      } else if (xo == 24) { // slw rA,rS,rB
        const uint32_t rs = rt, rA = ra;
        const uint32_t sh = s.gpr[rb] & 63u;
        result = sh >= 32u ? 0u : (s.gpr[rs] << sh);
        s.gpr[rA] = result;
      } else if (xo == 536) { // srw rA,rS,rB
        const uint32_t rs = rt, rA = ra;
        const uint32_t sh = s.gpr[rb] & 63u;
        result = sh >= 32u ? 0u : (s.gpr[rs] >> sh);
        s.gpr[rA] = result;
      } else if (xo == 792) { // sraw rA,rS,rB
        const uint32_t rs = rt, rA = ra;
        const uint32_t sh = s.gpr[rb] & 63u;
        const uint32_t value = s.gpr[rs];
        const bool negative = (value & 0x80000000u) != 0;
        if (sh >= 32u) {
          result = negative ? 0xffffffffu : 0u;
        } else if (sh == 0u) {
          result = value;
        } else {
          result = value >> sh;
          if (negative) result |= (0xffffffffu << (32u - sh));
        }
        const uint32_t discardedMask = sh >= 32u ? 0xffffffffu :
            (sh == 0u ? 0u : ((1u << sh) - 1u));
        const bool shiftedOutOne = (value & discardedMask) != 0;
        s.xer = (s.xer & ~(1u << 29)) |
                ((negative && shiftedOutOne) ? (1u << 29) : 0u);
        s.gpr[rA] = result;
      } else if (xo == 824) { // srawi rA,rS,SH
        const uint32_t rs = rt, rA = ra;
        const uint32_t sh = (insn >> 11) & 31u;
        const uint32_t value = s.gpr[rs];
        const bool negative = (value & 0x80000000u) != 0;
        if (sh == 0u) result = value;
        else {
          result = value >> sh;
          if (negative) result |= (0xffffffffu << (32u - sh));
        }
        const uint32_t discardedMask = sh == 0u ? 0u : ((1u << sh) - 1u);
        const bool shiftedOutOne = (value & discardedMask) != 0;
        s.xer = (s.xer & ~(1u << 29)) |
                ((negative && shiftedOutOne) ? (1u << 29) : 0u);
        s.gpr[rA] = result;
      } else if (xo == 202) { // addze rD,rA: rA + XER[CA]
        const uint64_t sum = uint64_t(s.gpr[ra]) + ((s.xer >> 29) & 1u);
        result = static_cast<uint32_t>(sum);
        s.gpr[rt] = result;
        s.xer = (s.xer & ~(1u << 29)) | ((sum >> 32) ? (1u << 29) : 0u);
      } else if (xo == 234) { // addme rD,rA: rA + CA - 1
        const uint64_t sum = uint64_t(s.gpr[ra]) + 0xffffffffu + ((s.xer >> 29) & 1u);
        result = static_cast<uint32_t>(sum);
        s.gpr[rt] = result;
        s.xer = (s.xer & ~(1u << 29)) | ((sum >> 32) ? (1u << 29) : 0u);
      } else if (xo == 200) { // subfze rD,rA: 0 - rA - (1-CA)
        const uint64_t subtrahend = uint64_t(s.gpr[ra]) + (((s.xer >> 29) & 1u) ? 0u : 1u);
        result = static_cast<uint32_t>(0ull - subtrahend);
        s.gpr[rt] = result;
        s.xer = (s.xer & ~(1u << 29)) | ((subtrahend == 0u) ? (1u << 29) : 0u);
      } else if (xo == 232) { // subfme rD,rA: ~rA + CA
        const uint64_t sum = uint64_t(~s.gpr[ra]) + ((s.xer >> 29) & 1u);
        result = static_cast<uint32_t>(sum);
        s.gpr[rt] = result;
        s.xer = (s.xer & ~(1u << 29)) | ((sum >> 32) ? (1u << 29) : 0u);
      } else if (xo == 235) { // mullw rD,rA,rB: signed product, low word
        const int64_t product = int64_t(static_cast<int32_t>(s.gpr[ra])) *
                               int64_t(static_cast<int32_t>(s.gpr[rb]));
        result = static_cast<uint32_t>(product);
        s.gpr[rt] = result;
      } else if (xo == 459) { // divwu rD,rA,rB
        if (s.gpr[rb] == 0u) return StepStatus::UnsupportedInstruction;
        result = s.gpr[ra] / s.gpr[rb];
        s.gpr[rt] = result;
      } else if (xo == 491) { // divw rD,rA,rB (truncate toward zero)
        const int32_t dividend = static_cast<int32_t>(s.gpr[ra]);
        const int32_t divisor = static_cast<int32_t>(s.gpr[rb]);
        if (divisor == 0 || (dividend == INT32_MIN && divisor == -1))
          return StepStatus::UnsupportedInstruction;
        result = static_cast<uint32_t>(dividend / divisor);
        s.gpr[rt] = result;
      } else if (xo == 266) { // add rD,rA,rB
        result = s.gpr[ra] + s.gpr[rb];
        s.gpr[rt] = result;
      } else if (xo == 10) { // addc: sum and carry-out
        const uint64_t sum = uint64_t(s.gpr[ra]) + s.gpr[rb];
        result = static_cast<uint32_t>(sum);
        s.gpr[rt] = result;
        s.xer = (s.xer & ~(1u << 29)) | ((sum >> 32) ? (1u << 29) : 0u);
      } else if (xo == 8) { // subfc rD,rA,rB: rB-rA, CA=no borrow
        const uint32_t rhs = s.gpr[rb], lhs = s.gpr[ra];
        result = rhs - lhs;
        s.gpr[rt] = result;
        s.xer = (s.xer & ~(1u << 29)) | ((rhs >= lhs) ? (1u << 29) : 0u);
      } else if (xo == 138) { // adde: rA+rB+CA, update carry-out
        const uint64_t carryIn = (s.xer >> 29) & 1u;
        const uint64_t sum = uint64_t(s.gpr[ra]) + s.gpr[rb] + carryIn;
        result = static_cast<uint32_t>(sum);
        s.gpr[rt] = result;
        s.xer = (s.xer & ~(1u << 29)) | ((sum >> 32) ? (1u << 29) : 0u);
      } else if (xo == 136) { // subfe: rB-rA-(1-CA), CA=no borrow
        const uint32_t ca = (s.xer >> 29) & 1u;
        const uint64_t minuend = uint64_t(s.gpr[rb]);
        const uint64_t subtrahend = uint64_t(s.gpr[ra]) + (ca ? 0u : 1u);
        result = static_cast<uint32_t>(minuend - subtrahend);
        s.gpr[rt] = result;
        s.xer = (s.xer & ~(1u << 29)) |
                ((minuend >= subtrahend) ? (1u << 29) : 0u);
      } else if (xo == 40) { // subf rD,rA,rB: rB-rA
        result = s.gpr[rb] - s.gpr[ra];
        s.gpr[rt] = result;
      } else if (xo == 104) { // neg rD,rA
        result = 0u - s.gpr[ra];
        s.gpr[rt] = result;
      } else {
        writesResult = false;
        return StepStatus::UnsupportedInstruction;
      }
      if (writesResult && (insn & 1u)) recordCr0(result);
      break;
    }
    default:
      return StepStatus::UnsupportedInstruction;
  }

  s.pc = nextPc;
  ++s.instructions;
  return StepStatus::Ok;
}

// Maximum instruction count is mandatory: guest loops cannot monopolize host.
inline StepStatus Run(PpcState& state, uint32_t maxInstructions,
                      const ReadWord& read, const WriteWord& write,
                      uint32_t& executed) {
  executed = 0;
  while (executed < maxInstructions) {
    const auto status = Step(state, read, write);
    if (status != StepStatus::Ok) return status;
    ++executed;
  }
  return StepStatus::Ok;
}

} // namespace alliance::cpu
