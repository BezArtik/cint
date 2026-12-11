// parser/parser.cpp

#include "parser/parser.hpp"

#include "ast/expression.hpp"
#include "ast/nodes.hpp"
#include "ast/statement.hpp"
#include "core/error/diagnostic.hpp"
#include "core/error/error_codes.hpp"
#include "core/token/token.hpp"
#include "core/value/conversions.hpp"
#include "core/value/value.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <initializer_list>
#include <memory_resource>
#include <optional>
#include <span>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace cint::parser {

using tt = core::token_type;
using err = core::error_code;

namespace {

struct infix_rule {
  tt type_;
  std::int8_t precedence_;
};

// clang-format off
constexpr auto infix_table = std::array{
    infix_rule{tt::LOGICAL_OR, 2},
    infix_rule{tt::LOGICAL_AND, 3},

    infix_rule{tt::BIT_OR, 4},
    infix_rule{tt::XOR, 5},
    infix_rule{tt::BIT_AND, 6},

    infix_rule{tt::EQUAL_EQUAL, 7},
    infix_rule{tt::BANG_EQUAL, 7},
    infix_rule{tt::LESS, 8},
    infix_rule{tt::LESS_EQUAL, 8},
    infix_rule{tt::GREATER, 8},
    infix_rule{tt::GREATER_EQUAL, 8},

    infix_rule{tt::SHL, 9},
    infix_rule{tt::SHR, 9},

    infix_rule{tt::PLUS, 10},
    infix_rule{tt::MINUS, 10},

    infix_rule{tt::STAR, 11},
    infix_rule{tt::SLASH, 11},
    infix_rule{tt::PERCENT, 11},
};
// clang-format on

bool is_statement_start(tt type) noexcept {
  return type == tt::KW_LET || type == tt::KW_FN || type == tt::KW_IF || type == tt::KW_WHILE || type == tt::KW_FOR ||
         type == tt::KW_RETURN || type == tt::IDENTIFIER;
}

struct parse_error : std::exception {};

template <typename... Args>
[[noreturn]] void raise_error(core::diagnostic_sink& sink, core::error_code code, core::location loc, Args&&... args) {
  sink.report(code, loc, std::forward<Args>(args)...);
  throw parse_error{};
}

class parser {
 public:
  parser(std::span<const core::token> tokens, core::arena& arena, core::literal_pool& literals,
         core::diagnostic_sink& sink)
      : tokens_{tokens}, arena_{arena}, literals_{literals}, sink_{sink} {}

  ast::stmt_list parse() {
    auto frame = frame_guard{*this};
    auto statements = ast::stmt_list{arena_};
    while (!is_at_end()) {
      auto&& stmt = declaration();
      if (stmt) statements.push_back(std::move(*stmt));
    }
    return statements;
  }

 private:
  struct slot_entry {
    std::string_view name_;
    std::uint32_t slot_;
  };

  struct scope_guard {
    explicit scope_guard(parser& p)
        : p_{p}, prev_entries_size_{p.slot_entries_.size()}, prev_counter_{p.slot_counter_} {}

    ~scope_guard() {
      p_.slot_entries_.resize(prev_entries_size_);
      p_.slot_counter_ = prev_counter_;
    }

    scope_guard(const scope_guard&) = delete;
    scope_guard& operator=(const scope_guard&) = delete;

   private:
    parser& p_;
    std::size_t prev_entries_size_{};
    std::uint32_t prev_counter_{};
  };

  struct frame_guard {
    explicit frame_guard(parser& p)
        : p_{p},
          prev_entries_size_{p.slot_entries_.size()},
          prev_counter_{p.slot_counter_},
          prev_max_slots_{p.slot_max_} {
      p_.slot_counter_ = 0;
      p_.slot_max_ = 0;
    }

    auto end() {
      const auto frame_max = p_.slot_max_;
      restore();
      return frame_max;
    }

    ~frame_guard() {
      if (!restored_) restore();
    }

    frame_guard(const frame_guard&) = delete;
    frame_guard& operator=(const frame_guard&) = delete;

   private:
    void restore() noexcept {
      restored_ = true;
      p_.slot_entries_.resize(prev_entries_size_);
      p_.slot_counter_ = prev_counter_;
      p_.slot_max_ = prev_max_slots_;
    }

    parser& p_;
    std::size_t prev_entries_size_{};
    std::uint32_t prev_counter_{};
    std::uint32_t prev_max_slots_{};
    bool restored_{};
  };

  struct callable_parts {
    core::arena_vector<core::token> params_;
    ast::stmt_list body_;
    std::uint32_t max_slots_{};
  };

  bool is_at_end() const noexcept { return peek().type_ == tt::END_OF_FILE; }
  const core::token& peek() const noexcept { return tokens_[current_]; }
  const core::token& prev() const noexcept { return tokens_[current_ - 1]; }

