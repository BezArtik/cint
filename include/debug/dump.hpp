#pragma once

#include "ast/nodes.hpp"
#include "bytecode/module.hpp"
#include "core/token/token.hpp"

#include <iostream>
#include <ostream>
#include <span>

namespace cint::debug {

void dump(std::span<const ast::statement> statements, std::ostream& os = std::cerr);

void dump(std::span<const core::token> tokens, std::ostream& os = std::cerr);

void dump(const bytecode::module_entry& mod, std::ostream& os = std::cerr);

}  // namespace cint::debug
