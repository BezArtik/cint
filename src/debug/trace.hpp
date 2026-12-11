// debug/trace.hpp

#pragma once

#include <array>
#include <cstdint>
#include <string_view>

namespace cint::debug {

enum class trace_level : std::uint8_t {
  none = 0,

  tokens = 1 << 0,
  ast = 1 << 1,
  bytecode = 1 << 2,

  all = tokens | ast | bytecode,
};

constexpr trace_level operator|(trace_level a, trace_level b) noexcept {
  return static_cast<trace_level>(static_cast<std::uint8_t>(a) | static_cast<std::uint8_t>(b));
}

constexpr trace_level operator&(trace_level a, trace_level b) noexcept {
  return static_cast<trace_level>(static_cast<std::uint8_t>(a) & static_cast<std::uint8_t>(b));
}

constexpr bool has_level(trace_level mask, trace_level level) noexcept { return (mask & level) != trace_level::none; }

struct trace_info {
  std::string_view name_;
  trace_level level_;
};

// clang-format off
inline constexpr auto trace_levels = std::array{
    trace_info{"tokens", trace_level::tokens},
    trace_info{"ast", trace_level::ast},
    trace_info{"bytecode", trace_level::bytecode},
    trace_info{"all", trace_level::all},
};
// clang-format on

}  // namespace cint::debug
