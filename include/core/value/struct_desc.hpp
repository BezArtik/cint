// core/value/struct_desc.hpp

#pragma once

#include <cstdint>
#include <string_view>
#include <vector>

namespace cint::core {

struct method_desc {
  std::string_view name_;
  std::uint32_t fn_chunk_idx_{};
  std::uint16_t param_count_{};
};

struct struct_desc {
  std::uint32_t id_{};
  std::string_view name_;
  std::vector<std::string_view> field_names_;
  std::vector<method_desc> methods_;
};

}  // namespace cint::core
