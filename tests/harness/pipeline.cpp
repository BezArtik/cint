// tests/harness/pipeline.cpp
#include "harness/pipeline.hpp"

#include "bytecode/compiler.hpp"
#include "core/error/diagnostic_renderer.hpp"
#include "core/literals/literal_pool.hpp"
#include "core/memory/arena.hpp"
#include "lexer/lexer.hpp"
#include "parser/parser.hpp"
#include "runtime/vm.hpp"

#include <algorithm>
#include <exception>
#include <sstream>
#include <utility>

namespace cint::tests {

bool run_result::ok() const noexcept {
  return failed_at_ == failure_stage::none && !sink_.has_error() && fatal_message_.empty();
}

bool run_result::has_error_on_line(core::error_code code, std::uint32_t line) const noexcept {
  return std::ranges::any_of(sink_, [&](auto&& d) { return d.code_ == code && d.loc_.line_ == line; });
}

run_result pipeline_harness::run_until(pipeline_stage target) const {
  auto diag_out = std::ostringstream{};
  auto sink = core::diagnostic_sink{};

  try {
    auto arena = core::arena{};
    auto renderer = core::diagnostic_renderer{source_, diag_out};

    const auto flush_if_failed = [&] {
      if (!sink.has_error()) return false;
      renderer.render(sink.begin(), sink.end());
      return true;
    };

    const auto tokens = lexer::scan_tokens(source_, arena, sink);
    if (flush_if_failed()) return {failure_stage::lex, std::move(sink), diag_out.str()};
    if (target == pipeline_stage::lex) return {failure_stage::none, std::move(sink), diag_out.str()};

    auto literals = core::literal_pool{};
    const auto ast = parser::parse(tokens, arena, literals, sink);
    if (flush_if_failed()) return {failure_stage::parse, std::move(sink), diag_out.str()};
    if (target == pipeline_stage::parse) return {failure_stage::none, std::move(sink), diag_out.str()};

    const auto mod = bytecode::compiler::compile(ast, literals, sink);
    if (flush_if_failed()) return {failure_stage::compile, std::move(sink), diag_out.str()};
    if (target == pipeline_stage::compile) return {failure_stage::none, std::move(sink), diag_out.str()};

    runtime::vm::run(mod, sink);
    if (flush_if_failed()) return {failure_stage::runtime, std::move(sink), diag_out.str()};

    return {failure_stage::none, std::move(sink), diag_out.str()};
  } catch (const std::exception& ex) {
    return {failure_stage::fatal_exception, std::move(sink), diag_out.str(), ex.what()};
  }
}

}  // namespace cint::tests
