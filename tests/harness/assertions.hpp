// tests/harness/assertions.hpp

#pragma once

#include "harness/pipeline.hpp"
#include "harness/spec.hpp"

#include <gtest/gtest.h>
#include <string_view>

namespace cint::tests {

[[nodiscard]] ::testing::AssertionResult verify_spec(const test_spec& spec, const run_result& actual);

[[nodiscard]] ::testing::AssertionResult expect_ok(const run_result& actual, std::string_view context = {});

[[nodiscard]] ::testing::AssertionResult expect_error(const run_result& actual, core::error_code expected_code,
                                                      std::string_view context = {});

}  // namespace cint::tests
