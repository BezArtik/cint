// bytecode/compiler.hpp

#pragma once

#include "ast/nodes.hpp"
#include "bytecode/module.hpp"
#include "core/error/diagnostic.hpp"
#include "core/literals/literal_pool.hpp"

#include <span>

namespace cint::bytecode::compiler {

module_entry compile(std::span<const ast::statement> statements, const core::literal_pool& literals,
                     core::diagnostic_sink& sink);

}  // namespace cint::bytecode::compiler
