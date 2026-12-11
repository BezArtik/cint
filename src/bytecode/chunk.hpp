// bytecode/chunk.hpp

#pragma once

#include "bytecode/opcode.hpp"
#include "core/token/token.hpp"
#include "core/value/value.hpp"

#include <cstdint>
#include <vector>

namespace cint::bytecode {

struct chunk {
  std::vector<instruction> code_;
  std::vector<core::value> constants_;
  std::vector<core::location> locations_;
  std::uint16_t slot_count_{};
};

}  // namespace cint::bytecode
