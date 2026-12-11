// lexer/lexer.cpp

#include "lexer/lexer.hpp"

#include "core/error/diagnostic.hpp"
#include "core/error/error_codes.hpp"
#include "core/memory/arena.hpp"
#include "core/token/token.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <string_view>

namespace cint::lexer {

using tt = core::token_type;
using err = core::error_code;

namespace {

struct keyword_info {
  std::string_view lexeme_;
  tt type_;
};

// clang-format off
constexpr auto keywords = std::array{
    keyword_info{"if", tt::KW_IF},
    keyword_info{"else", tt::KW_ELSE},
    keyword_info{"while", tt::KW_WHILE},
    keyword_info{"for", tt::KW_FOR},
    keyword_info{"return", tt::KW_RETURN},

    keyword_info{"let", tt::KW_LET},
    keyword_info{"fn", tt::KW_FN},
    keyword_info{"struct", tt::KW_STRUCT},

    keyword_info{"true", tt::KW_TRUE},
    keyword_info{"false", tt::KW_FALSE},
};
// clang-format on

bool is_digit(char c) noexcept { return c >= '0' && c <= '9'; }
bool is_alpha(char c) noexcept { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_'; }
bool is_alnum(char c) noexcept { return is_alpha(c) || is_digit(c); }

class lexer {
 public:
  lexer(std::string_view source, core::arena& arena, core::diagnostic_sink& sink)
      : source_{source}, arena_{arena}, sink_{sink}, tokens_{arena_} {}

  token_list scan_tokens() {
    start_ = 0;
    current_ = 0;
    loc_ = {1, 1};
    tokens_.clear();

    while (!is_at_end()) {
      start_ = current_;
      scan_token();
    }

    tokens_.emplace_back(tt::END_OF_FILE, "EOF", loc_);
    return tokens_;
  }

 private:
  bool is_at_end() const noexcept { return current_ >= source_.length(); }

  char peek() const noexcept { return is_at_end() ? '\0' : source_[current_]; }

  char peek_next() const noexcept { return (current_ + 1 >= source_.length()) ? '\0' : source_[current_ + 1]; }

  char advance() noexcept {
    loc_.column_++;
    return source_[current_++];
  }

  bool match(char expected) noexcept {
    if (is_at_end() || source_[current_] != expected) return false;
    current_++;
    loc_.column_++;
    return true;
  }

  void add_token(tt type) { tokens_.emplace_back(type, source_.substr(start_, current_ - start_), start_loc_); }

  void scan_token() {
    start_loc_ = loc_;
    const auto c = advance();

    switch (c) {
      case '(':
        add_token(tt::LEFT_PAREN);
        break;
      case ')':
        add_token(tt::RIGHT_PAREN);
        break;
      case '{':
        add_token(tt::LEFT_BRACE);
        break;
      case '}':
        add_token(tt::RIGHT_BRACE);
        break;
      case '[':
        add_token(tt::LEFT_BRACKET);
        break;
      case ']':
        add_token(tt::RIGHT_BRACKET);
        break;
      case ',':
        add_token(tt::COMMA);
        break;
      case '.':
        add_token(tt::DOT);
        break;
      case ';':
        add_token(tt::SEMICOLON);
        break;

      case '+':
        add_token(match('=') ? tt::PLUS_EQUAL : match('+') ? tt::INCREMENT : tt::PLUS);
        break;
      case '-':
        add_token(match('=') ? tt::MINUS_EQUAL : match('-') ? tt::DECREMENT : tt::MINUS);
        break;
      case '*':
        add_token(match('=') ? tt::STAR_EQUAL : tt::STAR);
        break;
      case '%':
        add_token(match('=') ? tt::PERCENT_EQUAL : tt::PERCENT);
        break;
      case '^':
        add_token(match('=') ? tt::XOR_EQUAL : tt::XOR);
        break;

      case '!':
        add_token(match('=') ? tt::BANG_EQUAL : tt::BANG);
        break;
      case '=':
        add_token(match('=') ? tt::EQUAL_EQUAL : tt::EQUAL);
        break;

      case '<':
        if (match('='))
          add_token(tt::LESS_EQUAL);
        else if (match('<'))
          add_token(match('=') ? tt::SHL_EQUAL : tt::SHL);
        else
          add_token(tt::LESS);
        break;

      case '>':
        if (match('='))
          add_token(tt::GREATER_EQUAL);
        else if (match('>'))
          add_token(match('=') ? tt::SHR_EQUAL : tt::SHR);
        else
          add_token(tt::GREATER);
        break;

      case '&':
        add_token(match('&') ? tt::LOGICAL_AND : match('=') ? tt::BIT_AND_EQUAL : tt::BIT_AND);
        break;
      case '|':
        add_token(match('|') ? tt::LOGICAL_OR : match('=') ? tt::BIT_OR_EQUAL : tt::BIT_OR);
        break;
      case '~':
        add_token(tt::BIT_NOT);
        break;

      case '/':
        if (match('/')) {
          while (peek() != '\n' && !is_at_end()) advance();
        } else {
          add_token(match('=') ? tt::SLASH_EQUAL : tt::SLASH);
        }
        break;

      case ' ':
      case '\r':
      case '\t':
        break;

      case '\n':
        loc_.line_++;
        loc_.column_ = 1;
        break;

      case '"':
        consume_string();
        break;

      default:
        if (is_digit(c)) {
          consume_number();
        } else if (is_alpha(c)) {
          consume_identifier_or_keyword();
        } else {
          sink_.report(err::unexpected_character, start_loc_, c);
        }
        break;
    }
  }

  void consume_string() {
    while (peek() != '"' && !is_at_end()) {
      if (peek() == '\n') {
        loc_.line_++;
        loc_.column_ = 0;
      }
      if (peek() == '\\' && peek_next() != '\0') advance();
      advance();
    }

    if (is_at_end()) {
      sink_.report(err::unterminated_string, start_loc_);
      return;
    }

    advance();
    add_token(tt::STRING);
  }

  void consume_number() {
    while (is_digit(peek())) advance();

    if (peek() == '.' && is_digit(peek_next())) {
      advance();
      while (is_digit(peek())) advance();
    }

    add_token(tt::NUMBER);
  }

  void consume_identifier_or_keyword() {
    while (is_alnum(peek())) advance();

    const auto it = std::ranges::find(keywords, source_.substr(start_, current_ - start_), &keyword_info::lexeme_);
    add_token(it != keywords.end() ? it->type_ : tt::IDENTIFIER);
  }

  std::string_view source_;
  core::arena& arena_;
  core::diagnostic_sink& sink_;
  token_list tokens_;

  std::uint32_t start_{};
  std::uint32_t current_{};
  core::location loc_{1, 1};
  core::location start_loc_{1, 1};
};

}  // namespace

token_list scan_tokens(std::string_view source, core::arena& arena, core::diagnostic_sink& sink) {
  return lexer{source, arena, sink}.scan_tokens();
}

}  // namespace cint::lexer