  bool check(tt type) const noexcept {
    if (is_at_end()) return false;
    return peek().type_ == type;
  }

  const core::token& advance() noexcept {
    if (!is_at_end()) current_++;
    return prev();
  }

  bool match(std::initializer_list<tt> types) noexcept {
    const auto matched = std::ranges::any_of(types, [&](auto&& type) { return check(type); });
    if (matched) advance();
    return matched;
  }

  const core::token& consume(tt type, err code) {
    if (check(type)) return advance();
    if (type == tt::SEMICOLON && (is_statement_start(peek().type_) || check(tt::RIGHT_BRACE))) {
      sink_.report(code, peek().loc_);
      return prev();
    }
    raise_error(sink_, code, peek().loc_);
  }

  std::uint32_t declare_slot(std::string_view name) {
    const auto slot = slot_counter_++;
    if (slot_counter_ > slot_max_) slot_max_ = slot_counter_;
    slot_entries_.emplace_back(name, slot);
    return slot;
  }

  std::optional<std::uint32_t> resolve_slot(std::string_view name) const noexcept {
    const auto it = std::ranges::find(slot_entries_.rbegin(), slot_entries_.rend(), name, &slot_entry::name_);
    if (it == slot_entries_.rend()) return std::nullopt;
    return it->slot_;
  }

  callable_parts parse_callable() {
    consume(tt::LEFT_PAREN, err::expected_left_paren);

    auto frame = frame_guard{*this};
    auto params = core::arena_vector<core::token>{arena_};
    params.reserve(4);
    if (!check(tt::RIGHT_PAREN)) {
      do {
        const auto p = consume(tt::IDENTIFIER, err::expected_identifier);
        declare_slot(p.lexeme_);
        params.push_back(p);
      } while (match({tt::COMMA}) && !check(tt::RIGHT_PAREN));
    }
    consume(tt::RIGHT_PAREN, err::expected_right_paren);
    consume(tt::LEFT_BRACE, err::expected_left_brace);

    auto&& block_stmt = block_statement();
    auto&& body = std::get<core::arena_ptr<ast::block_stmt>>(block_stmt)->statements_;

    return callable_parts{std::move(params), std::move(body), frame.end()};
  }

  std::optional<ast::statement> declaration() {
    try {
      if (match({tt::KW_FN})) return fn_declaration();
      if (match({tt::KW_STRUCT})) return struct_declaration();
      if (match({tt::KW_LET})) return let_declaration();
      return statement();
    } catch (const parse_error&) {
      synchronize();
      return std::nullopt;
    }
  }

  ast::statement let_declaration() {
    const auto name = consume(tt::IDENTIFIER, err::expected_identifier);
    consume(tt::EQUAL, err::expected_equal);
    auto&& init = assignment();
    consume(tt::SEMICOLON, err::expected_semicolon);
    const auto slot = declare_slot(name.lexeme_);
    return ast::make_stmt<ast::var_declaration_stmt>(arena_, name, slot, std::move(init));
  }

  ast::statement fn_declaration() {
    const auto name = consume(tt::IDENTIFIER, err::expected_identifier);
    auto [params, body, max_slots] = parse_callable();
    return ast::make_stmt<ast::func_declaration_stmt>(arena_, name, std::move(params), std::move(body), max_slots);
  }

  ast::method_declaration_stmt method_declaration() {
    const auto name = consume(tt::IDENTIFIER, err::expected_identifier);
    auto [params, body, max_slots] = parse_callable();
    return ast::method_declaration_stmt{name, std::move(params), std::move(body), max_slots};
  }

  ast::statement struct_declaration() {
    const auto name = consume(tt::IDENTIFIER, err::expected_identifier);
    consume(tt::LEFT_BRACE, err::expected_left_brace);

    auto field_names = core::arena_vector<std::string_view>{arena_};
    auto methods = core::arena_vector<ast::method_declaration_stmt>{arena_};

    while (!check(tt::RIGHT_BRACE) && !is_at_end()) {
      if (match({tt::KW_FN})) {
        methods.push_back(method_declaration());
      } else {
        auto&& fname = consume(tt::IDENTIFIER, err::expected_identifier);
        field_names.push_back(fname.lexeme_);
        match({tt::COMMA, tt::SEMICOLON});
      }
    }
    consume(tt::RIGHT_BRACE, err::expected_right_brace);

    return ast::make_stmt<ast::struct_declaration_stmt>(arena_, name, std::move(field_names), std::move(methods));
  }

