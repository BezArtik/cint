// tests/harness/spec.cpp
#include "harness/spec.hpp"

#include "core/error/error_codes.hpp"
#include "core/value/conversions.hpp"
#include "harness/pipeline.hpp"

#include <algorithm>
#include <array>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <optional>
#include <ranges>
#include <stdexcept>
#include <string_view>
#include <utility>

namespace cint::tests {

namespace {

std::string_view trim_ws(std::string_view sv) noexcept {
  constexpr std::string_view ws = " \t\r\n\v\f";
  const auto first = sv.find_first_not_of(ws);
  if (first == std::string_view::npos) return {};
  const auto last = sv.find_last_not_of(ws);
  return sv.substr(first, last - first + 1);
}

void handle_stage(test_spec& spec, std::string_view val) {
  const auto it = std::ranges::find(pipeline_stages, trim_ws(val), &pipeline_stage_entry::name_);
  if (it == pipeline_stages.end())
    throw std::runtime_error{std::format("Unknown @stage value in test '{}': {}", spec.name_, val)};
  spec.target_stage_ = it->stage_;
}

void handle_fail_stage(test_spec& spec, std::string_view val) {
  const auto it = std::ranges::find(failure_stages, trim_ws(val), &failure_stage_entry::name_);
  if (it == failure_stages.end())
    throw std::runtime_error{std::format("Unknown @fail-stage value in test '{}': {}", spec.name_, val)};
  spec.expected_failure_stage_ = it->stage_;
}

void handle_expect_error(test_spec& spec, std::string_view val) {
  auto name = trim_ws(val);
  constexpr std::string_view prefix = "error_code::";
  if (name.starts_with(prefix)) name.remove_prefix(prefix.size());
  const auto it = std::ranges::find(core::error_names, name, &core::error_entry::value_);
  if (it == core::error_names.end())
    throw std::runtime_error{std::format("Unknown @expect-error code in test '{}': {}", spec.name_, val)};
  spec.expected_errors_.emplace_back(it->code_);
}

void handle_expect_line(test_spec& spec, std::string_view val) {
  const auto line_no = core::to_numbers<std::uint32_t>(trim_ws(val));
  if (!line_no) throw std::runtime_error{std::format("Invalid @expect-line number in test '{}': {}", spec.name_, val)};

  if (!spec.expected_errors_.empty()) {
    spec.expected_errors_.back().line_ = *line_no;
  } else {
    spec.expected_errors_.emplace_back(core::error_code::unexpected_token, *line_no);
  }
}

void handle_skip(test_spec& spec, std::string_view val) {
  const auto trimmed = trim_ws(val);
  spec.skip_reason_ = trimmed.empty() ? "skipped via @skip" : trimmed;
}

using directive_handler = void (*)(test_spec&, std::string_view);

struct directive_entry {
  std::string_view name_;
  directive_handler handler_;
};

// clang-format off
constexpr auto directives = std::array{
    directive_entry{"stage",          &handle_stage},
    directive_entry{"fail-stage",     &handle_fail_stage},
    directive_entry{"expected-stage", &handle_fail_stage},
    directive_entry{"expect-error",   &handle_expect_error},
    directive_entry{"expect-line",    &handle_expect_line},
    directive_entry{"skip",           &handle_skip},
};
// clang-format on

test_spec parse_test_spec(std::string name, std::filesystem::path path, std::string source) {
  auto spec = test_spec{};
  spec.name_ = std::move(name);
  spec.file_path_ = std::move(path);
  spec.source_ = std::move(source);

  auto rest = std::string_view{spec.source_};
  while (!rest.empty()) {
    const auto newline_pos = rest.find('\n');
    const auto line = newline_pos == std::string_view::npos ? rest : rest.substr(0, newline_pos);
    const auto trimmed = trim_ws(line);

    if (trimmed.empty()) {
      if (newline_pos == std::string_view::npos) break;
      rest.remove_prefix(newline_pos + 1);
      continue;
    }

    if (!trimmed.starts_with("//")) break;

    auto comment_body = trim_ws(trimmed.substr(2));
    if (comment_body.starts_with('@')) {
      comment_body.remove_prefix(1);
      if (const auto colon_pos = comment_body.find(':'); colon_pos != std::string_view::npos) {
        const auto key = trim_ws(comment_body.substr(0, colon_pos));
        const auto val = trim_ws(comment_body.substr(colon_pos + 1));
        if (const auto it = std::ranges::find(directives, key, &directive_entry::name_); it != directives.end())
          (*it->handler_)(spec, val);
      }
    }

    if (newline_pos == std::string_view::npos) break;
    rest.remove_prefix(newline_pos + 1);
  }

  return spec;
}

}  // namespace

std::vector<test_spec> discover_test_specs(const std::filesystem::path& root_dir) {
  if (!std::filesystem::exists(root_dir)) return {};

  auto files =
      std::filesystem::recursive_directory_iterator{root_dir} |
      std::views::filter([](auto&& entry) { return entry.is_regular_file() && entry.path().extension() == ".cint"; }) |
      std::ranges::to<std::vector<std::filesystem::path>>();
  std::ranges::sort(files);

  auto specs = std::vector<test_spec>{};
  specs.reserve(files.size());

  for (auto&& file_path : files) {
    auto in = std::ifstream{file_path, std::ios::binary};
    if (!in) throw std::runtime_error{std::format("Failed to open test file: {}", file_path.string())};

    auto content = std::string{std::istreambuf_iterator{in}, {}};
    auto rel = std::filesystem::relative(file_path, root_dir);
    rel.replace_extension();
    auto raw_name = rel.generic_string();
    std::ranges::replace_if(
        raw_name,
        [](auto ch) noexcept {
          return !((ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') || (ch >= '0' && ch <= '9') || ch == '_');
        },
        '_');
    specs.push_back(parse_test_spec(std::move(raw_name), std::move(file_path), std::move(content)));
  }

  return specs;
}

}  // namespace cint::tests
