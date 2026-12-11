// tests/harness/spec.hpp
#pragma once

#include "core/error/error_codes.hpp"
#include "harness/pipeline.hpp"

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace cint::tests {

struct expected_error {
  core::error_code code_;
  std::optional<std::uint32_t> line_;
};

struct test_spec {
  std::string name_;
  std::filesystem::path file_path_;
  std::string source_;

  pipeline_stage target_stage_{pipeline_stage::run};
  std::optional<failure_stage> expected_failure_stage_;
  std::vector<expected_error> expected_errors_;
  std::optional<std::string> skip_reason_;
};

[[nodiscard]] std::vector<test_spec> discover_test_specs(const std::filesystem::path& root_dir);

}  // namespace cint::tests
