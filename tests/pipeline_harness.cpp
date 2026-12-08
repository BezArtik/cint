// tests/pipeline_harness.cpp

#include "pipeline_harness.hpp"

#include "bytecode/compiler.hpp"
#include "lexer/lexer.hpp"
#include "parser/parser.hpp"
#include "runtime/vm.hpp"

namespace cint::tests {

void pipeline_harness::lex() { tokens_ = lexer::scan_tokens(source_code_, arena_, sink_); }

void pipeline_harness::parse() {
  tokens_ = lexer::scan_tokens(source_code_, arena_, sink_);

  ast_ = parser::parse(tokens_, arena_, literals_, sink_);
}

void pipeline_harness::execute() {
  tokens_ = lexer::scan_tokens(source_code_, arena_, sink_);

  ast_ = parser::parse(tokens_, arena_, literals_, sink_);

  const auto mod = bytecode::compiler::compile(ast_, literals_, sink_);

  runtime::vm::run(mod, sink_);
}

}  // namespace cint::tests
