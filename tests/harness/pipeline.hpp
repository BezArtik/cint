// tests/harness/pipeline.hpp
#pragma once

#include "core/error/diagnostic.hpp"
#include "core/error/error_codes.hpp"

#include <cstdint>
#include <string>
#include <string_view>

namespace cint::tests {

enum class pipeline_stage : std::uint8_t {
  lex,
  parse,
  compile,
  run,
};

enum class failure_stage : std::uint8_t {
  none,
  lex,
  parse,
  compile,
  runtime,
  fatal_exception,
};

struct pipeline_stage_entry {
  pipeline_stage stage_;
  std::string_view name_;
};

struct failure_stage_entry {
  failure_stage stage_;
  std::string_view name_;
};

// clang-format off
inline constexpr auto pipeline_stages = std::array{
    pipeline_stage_entry{pipeline_stage::lex,     "lex"},
    pipeline_stage_entry{pipeline_stage::parse,   "parse"},
    pipeline_stage_entry{pipeline_stage::compile, "compile"},
    pipeline_stage_entry{pipeline_stage::run,     "run"},
    pipeline_stage_entry{pipeline_stage::run,     "runtime"},
    pipeline_stage_entry{pipeline_stage::run,     "ok"},
};

inline constexpr auto failure_stages = std::array{
    failure_stage_entry{failure_stage::none,            "none"},
    failure_stage_entry{failure_stage::none,            "ok"},
    failure_stage_entry{failure_stage::lex,             "lex"},
    failure_stage_entry{failure_stage::parse,           "parse"},
    failure_stage_entry{failure_stage::compile,         "compile"},
    failure_stage_entry{failure_stage::runtime,         "runtime"},
    failure_stage_entry{failure_stage::fatal_exception, "fatal_exception"},
};
// clang-format on

struct run_result {
  failure_stage failed_at_{failure_stage::none};
  core::diagnostic_sink sink_;
  std::string rendered_diagnostics_;
  std::string fatal_message_{};

  [[nodiscard]] bool ok() const noexcept;
  [[nodiscard]] bool has_error_on_line(core::error_code code, std::uint32_t line) const noexcept;
};

class pipeline_harness {
 public:
  explicit pipeline_harness(std::string_view source) noexcept : source_{source} {}

  [[nodiscard]] run_result run_until(pipeline_stage target) const;

  [[nodiscard]] run_result lex() const { return run_until(pipeline_stage::lex); }
  [[nodiscard]] run_result parse() const { return run_until(pipeline_stage::parse); }
  [[nodiscard]] run_result compile() const { return run_until(pipeline_stage::compile); }
  [[nodiscard]] run_result execute() const { return run_until(pipeline_stage::run); }

 private:
  std::string_view source_;
};

}  // namespace cint::tests
