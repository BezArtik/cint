// ast/ast_dump.cpp

#include "ast/expression.hpp"
#include "ast/statement.hpp"
#include "core/token/token.hpp"
#include "debug/dump.hpp"

#include <cstddef>
#include <ostream>
#include <print>
#include <span>
#include <string_view>
#include <variant>

namespace cint::debug {

namespace {

class ast_dumper {
 public:
  explicit ast_dumper(std::ostream& os) : os_{os} {}

  void dump(std::span<const ast::statement> statements) {
    std::print(os_,
               "\n═══════════════════════════════════════════════════════\n"
               "  AST \n"
               "═══════════════════════════════════════════════════════\n");
    for (auto&& s : statements) dump(s);
  }

 private:
  struct level_guard {
    explicit level_guard(std::size_t& level) noexcept : level_{level} { ++level_; }
    ~level_guard() noexcept { --level_; }

    level_guard(const level_guard&) = delete;
    level_guard& operator=(const level_guard&) = delete;

   private:
    std::size_t& level_;
  };

  std::size_t indent() const noexcept { return curr_level_ * 2; }

  void dump_callable(std::string_view kind, const core::token& name, std::span<const core::token> params,
                     std::span<const ast::statement> body, std::uint32_t max_slots) {
    const auto pad = indent();
    std::println(os_, "{:{}}{}: {} (slots={}) {}", "", pad, kind, name.lexeme_, max_slots, name.loc_);

    const auto guard = level_guard{curr_level_};
    const auto inner_pad = indent();

    std::println(os_, "{:{}}Params:", "", inner_pad);
    {
      const auto p_guard = level_guard{curr_level_};
      for (auto&& p : params) std::println(os_, "{:{}}Param: {}{}", "", indent(), p.lexeme_, p.loc_);
    }

    std::println(os_, "{:{}}Body:", "", inner_pad);
    {
      const auto b_guard = level_guard{curr_level_};
      for (auto&& s : body) dump(s);
    }
  }

  void dump(const ast::statement& stmt) {
    std::visit([&](const auto& s) { dump(*s); }, stmt);
  }

  void dump(const ast::expression_stmt& stmt) {
    const auto pad = indent();
    std::println(os_, "{:{}}ExprStmt:", "", pad);
    const auto guard = level_guard{curr_level_};
    dump(stmt.expr_);
  }

  void dump(const ast::var_declaration_stmt& stmt) {
    const auto pad = indent();
    std::println(os_, "{:{}}VarDecl: {} (slot={}) {}", "", pad, stmt.name_.lexeme_, stmt.slot_, stmt.name_.loc_);
    const auto guard = level_guard{curr_level_};
    dump(stmt.initializer_);
  }

  void dump(const ast::block_stmt& stmt) {
    const auto pad = indent();
    std::println(os_, "{:{}}Block: {}", "", pad, stmt.loc_);
    const auto guard = level_guard{curr_level_};
    for (auto&& s : stmt.statements_) dump(s);
  }

  void dump(const ast::while_stmt& stmt) {
    const auto pad = indent();
    std::println(os_, "{:{}}While: {}", "", pad, stmt.loc_);

    const auto guard = level_guard{curr_level_};
    const auto inner_pad = indent();

    std::println(os_, "{:{}}Condition:", "", inner_pad);
    {
      const auto c_guard = level_guard{curr_level_};
      dump(stmt.condition_);
    }

    std::println(os_, "{:{}}Body:", "", inner_pad);
    {
      const auto b_guard = level_guard{curr_level_};
      dump(stmt.block_);
    }
  }

  void dump(const ast::for_stmt& stmt) {
    const auto pad = indent();
    std::println(os_, "{:{}}For: {}", "", pad, stmt.loc_);

    const auto guard = level_guard{curr_level_};
    const auto inner_pad = indent();

    if (stmt.initializer_) {
      std::println(os_, "{:{}}Init:", "", inner_pad);
      const auto i_guard = level_guard{curr_level_};
      dump(*stmt.initializer_);
    }

    if (stmt.condition_) {
      std::println(os_, "{:{}}Condition:", "", inner_pad);
      const auto c_guard = level_guard{curr_level_};
      dump(*stmt.condition_);
    }

    if (stmt.increment_) {
      std::println(os_, "{:{}}Increment:", "", inner_pad);
      const auto inc_guard = level_guard{curr_level_};
      dump(*stmt.increment_);
    }

    std::println(os_, "{:{}}Body:", "", inner_pad);
    {
      const auto b_guard = level_guard{curr_level_};
      dump(stmt.block_);
    }
  }

  void dump(const ast::if_stmt& stmt) {
    const auto pad = indent();
    std::println(os_, "{:{}}If: {}", "", pad, stmt.loc_);

    const auto guard = level_guard{curr_level_};
    const auto inner_pad = indent();

    std::println(os_, "{:{}}Condition:", "", inner_pad);
    {
      const auto c_guard = level_guard{curr_level_};
      dump(stmt.condition_);
    }

    std::println(os_, "{:{}}Then:", "", inner_pad);
    {
      const auto t_guard = level_guard{curr_level_};
      dump(stmt.then_block_);
    }

    if (stmt.else_block_) {
      std::println(os_, "{:{}}Else:", "", inner_pad);
      const auto e_guard = level_guard{curr_level_};
      dump(*stmt.else_block_);
    }
  }

  void dump(const ast::return_stmt& stmt) {
    const auto pad = indent();
    std::println(os_, "{:{}}Return: {}", "", pad, stmt.loc_);
    if (stmt.value_) {
      const auto guard = level_guard{curr_level_};
      dump(*stmt.value_);
    }
  }

