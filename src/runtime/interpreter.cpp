// runtime/interpreter.cpp
#include "runtime/interpreter.hpp"

#include "ast/expression.hpp"
#include "ast/statement.hpp"
#include "core/builtins/builtins.hpp"
#include "core/error/error_codes.hpp"
#include "core/symbol/symbol_registry.hpp"
#include "core/token/token_types.hpp"
#include "core/utils/literal_pool.hpp"
#include "core/utils/overloaded.hpp"
#include "core/value/value.hpp"
#include "debug/debug_writer.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <iterator>
#include <memory_resource>
#include <ranges>
#include <span>
#include <utility>
#include <vector>

namespace cint {

using tt = core::token_type;
using err = core::error_code;

namespace {

template <typename Fn>
auto with_value_error(core::location loc, std::string_view op_or_name, Fn&& fn) {
  try {
    return fn();
  } catch (const core::value_error& e) {
    throw runtime_error{e.code_, loc, op_or_name};
  }
}

template <std::size_t BufBytes = 512, typename EvalFn>
auto with_eval_args(std::span<const ast::expression> expr_args, EvalFn&& eval_fn, auto&& invoke_fn) {
  auto buf = std::array<std::byte, BufBytes>{};
  auto mr = std::pmr::monotonic_buffer_resource{buf.data(), buf.size()};
  auto args = std::pmr::vector<core::value>(&mr);
  args.reserve(expr_args.size());
  std::ranges::transform(expr_args, std::back_inserter(args), std::forward<EvalFn>(eval_fn));
  return invoke_fn(std::span<const core::value>{args});
}

core::value& resolve_field(core::value::struct_t& st, std::string_view member_name, core::location loc) {
  auto&& names = st.node_->field_names_;
  const auto it = std::ranges::find(names, member_name);
  if (it == names.end()) [[unlikely]]
    throw runtime_error{err::no_such_field, loc, st.node_->name_, member_name};

  return st.fields_[static_cast<std::size_t>(std::distance(names.begin(), it))];
}

core::value step_value(core::value& target, core::token_type op_type, bool is_prefix) {
  const auto delta = core::value{core::value::int_t{1}};
  const auto prev = is_prefix ? core::value{} : target;

  target = (op_type == tt::INCREMENT) ? (target + delta) : (target - delta);
  return is_prefix ? target : prev;
}

}  // namespace

struct interpreter::execution_result {
  enum class kind : std::uint8_t { normal, return_ };

  kind kind_{kind::normal};
  core::value value_;

  static execution_result normal() { return {kind::normal, {}}; }
  static execution_result return_(core::value v) { return {kind::return_, std::move(v)}; }

