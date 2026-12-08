// lexer/lexer.hpp

#pragma once

#include "core/error/diagnostic.hpp"
#include "core/memory/arena.hpp"
#include "core/token/token.hpp"

#include <string_view>

namespace cint::lexer {

using token_list = core::arena_vector<core::token>;

[[nodiscard]] token_list scan_tokens(std::string_view source, core::arena& arena, core::diagnostic_sink& sink);

}  // namespace cint::lexer
