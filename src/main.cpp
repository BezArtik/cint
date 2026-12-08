// main.cpp

#include "bytecode/compiler.hpp"
#include "core/error/diagnostic.hpp"
#include "core/error/diagnostic_renderer.hpp"
#include "core/literals/literal_pool.hpp"
#include "core/memory/arena.hpp"
#include "debug/dump.hpp"
#include "debug/trace.hpp"
#include "lexer/lexer.hpp"
#include "parser/parser.hpp"
#include "runtime/vm.hpp"

#include <CLI/CLI.hpp>
#include <algorithm>
#include <array>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <iterator>
#include <print>
#include <string>
#include <vector>

int main(int argc, char** argv) {
  auto cli = CLI::App{"Cint — interpreter", "cint"};

  auto trace_values = std::vector<std::string>{};
  auto filename = std::string{};
  auto trace_mask = cint::debug::trace_level::none;

  cli.add_option("--trace", trace_values, "Trace level")->check(CLI::IsMember({"tokens", "ast", "bytecode", "all"}));
  cli.add_option("source_file", filename, "The source file for execution")->required();

  try {
    cli.parse(argc, argv);
  } catch (const CLI::ParseError& e) {
    return cli.exit(e);
  }

  for (auto&& name : trace_values) {
    const auto it = std::ranges::find(cint::debug::trace_levels, name, &cint::debug::trace_info::name_);
    trace_mask = trace_mask | it->level_;
  }

  try {
    auto file = std::ifstream{filename};
    if (!file) {
      std::println(std::cerr, "Error: cannot open file '{}'", filename);
      return EXIT_FAILURE;
    }

    const auto source = std::string{std::istreambuf_iterator{file}, {}};
    auto arena = cint::core::arena{};
    auto sink = cint::core::diagnostic_sink{};
    auto renderer = cint::core::diagnostic_renderer{source};

    const auto tokens = cint::lexer::scan_tokens(source, arena, sink);
    if (cint::debug::has_level(trace_mask, cint::debug::trace_level::tokens)) cint::debug::dump(tokens);
    if (sink.has_error()) {
      renderer.render(sink.begin(), sink.end());
      return EXIT_FAILURE;
    }

    auto literals = cint::core::literal_pool{};
    const auto ast = cint::parser::parse(tokens, arena, literals, sink);
    if (cint::debug::has_level(trace_mask, cint::debug::trace_level::ast)) cint::debug::dump(ast);
    if (sink.has_error()) {
      renderer.render(sink.begin(), sink.end());
      return EXIT_FAILURE;
    }

    const auto mod = cint::bytecode::compiler::compile(ast, literals, sink);
    if (cint::debug::has_level(trace_mask, cint::debug::trace_level::bytecode)) cint::debug::dump(mod);
    if (sink.has_error()) {
      renderer.render(sink.begin(), sink.end());
      return EXIT_FAILURE;
    }

    cint::runtime::vm::run(mod, sink);
    if (sink.has_error()) {
      renderer.render(sink.begin(), sink.end());
      return EXIT_FAILURE;
    }

    return EXIT_SUCCESS;
  } catch (const std::exception& e) {
    std::println(std::cerr, "Fatal error: {}", e.what());
    return EXIT_FAILURE;
  }
}
