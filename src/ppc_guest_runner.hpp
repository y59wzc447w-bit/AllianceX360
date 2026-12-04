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
} // namespace alliance::cpu