  ast::statement statement() {
    if (match({tt::KW_WHILE})) return while_statement();
    if (match({tt::KW_FOR})) return for_statement();
    if (match({tt::KW_IF})) return if_statement();
    if (match({tt::KW_RETURN})) return return_statement();
    if (match({tt::LEFT_BRACE})) return block_statement();

    auto&& expr = assignment();
    consume(tt::SEMICOLON, err::expected_semicolon);
    return ast::make_stmt<ast::expression_stmt>(arena_, std::move(expr));
  }

  ast::statement while_statement() {
    const auto start_loc = prev().loc_;
    auto&& condition = assignment();
    auto&& body = statement();
    return ast::make_stmt<ast::while_stmt>(arena_, std::move(condition), std::move(body), start_loc);
  }

  ast::statement for_statement() {
    const auto start_loc = prev().loc_;
    consume(tt::LEFT_PAREN, err::expected_left_paren_for);

    auto guard = scope_guard{*this};
    auto initializer = std::optional<ast::statement>{};
    if (match({tt::SEMICOLON})) {
    } else if (match({tt::KW_LET})) {
      initializer = let_declaration();
    } else {
      initializer = statement();
    }

    auto condition = std::optional<ast::expression>{};
    if (!check(tt::SEMICOLON)) condition = assignment();
    consume(tt::SEMICOLON, err::expected_semicolon);

    auto increment = std::optional<ast::expression>{};
    if (!check(tt::RIGHT_PAREN)) increment = assignment();
    consume(tt::RIGHT_PAREN, err::expected_right_paren);

    auto&& body = statement();
    return ast::make_stmt<ast::for_stmt>(arena_, std::move(initializer), std::move(condition), std::move(increment),
                                         std::move(body), start_loc);
  }

  ast::statement if_statement() {
    const auto start_loc = prev().loc_;
    auto&& condition = assignment();
    auto&& then_branch = statement();
    auto else_branch = std::optional<ast::statement>{};

    if (match({tt::KW_ELSE})) else_branch = statement();

    return ast::make_stmt<ast::if_stmt>(arena_, std::move(condition), std::move(then_branch), std::move(else_branch),
                                        start_loc);
  }

  ast::statement return_statement() {
    const auto start_loc = prev().loc_;
    auto value = std::optional<ast::expression>{};
    if (!check(tt::SEMICOLON)) value = assignment();
    consume(tt::SEMICOLON, err::expected_semicolon);
    return ast::make_stmt<ast::return_stmt>(arena_, std::move(value), start_loc);
  }

  ast::statement block_statement() {
    const auto start_loc = prev().loc_;
    auto guard = scope_guard{*this};

    auto statements = ast::stmt_list{arena_};
    while (!check(tt::RIGHT_BRACE) && !is_at_end()) {
      auto&& stmt = [&] {
        if (match({tt::KW_LET})) return let_declaration();
        if (check(tt::KW_FN) || check(tt::KW_STRUCT)) raise_error(sink_, err::nested_declaration, peek().loc_);
        return statement();
      }();
      statements.push_back(std::move(stmt));
    }
    consume(tt::RIGHT_BRACE, err::expected_right_brace);
    return ast::make_stmt<ast::block_stmt>(arena_, std::move(statements), start_loc);
  }

  ast::expression assignment() {
    auto&& left = parse_expression(0);

    if (match({tt::EQUAL})) {
      const auto loc = prev().loc_;
      auto&& right = assignment();
      return ast::make_expr<ast::assign_expr>(arena_, std::move(left), std::move(right), loc);
    }

    if (match({tt::PLUS_EQUAL, tt::MINUS_EQUAL, tt::STAR_EQUAL, tt::SLASH_EQUAL, tt::PERCENT_EQUAL, tt::BIT_AND_EQUAL,
               tt::BIT_OR_EQUAL, tt::XOR_EQUAL, tt::SHL_EQUAL, tt::SHR_EQUAL})) {
      const auto op = prev();
      auto&& right = assignment();
      return ast::make_expr<ast::compound_assign_expr>(arena_, std::move(left), op, std::move(right));
    }

    return left;
  }

  ast::expression parse_expression(std::int8_t precedence) {
    auto&& left = unary();

    while (true) {
      const auto op_type = peek().type_;
      const auto it = std::ranges::find(infix_table, op_type, &infix_rule::type_);
      if (it == infix_table.end() || it->precedence_ < precedence) break;

      const auto op = advance();
      auto&& right = parse_expression(it->precedence_ + 1);
      left = ast::make_expr<ast::binary_expr>(arena_, std::move(left), op, std::move(right));
    }

    return left;
  }

  ast::expression unary() {
    if (match({tt::INCREMENT, tt::DECREMENT})) {
      const auto op = prev();
      auto&& operand = unary();
      return ast::make_expr<ast::pre_update_expr>(arena_, op, std::move(operand));
    }
    if (match({tt::BANG, tt::MINUS, tt::BIT_NOT})) {
      const auto op = prev();
      auto&& operand = unary();
      return ast::make_expr<ast::unary_expr>(arena_, op, std::move(operand));
    }
    return postfix();
  }

