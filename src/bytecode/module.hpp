// bytecode/module.hpp

#pragma once

#include "bytecode/chunk.hpp"
#include "core/builtins/builtins.hpp"
#include "core/value/struct_desc.hpp"

#include <cstdint>
#include <string_view>
#include <vector>

namespace cint::bytecode {

constexpr auto K_NAME_INDEX_FLAG = std::uint16_t{0x8000U};
constexpr auto K_INDEX_MASK = std::uint16_t{0x7FFFU};

struct compiled_fn {
  std::string_view name_;
  chunk body_;
  std::uint16_t param_count_{};
};

struct module_entry {
  chunk main_;
  std::vector<compiled_fn> fn_chunks_;
  std::vector<core::struct_desc> structs_;
  std::vector<const core::builtin_def*> builtins_;
  std::vector<std::string_view> names_;
};

}  // namespace cint::bytecode
