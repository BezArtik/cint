// core/token/token.hpp

#pragma once

#include <array>
#include <cstdint>
#include <format>
#include <string_view>

namespace cint::core {

#define TOKEN_TYPES(X) \
                       \
  X(LEFT_PAREN)        \
  X(RIGHT_PAREN)       \
  X(LEFT_BRACE)        \
  X(RIGHT_BRACE)       \
  X(LEFT_BRACKET)      \
  X(RIGHT_BRACKET)     \
  X(COMMA)             \
  X(DOT)               \
  X(SEMICOLON)         \
                       \
  X(PLUS)              \
  X(MINUS)             \
  X(STAR)              \
  X(SLASH)             \
  X(PERCENT)           \
                       \
  X(BANG)              \
                       \
  X(EQUAL)             \
  X(BANG_EQUAL)        \
  X(EQUAL_EQUAL)       \
                       \
  X(GREATER)           \
  X(GREATER_EQUAL)     \
  X(LESS)              \
  X(LESS_EQUAL)        \
                       \
  X(INCREMENT)         \
  X(DECREMENT)         \
                       \
  X(PLUS_EQUAL)        \
  X(MINUS_EQUAL)       \
  X(STAR_EQUAL)        \
  X(SLASH_EQUAL)       \
  X(PERCENT_EQUAL)     \
                       \
  X(BIT_AND)           \
  X(BIT_OR)            \
  X(XOR)               \
  X(BIT_NOT)           \
  X(SHL)               \
  X(SHR)               \
  X(BIT_AND_EQUAL)     \
  X(BIT_OR_EQUAL)      \
  X(XOR_EQUAL)         \
  X(SHL_EQUAL)         \
  X(SHR_EQUAL)         \
                       \
  X(LOGICAL_AND)       \
  X(LOGICAL_OR)        \
                       \
  X(IDENTIFIER)        \
  X(STRING)            \
  X(NUMBER)            \
                       \
  X(KW_LET)            \
  X(KW_FN)             \
  X(KW_IF)             \
  X(KW_ELSE)           \
  X(KW_WHILE)          \
  X(KW_FOR)            \
  X(KW_RETURN)         \
  X(KW_TRUE)           \
  X(KW_FALSE)          \
  X(KW_STRUCT)         \
                       \
  X(END_OF_FILE)

enum class token_type : std::uint8_t {
#define X(name) name,
  TOKEN_TYPES(X)
#undef X
};

inline constexpr auto token_type_names = std::array{
#define X(name) std::string_view(#name),
    TOKEN_TYPES(X)
#undef X
};

#undef TOKEN_TYPES

struct location {
  std::uint32_t line_;
  std::uint32_t column_;
};

struct token {
  token_type type_;
  std::string_view lexeme_;
  location loc_;
};

}  // namespace cint::core

namespace std {

template <>
struct formatter<cint::core::location> {
  constexpr auto parse(std::format_parse_context& ctx) { return ctx.begin(); }

  auto format(cint::core::location loc, std::format_context& ctx) const {
    return std::format_to(ctx.out(), " [line {}:{}]", loc.line_, loc.column_);
  }
};

}  // namespace std
