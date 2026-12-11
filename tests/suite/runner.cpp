// tests/suite/runner.cpp

#include "harness/assertions.hpp"
#include "harness/pipeline.hpp"
#include "harness/spec.hpp"

#include <gtest/gtest.h>
#include <string>

namespace cint::tests {

struct cint_suite : ::testing::TestWithParam<test_spec> {};

TEST_P(cint_suite, executes_according_to_spec) {
  auto&& spec = GetParam();
  if (spec.skip_reason_) GTEST_SKIP() << *spec.skip_reason_;

  const auto harness = pipeline_harness{spec.source_};
  const auto result = harness.run_until(spec.target_stage_);
  EXPECT_TRUE(verify_spec(spec, result));
}

INSTANTIATE_TEST_SUITE_P(suite, cint_suite, ::testing::ValuesIn(discover_test_specs(CINT_SUITE_DIR)),
                         [](const ::testing::TestParamInfo<cint_suite::ParamType>& info) { return info.param.name_; });

}  // namespace cint::tests
