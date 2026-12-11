// parser/parser.hpp

#pragma once

#include "ast/nodes.hpp"
#include "core/error/diagnostic.hpp"
#include "core/literals/literal_pool.hpp"
#include "core/memory/arena.hpp"
#include "core/token/token.hpp"

#include <span>

namespace cint::parser {

[[nodiscard]] ast::stmt_list parse(std::span<const core::token> tokens, core::arena& arena,
                                   core::literal_pool& literals, core::diagnostic_sink& sink);

}  // namespace cint::parser
