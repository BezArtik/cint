// runtime/interpreter.hpp
#pragma once
#include "ast/nodes.hpp"
#include "core/error/diagnostic.hpp"
#include "core/symbol/symbol_registry.hpp"
#include "core/token/token.hpp"
#include "core/utils/literal_pool.hpp"
#include "core/value/value.hpp"
#include "debug/debug_writer.hpp"

#include <span>
#include <utility>

namespace cint {

struct runtime_error : std::exception {
  core::diagnostic diag_;

  template <typename... Args>
  runtime_error(core::error_code c, core::location l, Args&&... args)
      : diag_{c, l, core::format_message(c, std::forward<Args>(args)...)} {}

  [[nodiscard]] const char* what() const noexcept override { return diag_.message_.c_str(); }
};

class interpreter {
 public:
  interpreter(std::span<const ast::statement> statements, const core::symbol_registry& registry,
              debug::debug_writer& writer, const core::literal_pool& literals);

 private:
  struct execution_result;

  execution_result execute(const ast::statement& stmt);
  execution_result execute(const ast::expression_stmt& stmt);
  execution_result execute(const ast::var_declaration_stmt& stmt);
  execution_result execute(const ast::func_declaration_stmt&);
  execution_result execute(const ast::struct_declaration_stmt&);
  execution_result execute(const ast::block_stmt& stmt);
  execution_result execute(const ast::while_stmt& stmt);
  execution_result execute(const ast::for_stmt& stmt);
  execution_result execute(const ast::if_stmt& stmt);
  execution_result execute(const ast::return_stmt& stmt);

  core::value evaluate(const ast::expression& expr);
  core::value evaluate(const ast::binary_expr& expr);
  core::value evaluate(const ast::assignment_expr& expr);
  core::value evaluate(const ast::unary_expr& expr);
  core::value evaluate(const ast::postfix_expr& expr);
  core::value evaluate(const ast::call_expr& expr);
  core::value evaluate(const ast::method_call_expr& expr);

  core::value& evaluate_lvalue(const ast::expression& expr, core::location loc);
  std::size_t eval_args(std::span<const ast::expression> expr_args);

  core::value call(core::symbol_registry::builtin_func_ptr ptr, std::span<const core::value> args);
  core::value call(core::symbol_registry::func_ptr ptr, std::span<const core::value> args);
  core::value call(core::symbol_registry::struct_ptr ptr, std::span<const core::value> args);

  const core::symbol_registry& registry_;
  debug::debug_writer& writer_;
  const core::literal_pool& literals_;
  const bool exec_enabled_debug_{};
  const bool ret_enabled_debug_{};

  std::vector<core::value> slots_;
  std::vector<core::value> arg_stack_;
  core::value::struct_ptr current_this_{};
  std::size_t frame_base_{};
  std::uint32_t recursion_depth_{};

  static constexpr std::uint32_t MAX_RECURSION_DEPTH{250};
};

}  // namespace cint
