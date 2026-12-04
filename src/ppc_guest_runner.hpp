#pragma once
#include "ppc_interpreter.hpp"
#include <cstdint>
#include <functional>

namespace alliance::cpu {
// Adapter boundary for the existing runtime AddressSpace: callers provide
// endian-aware word callbacks, keeping this header independent of main.cpp.
struct GuestSliceResult {
  StepStatus status = StepStatus::Ok;
  uint32_t executed = 0;
};

inline GuestSliceResult ExecuteGuestSlice(PpcState& state, uint32_t budget,
                                         const ReadWord& read,
                                         const WriteWord& write) {
  GuestSliceResult result{};
  result.status = Run(state, budget, read, write, result.executed);
  return result;
}

template<class Context, class ReadBytes, class WriteBytes>
GuestSliceResult ExecutePpcContextSlice(Context& context, uint32_t budget,
                                        ReadBytes readBytes, WriteBytes writeBytes) {
  PpcState state{};
  for (size_t i=0;i<state.gpr.size();++i)
    state.gpr[i]=static_cast<uint32_t>(context.gpr[i]);
  state.pc=context.pc; state.lr=context.lr; state.ctr=context.ctr;
  state.xer=context.xer; state.cr=context.cr;
  auto read= [readBytes](uint32_t a,uint32_t& v) mutable {
    uint8_t b[4]{};
    if ((a&3u)||!readBytes(a,b,4)) return false;
    v=(uint32_t(b[0])<<24)|(uint32_t(b[1])<<16)|(uint32_t(b[2])<<8)|b[3];
    return true;
  };
  auto write=[writeBytes](uint32_t a,uint32_t v) mutable {
    const uint8_t b[4]={uint8_t(v>>24),uint8_t(v>>16),uint8_t(v>>8),uint8_t(v)};
    return !(a&3u)&&writeBytes(a,b,4);
  };
  GuestSliceResult result=ExecuteGuestSlice(state,budget,read,write);
  for(size_t i=0;i<state.gpr.size();++i)context.gpr[i]=state.gpr[i];
  context.pc=state.pc;context.lr=state.lr;context.ctr=state.ctr;
  context.xer=state.xer;context.cr=state.cr;
  return result;
}

} // namespace alliance::cpu