  bool is_return() const noexcept { return kind_ == kind::return_; }
};

interpreter::interpreter(std::span<const ast::statement> statements, const core::symbol_registry& registry,
                         debug::debug_writer& writer, const core::literal_pool& literals)
    : registry_{registry},
      writer_{writer},
      literals_{literals},
      exec_enabled_debug_{writer.enabled(debug::trace_level::execution)},
      ret_enabled_debug_{writer.enabled(debug::trace_level::returns)} {
  for (auto&& stmt : statements) {
    if (!std::holds_alternative<core::arena_ptr<ast::func_declaration_stmt>>(stmt)) execute(stmt);
  }
}

interpreter::execution_result interpreter::execute(const ast::statement& stmt) {
  if (exec_enabled_debug_) [[unlikely]]
    writer_.print(stmt);
  return std::visit([&](const auto& s) { return execute(*s); }, stmt);
}

interpreter::execution_result interpreter::execute(const ast::expression_stmt& stmt) {
  std::ignore = evaluate(stmt.expr_);
  return execution_result::normal();
}

interpreter::execution_result interpreter::execute(const ast::var_declaration_stmt& stmt) {
  const auto idx = frame_base_ + stmt.slot_;
  if (idx >= slots_.size()) slots_.resize(idx + 1);
  slots_[idx] = evaluate(stmt.initializer_);
  return execution_result::normal();
}

interpreter::execution_result interpreter::execute(const ast::func_declaration_stmt&) {
  return execution_result::normal();
}

interpreter::execution_result interpreter::execute(const ast::struct_declaration_stmt&) {
  return execution_result::normal();
}

interpreter::execution_result interpreter::execute(const ast::block_stmt& stmt) {
  for (auto&& s : stmt.statements_) {
    auto&& res = execute(s);
    if (res.is_return()) return res;
  }
  return execution_result::normal();
}

interpreter::execution_result interpreter::execute(const ast::while_stmt& stmt) {
  while (evaluate(stmt.condition_).to_bool()) {
    auto&& res = execute(stmt.block_);
    if (res.is_return()) return res;
  }
  return execution_result::normal();
}

interpreter::execution_result interpreter::execute(const ast::for_stmt& stmt) {
  if (stmt.initializer_) execute(*stmt.initializer_);
  while (!stmt.condition_ || evaluate(*stmt.condition_).to_bool()) {
    auto&& res = execute(stmt.block_);
    if (res.is_return()) return res;
    if (stmt.increment_) std::ignore = evaluate(*stmt.increment_);
  }
  return execution_result::normal();
}

interpreter::execution_result interpreter::execute(const ast::if_stmt& stmt) {
  if (evaluate(stmt.condition_).to_bool()) return execute(stmt.then_block_);
  if (stmt.else_block_) return execute(*stmt.else_block_);
  return execution_result::normal();
}

interpreter::execution_result interpreter::execute(const ast::return_stmt& stmt) {
  auto&& ret_val = stmt.value_ ? evaluate(*stmt.value_) : core::value{};
  return execution_result::return_(std::move(ret_val));
}

core::value& interpreter::evaluate_lvalue(const ast::expression& expr, core::location loc) {
  return std::visit(core::overloaded{
                        [&](const core::arena_ptr<ast::variable_expr>& e) -> core::value& {
                          if (e->name_.lexeme_ == "this") {
                            if (!current_this_.get()) [[unlikely]]
                              throw runtime_error{err::this_outside_method, e->name_.loc_};
                            throw runtime_error{err::not_an_lvalue, e->name_.loc_};
                          }
                          return slots_[frame_base_ + e->slot_];
                        },
                        [&](const core::arena_ptr<ast::member_access_expr>& e) -> core::value& {
                          if (auto var_p = std::get_if<core::arena_ptr<ast::variable_expr>>(&e->object_)) {
                            if ((*var_p)->name_.lexeme_ == "this") {
                              if (!current_this_.get()) [[unlikely]]
                                throw runtime_error{err::this_outside_method, (*var_p)->name_.loc_};
                              return resolve_field(*current_this_, e->member_.lexeme_, e->member_.loc_);
                            }
                          }
                          auto&& obj = evaluate_lvalue(e->object_, e->member_.loc_);
                          if (!obj.is_struct()) [[unlikely]]
                            throw runtime_error{err::not_a_struct, e->member_.loc_};
                          return resolve_field(obj.to_struct(), e->member_.lexeme_, e->member_.loc_);
                        },
                        [&](const auto&) -> core::value& { throw runtime_error{err::not_an_lvalue, loc}; },
                    },
                    expr);
}

core::value interpreter::evaluate(const ast::expression& expr) {
  return std::visit(core::overloaded{
                        [&](const core::arena_ptr<ast::literal_expr>& e) { return literals_.get(e->pool_idx_); },
                        [&](const core::arena_ptr<ast::variable_expr>& e) {
                          if (e->name_.lexeme_ == "this") {
                            if (!current_this_.get()) [[unlikely]]
                              throw runtime_error{err::this_outside_method, e->name_.loc_};
                            return core::value{current_this_};
                          }
                          return slots_[frame_base_ + e->slot_];
                        },
                        [&](const core::arena_ptr<ast::member_access_expr>& e) {
                          auto&& obj = evaluate(e->object_);
                          if (!obj.is_struct()) [[unlikely]]
                            throw runtime_error{err::not_a_struct, e->member_.loc_};
                          return resolve_field(obj.to_struct(), e->member_.lexeme_, e->member_.loc_);
                        },
                        [&](const core::arena_ptr<ast::binary_expr>& e) { return evaluate(*e); },
                        [&](const core::arena_ptr<ast::assignment_expr>& e) { return evaluate(*e); },
                        [&](const core::arena_ptr<ast::unary_expr>& e) { return evaluate(*e); },
                        [&](const core::arena_ptr<ast::postfix_expr>& e) { return evaluate(*e); },
                        [&](const core::arena_ptr<ast::call_expr>& e) { return evaluate(*e); },
                        [&](const core::arena_ptr<ast::method_call_expr>& e) { return evaluate(*e); },
                    },
                    expr);
}

core::value interpreter::evaluate(const ast::binary_expr& expr) {
  const auto [type, op, loc] = expr.op_;
  return with_value_error(loc, op, [&] -> core::value {
    auto&& left = evaluate(expr.left_);

    if (type == tt::LOGICAL_AND) return left.to_bool() && evaluate(expr.right_).to_bool();
    if (type == tt::LOGICAL_OR) return left.to_bool() || evaluate(expr.right_).to_bool();

    auto&& right = evaluate(expr.right_);
    switch (type) {
      case tt::PLUS:
        return left + right;
      case tt::MINUS:
        return left - right;
      case tt::STAR:
        return left * right;
      case tt::SLASH:
        return left / right;
      case tt::PERCENT:
        return left % right;
      case tt::EQUAL_EQUAL:
        return left == right;
      case tt::BANG_EQUAL:
        return left != right;
      case tt::LESS:
        return left < right;
      case tt::LESS_EQUAL:
        return left <= right;
      case tt::GREATER:
        return left > right;
      case tt::GREATER_EQUAL:
        return left >= right;
      case tt::BIT_AND:
        return left & right;
      case tt::BIT_OR:
        return left | right;
      case tt::XOR:
        return left ^ right;
      case tt::SHL:
        return left << right;
      case tt::SHR:
        return left >> right;
      default:
        throw runtime_error{err::unsupported_binary_operator, loc};
    }
  });
}

core::value interpreter::evaluate(const ast::assignment_expr& expr) {
  const auto [type, op, loc] = expr.op_;
  auto&& right = evaluate(expr.value_);
  auto&& target = evaluate_lvalue(expr.target_, loc);

  return with_value_error(loc, op, [&]() {
    switch (type) {
      case tt::EQUAL:
        target = std::move(right);
        break;
      case tt::PLUS_EQUAL:
        target = target + right;
        break;
      case tt::MINUS_EQUAL:
        target = target - right;
        break;
      case tt::STAR_EQUAL:
        target = target * right;
        break;
      case tt::SLASH_EQUAL:
        target = target / right;
        break;
      case tt::PERCENT_EQUAL:
        target = target % right;
        break;
      case tt::BIT_AND_EQUAL:
        target = target & right;
        break;
      case tt::BIT_OR_EQUAL:
        target = target | right;
        break;
      case tt::XOR_EQUAL:
        target = target ^ right;
        break;
      case tt::SHL_EQUAL:
        target = target << right;
        break;
      case tt::SHR_EQUAL:
        target = target >> right;
        break;
      default:
        throw runtime_error{err::unsupported_binary_operator, loc};
    }
    return target;
  });
}

core::value interpreter::evaluate(const ast::unary_expr& expr) {
  const auto [type, op, loc] = expr.op_;
  return with_value_error(loc, op, [&] -> core::value {
    if (type == tt::INCREMENT || type == tt::DECREMENT) {
      auto&& target = evaluate_lvalue(expr.operand_, loc);
      return step_value(target, type, true);
    }

    auto&& operand = evaluate(expr.operand_);
    switch (type) {
      case tt::MINUS:
        return -operand;
      case tt::BANG:
        return !operand;
      case tt::BIT_NOT:
        return ~operand;
      default:
        throw runtime_error{err::unsupported_unary_operator, loc};
    }
  });
}

core::value interpreter::evaluate(const ast::postfix_expr& expr) {
  const auto [type, op, loc] = expr.op_;
  return with_value_error(loc, op, [&] {
    if (type != tt::INCREMENT && type != tt::DECREMENT) throw runtime_error{err::unsupported_postfix_operator, loc};
    auto&& target = evaluate_lvalue(expr.operand_, loc);
    return step_value(target, type, false);
  });
}

core::value interpreter::evaluate(const ast::call_expr& expr) {
  const auto [_, name, loc] = expr.callee_;

  const auto func = registry_.find(name);
  if (func == registry_.end()) [[unlikely]]
    throw runtime_error{err::undefined_function, loc, name};

  if (recursion_depth_ >= MAX_RECURSION_DEPTH) [[unlikely]]
    throw runtime_error{err::stack_overflow, loc};

  ++recursion_depth_;
  struct depth_guard {
    std::uint32_t& d;
    ~depth_guard() { --d; }
  } d_guard{recursion_depth_};

  return with_eval_args(
      expr.args_, [&](auto&& a) { return evaluate(a); },
      [&](std::span<const core::value> args) {
        return with_value_error(
            loc, name, [&] { return std::visit([&](const auto& ptr) { return call(ptr, args); }, func->info_); });
      });
}

core::value interpreter::evaluate(const ast::method_call_expr& expr) {
  const auto [_, name, loc] = expr.method_;

  auto&& recv = evaluate(expr.object_);
  if (!recv.is_struct()) [[unlikely]]
    throw runtime_error{err::not_a_struct, loc};

  auto obj_ptr = recv.to_struct_ptr();
  const auto struct_it = registry_.find(obj_ptr->node_->name_);
  if (struct_it == registry_.end()) [[unlikely]]
    throw runtime_error{err::undefined_function, loc, obj_ptr->node_->name_};

  const auto st_ast = std::get_if<core::symbol_registry::struct_ptr>(&struct_it->info_);
  if (!st_ast || !*st_ast) [[unlikely]]
    throw runtime_error{err::not_a_struct, loc};

  const auto method_it = std::ranges::find((*st_ast)->methods_, name, [](const auto& m) { return m.name_.lexeme_; });
  if (method_it == (*st_ast)->methods_.end()) [[unlikely]]
    throw runtime_error{err::no_such_method, loc, obj_ptr->node_->name_, name};

  return with_eval_args(
      expr.args_, [&](auto&& a) { return evaluate(a); },
      [&](std::span<const core::value> args) {
        const auto saved_this = current_this_;
        struct this_guard {
          core::value::struct_ptr& target;
          core::value::struct_ptr prev;
          ~this_guard() { target = std::move(prev); }
        } t_guard{current_this_, saved_this};
        current_this_ = std::move(obj_ptr);

        return with_value_error(loc, name, [&] { return call(&*method_it, args); });
      });
}

core::value interpreter::call(core::symbol_registry::builtin_func_ptr ptr, std::span<const core::value> args) {
  auto&& result = ptr->impl_(args);
  if (ret_enabled_debug_) [[unlikely]]
    writer_.print_return(ptr->name_, result);
  return result;
}

core::value interpreter::call(core::symbol_registry::func_ptr ptr, std::span<const core::value> args) {
  auto&& params = ptr->params_;
  if (args.size() != params.size()) [[unlikely]]
    throw runtime_error{err::argument_count_mismatch, ptr->loc_, ptr->name_.lexeme_, params.size(), args.size()};

  const auto saved_base = frame_base_;
  const auto saved_size = slots_.size();
  frame_base_ = saved_size;
  slots_.resize(frame_base_ + ptr->max_slots_);

  struct frame_guard {
    std::vector<core::value>& slots;
    std::size_t& frame_base;
    std::size_t saved_base;
    std::size_t saved_size;
    ~frame_guard() {
      slots.resize(saved_size);
      frame_base = saved_base;
    }
  } f_guard{slots_, frame_base_, saved_base, saved_size};

  for (auto&& [pos, arg] : std::views::enumerate(args)) slots_[frame_base_ + static_cast<std::size_t>(pos)] = arg;

  auto result = core::value{};
  for (auto&& s : ptr->body_) {
    auto&& r = execute(s);
    if (r.is_return()) {
      result = std::move(r.value_);
      break;
    }
  }

  if (ret_enabled_debug_) [[unlikely]]
    writer_.print_return(ptr->name_.lexeme_, result);
  return result;
}

core::value interpreter::call(core::symbol_registry::struct_ptr ptr, std::span<const core::value> args) {
  if (!args.empty()) [[unlikely]]
    throw runtime_error{err::argument_count_mismatch, ptr->loc_, ptr->name_, 0, args.size()};
  return core::value::struct_t{ptr, std::vector<core::value>(ptr->field_names_.size())};
}

}  // namespace cint