  ast::expr_list parse_call_args() {
    auto args = ast::expr_list{arena_};
    if (!check(tt::RIGHT_PAREN)) {
      do {
        args.push_back(assignment());
      } while (match({tt::COMMA}));
    }
    consume(tt::RIGHT_PAREN, err::expected_right_paren);
    return args;
  }

  ast::expression postfix() {
    auto&& expr = primary();

    while (true) {
      if (match({tt::DOT})) {
        auto&& member = consume(tt::IDENTIFIER, err::expected_identifier);
        expr = match({tt::LEFT_PAREN})
                   ? ast::make_expr<ast::method_call_expr>(arena_, std::move(expr), member, parse_call_args())
                   : ast::make_expr<ast::member_access_expr>(arena_, std::move(expr), member);
      } else if (match({tt::INCREMENT, tt::DECREMENT})) {
        expr = ast::make_expr<ast::postfix_expr>(arena_, std::move(expr), prev());
      } else {
        break;
      }
    }
    return expr;
  }

  ast::expression primary() {
    if (match({tt::NUMBER})) {
      const auto token = prev();
      const auto is_double = token.lexeme_.find('.') != std::string_view::npos;
      auto from_string = [&]<core::numerical T> {
        const auto num = core::to_numbers<T>(token.lexeme_);
        if (!num) raise_error(sink_, err::invalid_number, token.loc_);
        return ast::make_expr<ast::literal_expr>(arena_, token, literals_.intern(*num));
      };
      return is_double ? from_string.operator()<core::value::double_t>() : from_string.operator()<core::value::int_t>();
    }

    if (match({tt::STRING})) {
      const auto token = prev();
      const auto raw = token.lexeme_.substr(1, token.lexeme_.size() - 2);
      return ast::make_expr<ast::literal_expr>(arena_, token, literals_.intern(core::value::string_t{raw}));
    }

    if (match({tt::KW_TRUE})) return ast::make_expr<ast::literal_expr>(arena_, prev(), literals_.intern(true));
    if (match({tt::KW_FALSE})) return ast::make_expr<ast::literal_expr>(arena_, prev(), literals_.intern(false));

    if (match({tt::IDENTIFIER})) {
      const auto name = prev();
      if (match({tt::LEFT_PAREN})) return ast::make_expr<ast::call_expr>(arena_, name, parse_call_args());
      if (name.lexeme_ == "this") return ast::make_expr<ast::variable_expr>(arena_, name, std::uint32_t{});

      const auto slot = resolve_slot(name.lexeme_);
      if (!slot) raise_error(sink_, err::undefined_variable, name.loc_, name.lexeme_);
      return ast::make_expr<ast::variable_expr>(arena_, name, *slot);
    }

    if (match({tt::LEFT_PAREN})) {
      auto&& expr = assignment();
      consume(tt::RIGHT_PAREN, err::expected_right_paren);
      return expr;
    }

    raise_error(sink_, err::expected_expression, peek().loc_);
  }

  void synchronize() {
    if (is_statement_start(peek().type_) && (prev().type_ == tt::SEMICOLON || prev().type_ == tt::RIGHT_BRACE)) return;

    advance();

    auto brace_depth = std::uint32_t{};
    while (!is_at_end()) {
      const auto type = peek().type_;

      if (type == tt::LEFT_BRACE) {
        ++brace_depth;
        advance();
        continue;
      }
      if (type == tt::RIGHT_BRACE) {
        if (brace_depth > 0) {
          --brace_depth;
          advance();
          continue;
        }
        return;
      }
      if (brace_depth == 0) {
        if (type == tt::SEMICOLON) {
          advance();
          return;
        }
        if (is_statement_start(type) && (prev().type_ == tt::SEMICOLON || prev().type_ == tt::RIGHT_BRACE)) return;
      }
      advance();
    }
  }

  std::span<const core::token> tokens_;
  core::arena& arena_;
  core::literal_pool& literals_;
  core::diagnostic_sink& sink_;
  std::size_t current_{};

  std::array<std::byte, 2048> slot_buffer_{};
  std::pmr::monotonic_buffer_resource slot_mr_{slot_buffer_.data(), slot_buffer_.size()};
  std::pmr::vector<slot_entry> slot_entries_{&slot_mr_};
  std::uint32_t slot_counter_{};
  std::uint32_t slot_max_{};
};

}  // namespace

ast::stmt_list parse(std::span<const core::token> tokens, core::arena& arena, core::literal_pool& literals,
                     core::diagnostic_sink& sink) {
  return parser{tokens, arena, literals, sink}.parse();
}

}  // namespace cint::parser