  void dump(const ast::func_declaration_stmt& stmt) {
    dump_callable("FnDecl", stmt.name_, stmt.params_, stmt.body_, stmt.max_slots_);
  }

  void dump(const ast::method_declaration_stmt& stmt) {
    dump_callable("MethodDecl", stmt.name_, stmt.params_, stmt.body_, stmt.max_slots_);
  }

  void dump(const ast::struct_declaration_stmt& stmt) {
    const auto pad = indent();
    std::println(os_, "{:{}}StructDecl: {} {}", "", pad, stmt.name_.lexeme_, stmt.name_.loc_);

    const auto guard = level_guard{curr_level_};
    const auto inner_pad = indent();

    std::println(os_, "{:{}}Fields:", "", inner_pad);
    {
      const auto f_guard = level_guard{curr_level_};
      for (auto&& f : stmt.field_names_) std::println(os_, "{:{}}Field: {}", "", indent(), f);
    }

    std::println(os_, "{:{}}Methods:", "", inner_pad);
    {
      const auto m_guard = level_guard{curr_level_};
      for (auto&& m : stmt.methods_) dump(m);
    }
  }

  void dump(const ast::expression& expr) {
    std::visit([&](const auto& e) { dump(*e); }, expr);
  }

  void dump(const ast::literal_expr& expr) {
    const auto pad = indent();
    std::println(os_, "{:{}}Literal: {} (pool_idx={}) {}", "", pad, expr.literal_.lexeme_, expr.pool_idx_,
                 expr.literal_.loc_);
  }

  void dump(const ast::variable_expr& expr) {
    const auto pad = indent();
    std::println(os_, "{:{}}Var: {} (slot={}) {}", "", pad, expr.name_.lexeme_, expr.slot_, expr.name_.loc_);
  }

  void dump(const ast::binary_expr& expr) {
    const auto pad = indent();
    std::println(os_, "{:{}}Binary: {}{}", "", pad, expr.op_.lexeme_, expr.op_.loc_);

    const auto guard = level_guard{curr_level_};
    dump(expr.left_);
    dump(expr.right_);
  }

  void dump(const ast::assign_expr& expr) {
    const auto pad = indent();
    std::println(os_, "{:{}}Assign: {}", "", pad, expr.loc_);

    const auto guard = level_guard{curr_level_};
    const auto inner_pad = indent();

    std::println(os_, "{:{}}Target:", "", inner_pad);
    dump(expr.target_);

    std::println(os_, "{:{}}Value:", "", inner_pad);
    dump(expr.value_);
  }

  void dump(const ast::compound_assign_expr& expr) {
    const auto pad = indent();
    std::println(os_, "{:{}}CompoundAssign: {}{}", "", pad, expr.op_.lexeme_, expr.op_.loc_);

    const auto guard = level_guard{curr_level_};
    const auto inner_pad = indent();

    std::println(os_, "{:{}}Target:", "", inner_pad);
    dump(expr.target_);

    std::println(os_, "{:{}}Value:", "", inner_pad);
    dump(expr.value_);
  }

  void dump(const ast::pre_update_expr& expr) {
    const auto pad = indent();
    std::println(os_, "{:{}}PreUpdate: {}{}", "", pad, expr.op_.lexeme_, expr.op_.loc_);

    const auto guard = level_guard{curr_level_};
    dump(expr.operand_);
  }

  void dump(const ast::unary_expr& expr) {
    const auto pad = indent();
    std::println(os_, "{:{}}Unary: {}{}", "", pad, expr.op_.lexeme_, expr.op_.loc_);

    const auto guard = level_guard{curr_level_};
    dump(expr.operand_);
  }

  void dump(const ast::postfix_expr& expr) {
    const auto pad = indent();
    std::println(os_, "{:{}}Postfix: {}{}", "", pad, expr.op_.lexeme_, expr.op_.loc_);

    const auto guard = level_guard{curr_level_};
    dump(expr.operand_);
  }

  void dump(const ast::call_expr& expr) {
    const auto pad = indent();
    std::println(os_, "{:{}}Call: {}{}", "", pad, expr.callee_.lexeme_, expr.callee_.loc_);

    const auto guard = level_guard{curr_level_};
    for (auto&& a : expr.args_) dump(a);
  }

  void dump(const ast::method_call_expr& expr) {
    const auto pad = indent();
    std::println(os_, "{:{}}MethodCall: {}{}", "", pad, expr.method_.lexeme_, expr.method_.loc_);

    const auto guard = level_guard{curr_level_};
    const auto inner_pad = indent();

    std::println(os_, "{:{}}Object:", "", inner_pad);
    {
      const auto o_guard = level_guard{curr_level_};
      dump(expr.object_);
    }

    std::println(os_, "{:{}}Args:", "", inner_pad);
    {
      const auto a_guard = level_guard{curr_level_};
      for (auto&& a : expr.args_) dump(a);
    }
  }

  void dump(const ast::member_access_expr& expr) {
    const auto pad = indent();
    std::println(os_, "{:{}}MemberAccess: {}{}", "", pad, expr.member_.lexeme_, expr.member_.loc_);

    const auto guard = level_guard{curr_level_};
    dump(expr.object_);
  }

  std::ostream& os_;
  std::size_t curr_level_{};
};

}  // namespace

void dump(std::span<const ast::statement> statements, std::ostream& os) { ast_dumper{os}.dump(statements); }

}  // namespace cint::debug
