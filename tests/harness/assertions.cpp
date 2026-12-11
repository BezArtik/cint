// tests/harness/assertions.cpp
#include "harness/assertions.hpp"

#include "core/error/error_codes.hpp"
#include "harness/pipeline.hpp"

#include <algorithm>
#include <format>
#include <iterator>
#include <string>
#include <string_view>

namespace cint::tests {

namespace {

std::string_view stage_name(pipeline_stage stage) noexcept {
  const auto it = std::ranges::find(pipeline_stages, stage, &pipeline_stage_entry::stage_);
  return it != pipeline_stages.end() ? it->name_ : "unknown";
}

std::string_view stage_name(failure_stage stage) noexcept {
  const auto it = std::ranges::find(failure_stages, stage, &failure_stage_entry::stage_);
  return it != failure_stages.end() ? it->name_ : "unknown";
}

std::string_view error_name(core::error_code code) noexcept {
  return core::error_names[static_cast<std::size_t>(code)].value_;
}

std::string format_failure_details(const run_result& actual) {
  auto out = std::format("  failed_at: {}\n", stage_name(actual.failed_at_));
  auto it = std::back_inserter(out);

  if (!actual.fatal_message_.empty()) std::format_to(it, "  fatal_message: {}\n", actual.fatal_message_);

  if (actual.sink_.has_error()) {
    std::format_to(it, "  error codes:");
    for (auto&& [code, loc, msg] : actual.sink_)
      std::format_to(it, " [{} ({}) at line {}]", static_cast<std::uint32_t>(code), error_name(code), loc.line_);
    std::format_to(it, "\n");
  }

  if (!actual.rendered_diagnostics_.empty()) std::format_to(it, "  diagnostics:\n{}", actual.rendered_diagnostics_);

  return out;
}

}  // namespace

::testing::AssertionResult expect_ok(const run_result& actual, std::string_view context) {
  if (actual.ok()) return ::testing::AssertionSuccess();

  const auto header = context.empty() ? std::string{"Expected pipeline to succeed, but it failed:\n"}
                                      : std::format("Expected success ({}), but pipeline failed:\n", context);
  return ::testing::AssertionFailure() << std::format("{}{}", header, format_failure_details(actual));
}

::testing::AssertionResult expect_error(const run_result& actual, core::error_code expected_code,
                                        std::string_view context) {
  if (actual.failed_at_ == failure_stage::fatal_exception) {
    return ::testing::AssertionFailure() << std::format(
               "Expected error '{}' ({}), got fatal exception: {}", error_name(expected_code),
               static_cast<std::uint32_t>(expected_code), actual.fatal_message_);
  }

  if (!actual.sink_.has_error(expected_code)) {
    const auto header = context.empty()
                            ? std::format("Missing expected error '{}' ({}):\n", error_name(expected_code),
                                          static_cast<std::uint32_t>(expected_code))
                            : std::format("Missing expected error '{}' ({}) [{}]:\n", error_name(expected_code),
                                          static_cast<std::uint32_t>(expected_code), context);
    return ::testing::AssertionFailure() << std::format("{}{}", header, format_failure_details(actual));
  }

  return ::testing::AssertionSuccess();
}

::testing::AssertionResult verify_spec(const test_spec& spec, const run_result& actual) {
  if (actual.failed_at_ == failure_stage::fatal_exception) {
    return ::testing::AssertionFailure() << std::format("Test '{}' ({}) threw fatal exception:\n{}", spec.name_,
                                                        spec.file_path_.string(), format_failure_details(actual));
  }

  if (spec.expected_errors_.empty() && !spec.expected_failure_stage_) {
    if (!actual.ok()) {
      return ::testing::AssertionFailure()
             << std::format("Test '{}' ({}) expected success up to stage '{}', but failed:\n{}", spec.name_,
                            spec.file_path_.string(), stage_name(spec.target_stage_), format_failure_details(actual));
    }
    return ::testing::AssertionSuccess();
  }

  if (actual.ok()) {
    return ::testing::AssertionFailure() << std::format(
               "Test '{}' ({}) expected failure, but succeeded up to stage '{}'.", spec.name_, spec.file_path_.string(),
               stage_name(spec.target_stage_));
  }

  if (spec.expected_failure_stage_ && actual.failed_at_ != *spec.expected_failure_stage_) {
    return ::testing::AssertionFailure() << std::format("Test '{}' ({}) failed at '{}', expected '{}':\n{}", spec.name_,
                                                        spec.file_path_.string(), stage_name(actual.failed_at_),
                                                        stage_name(*spec.expected_failure_stage_),
                                                        format_failure_details(actual));
  }

  for (auto&& exp_err : spec.expected_errors_) {
    if (!actual.sink_.has_error(exp_err.code_)) {
      return ::testing::AssertionFailure() << std::format(
                 "Test '{}' ({}) missing expected error '{}' ({}):\n{}", spec.name_, spec.file_path_.string(),
                 error_name(exp_err.code_), static_cast<std::uint32_t>(exp_err.code_), format_failure_details(actual));
    }

    if (exp_err.line_ && !actual.has_error_on_line(exp_err.code_, *exp_err.line_)) {
      return ::testing::AssertionFailure()
             << std::format("Test '{}' ({}) error '{}' ({}) did not occur on expected line {}:\n{}", spec.name_,
                            spec.file_path_.string(), error_name(exp_err.code_),
                            static_cast<std::uint32_t>(exp_err.code_), *exp_err.line_, format_failure_details(actual));
    }
  }

  return ::testing::AssertionSuccess();
}

}  // namespace cint::tests
