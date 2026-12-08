// bytecode/compiler.cpp

#include "bytecode/compiler.hpp"

#include "ast/expression.hpp"
#include "ast/statement.hpp"
#include "bytecode/chunk.hpp"
#include "bytecode/module.hpp"
#include "bytecode/opcode.hpp"
#include "core/builtins/builtins.hpp"
#include "core/error/diagnostic.hpp"
#include "core/error/error_codes.hpp"
#include "core/literals/literal_pool.hpp"
#include "core/memory/arena.hpp"
#include "core/utils/overloaded.hpp"

#include <algorithm>
#include <array>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <flat_map>
#include <iterator>
#include <optional>
#include <ranges>
#include <span>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace cint::bytecode::compiler {

using tt = core::token_type;
using err = core::error_code;

namespace {

struct op_map_entry {
  tt token_;
  opcode op_;
};

// clang-format off
constexpr auto operations_table = std::array{
    op_map_entry{tt::PLUS, opcode::add},
    op_map_entry{tt::MINUS, opcode::sub},
    op_map_entry{tt::STAR, opcode::mul},
    op_map_entry{tt::SLASH, opcode::div},
    op_map_entry{tt::PERCENT, opcode::mod},
    op_map_entry{tt::BIT_AND, opcode::bit_and},
    op_map_entry{tt::BIT_OR, opcode::bit_or},
    op_map_entry{tt::XOR, opcode::bit_xor},
    op_map_entry{tt::SHL, opcode::shl},
    op_map_entry{tt::SHR, opcode::shr},
    op_map_entry{tt::EQUAL_EQUAL, opcode::eq},
    op_map_entry{tt::BANG_EQUAL, opcode::ne},
    op_map_entry{tt::LESS, opcode::lt},
    op_map_entry{tt::LESS_EQUAL, opcode::le},
    op_map_entry{tt::GREATER, opcode::gt},
    op_map_entry{tt::GREATER_EQUAL, opcode::ge},
    op_map_entry{tt::PLUS_EQUAL, opcode::add},
    op_map_entry{tt::MINUS_EQUAL, opcode::sub},
    op_map_entry{tt::STAR_EQUAL, opcode::mul},
    op_map_entry{tt::SLASH_EQUAL, opcode::div},
    op_map_entry{tt::PERCENT_EQUAL, opcode::mod},
    op_map_entry{tt::BIT_AND_EQUAL, opcode::bit_and},
    op_map_entry{tt::BIT_OR_EQUAL, opcode::bit_or},
    op_map_entry{tt::XOR_EQUAL, opcode::bit_xor},
    op_map_entry{tt::SHL_EQUAL, opcode::shl},
    op_map_entry{tt::SHR_EQUAL, opcode::shr},
};
// clang-format on

opcode lookup_op(tt token) noexcept {
  const auto it = std::ranges::find(operations_table, token, &op_map_entry::token_);
  return (it != operations_table.end()) ? it->op_ : opcode::add;
}

std::uint16_t register_name(std::vector<std::string_view>& names, std::string_view name) {
  const auto it = std::ranges::find(names, name);
  const auto raw_idx = (it != names.end()) ? static_cast<std::size_t>(std::distance(names.begin(), it)) : names.size();
  const auto idx = static_cast<std::uint16_t>(raw_idx);
  if (it == names.end()) names.push_back(name);
  return idx | K_NAME_INDEX_FLAG;
}

class compiler {
 public:
  compiler(const core::literal_pool& literals, core::diagnostic_sink& sink) : literals_{literals}, sink_{sink} {}

  module_entry compile(std::span<const ast::statement> statements) {
    collect_symbols(statements);
    compile_bodies(statements);

    const auto b_guard = builder_guard{builder_, mod_.main_};
    const auto c_guard = ctx_guard{ctx_, fn_ctx{}};
    for (auto&& stmt : statements) {
      if (!std::holds_alternative<core::arena_ptr<ast::func_declaration_stmt>>(stmt) &&
          !std::holds_alternative<core::arena_ptr<ast::struct_declaration_stmt>>(stmt)) {
        compile(stmt);
      }
    }

    const auto ret_slot = ctx_.local_slots_;
    builder_->emit({opcode::load_void, ret_slot});
    builder_->emit({opcode::ret, ret_slot});
    mod_.main_.slot_count_ =
        static_cast<std::uint16_t>(ctx_.local_slots_) + std::max<std::uint16_t>(ctx_.max_temp_sp_, 1);

    return std::move(mod_);
  }

 private:
  struct chunk_builder {
    explicit chunk_builder(chunk& target) noexcept : ch_{target} {}

    std::size_t current_pc() const noexcept { return ch_.code_.size(); }

    std::size_t emit(instruction ins, core::location loc = {}) {
      const auto pc = ch_.code_.size();
      ch_.code_.push_back(ins);
      ch_.locations_.push_back(loc);
      return pc;
    }

    void patch_jump(std::size_t jump_pc, std::size_t target_pc) {
      const auto target = static_cast<std::uint16_t>(target_pc);
      auto&& ins = ch_.code_[jump_pc];
      ch_.code_[jump_pc] = {ins.op(), ins.a(), target, ins.ext()};
    }

    std::uint16_t add_constant(core::value val) {
      const auto idx = static_cast<std::uint16_t>(ch_.constants_.size());
      ch_.constants_.push_back(std::move(val));
      return idx;
    }

   private:
    chunk& ch_;
  };

  struct fn_ctx {
    const core::struct_desc* current_struct_{};
    std::uint16_t local_slots_{};
    std::uint16_t temp_sp_{};
    std::uint16_t max_temp_sp_{};
    bool has_this_{};
  };

  struct ctx_guard {
    ctx_guard(fn_ctx& target, fn_ctx next) : target_{target}, prev_{target_} { target_ = next; }
    ~ctx_guard() { target_ = prev_; }

    ctx_guard(const ctx_guard&) = delete;
    ctx_guard& operator=(const ctx_guard&) = delete;

   private:
    fn_ctx& target_;
    fn_ctx prev_;
  };

  struct temp_guard {
    temp_guard(fn_ctx& ctx, std::uint16_t count)
        : ctx_{ctx}, base_{static_cast<std::uint16_t>(ctx.local_slots_ + ctx.temp_sp_)}, count_{count} {
      ctx_.temp_sp_ = static_cast<std::uint16_t>(ctx_.temp_sp_ + count_);
      ctx_.max_temp_sp_ = std::max(ctx_.max_temp_sp_, ctx_.temp_sp_);
    }

    temp_guard(fn_ctx& ctx, std::optional<std::uint16_t> dst_slot)
        : ctx_{ctx},
          dst_{dst_slot},
          base_{static_cast<std::uint16_t>(ctx.local_slots_ + ctx.temp_sp_)},
          count_{dst_slot ? std::uint16_t{0} : std::uint16_t{1}} {
      ctx_.temp_sp_ = static_cast<std::uint16_t>(ctx_.temp_sp_ + count_);
      ctx_.max_temp_sp_ = std::max(ctx_.max_temp_sp_, ctx_.temp_sp_);
    }

    ~temp_guard() { ctx_.temp_sp_ = static_cast<std::uint16_t>(ctx_.temp_sp_ - count_); }

    temp_guard(const temp_guard&) = delete;
    temp_guard& operator=(const temp_guard&) = delete;

    std::uint16_t slot(std::uint16_t offset = 0) const noexcept {
      if (dst_ && offset == 0) return *dst_;
      return static_cast<std::uint16_t>(base_ + offset);
    }

   private:
    fn_ctx& ctx_;
    std::optional<std::uint16_t> dst_{};
    std::uint16_t base_{};
    std::uint16_t count_{};
  };

  struct builder_guard {
    builder_guard(std::optional<chunk_builder>& slot, chunk& target) : slot_{slot} { slot_.emplace(target); }
    ~builder_guard() { slot_.reset(); }

    builder_guard(const builder_guard&) = delete;
    builder_guard& operator=(const builder_guard&) = delete;

   private:
    std::optional<chunk_builder>& slot_;
  };

  void collect_symbols(std::span<const ast::statement> statements) {
    auto is_name_taken = [&](auto name) noexcept {
      return fn_indices_.contains(name) || struct_indices_.contains(name) || builtin_indices_.contains(name);
    };

    for (auto&& b : core::builtins) {
      if (is_name_taken(b.name_)) {
        sink_.report(err::redeclaration, core::location{}, b.name_);
        continue;
      }
      const auto idx = static_cast<std::uint16_t>(mod_.builtins_.size());
      mod_.builtins_.push_back(&b);
      builtin_indices_.emplace(b.name_, idx);
    }

    for (auto&& stmt : statements) {
      std::visit(core::overloaded{
                     [&](const core::arena_ptr<ast::func_declaration_stmt>& fn_p) {
                       if (!fn_p) return;
                       const auto name = fn_p->name_.lexeme_;
                       if (is_name_taken(name)) {
                         sink_.report(err::redeclaration, fn_p->name_.loc_, name);
                         return;
                       }
                       const auto idx = static_cast<std::uint16_t>(mod_.fn_chunks_.size());
                       mod_.fn_chunks_.emplace_back(name, chunk{});
                       fn_indices_.emplace(name, idx);
                     },
                     [&](const core::arena_ptr<ast::struct_declaration_stmt>& st_p) {
                       if (!st_p) return;
                       const auto name = st_p->name_.lexeme_;
                       if (is_name_taken(name)) {
                         sink_.report(err::redeclaration, st_p->name_.loc_, name);
                         return;
                       }
                       const auto s_idx = static_cast<std::uint16_t>(mod_.structs_.size());
                       auto desc = core::struct_desc{
                           .id_ = s_idx,
                           .name_ = name,
                           .field_names_ = {st_p->field_names_.begin(), st_p->field_names_.end()},
                           .methods_ = {},
                       };
                       desc.methods_.reserve(st_p->methods_.size());
                       for (auto&& method : st_p->methods_) {
                         const auto m_chunk_idx = static_cast<std::uint32_t>(mod_.fn_chunks_.size());
                         mod_.fn_chunks_.emplace_back(method.name_.lexeme_, chunk{});
                         desc.methods_.emplace_back(method.name_.lexeme_, m_chunk_idx,
                                                    static_cast<std::uint16_t>(method.params_.size()));
                       }
                       mod_.structs_.push_back(std::move(desc));
                       struct_indices_.emplace(name, s_idx);
                     },
                     [](const auto&) {},
                 },
                 stmt);
    }
  }

  void compile_bodies(std::span<const ast::statement> statements) {
    for (auto&& stmt : statements) {
      std::visit(core::overloaded{
                     [&](const core::arena_ptr<ast::func_declaration_stmt>& fn_p) {
                       if (!fn_p) return;
                       const auto it = fn_indices_.find(fn_p->name_.lexeme_);
                       if (it != fn_indices_.end()) {
                         auto&& out_fn = mod_.fn_chunks_[it->second];
                         compile_callable(fn_p->name_.loc_, fn_p->params_.size(), fn_p->body_, fn_p->max_slots_,
                                          out_fn);
                       }
                     },
                     [&](const core::arena_ptr<ast::struct_declaration_stmt>& st_p) {
                       if (!st_p) return;
                       const auto it = struct_indices_.find(st_p->name_.lexeme_);
                       if (it == struct_indices_.end()) return;
                       auto&& desc = mod_.structs_[it->second];
                       for (auto&& [idx, method] : std::views::enumerate(st_p->methods_)) {
                         const auto chunk_idx = desc.methods_[idx].fn_chunk_idx_;
                         auto&& out_fn = mod_.fn_chunks_[chunk_idx];
                         compile_callable(method.name_.loc_, method.params_.size(), method.body_, method.max_slots_,
                                          out_fn, true, &desc);
                       }
                     },
                     [](const auto&) {},
                 },
                 stmt);
    }
  }

  void compile_callable(core::location loc, std::size_t param_count, std::span<const ast::statement> body,
                        std::uint32_t max_slots, compiled_fn& out_fn, bool has_this = false,
                        const core::struct_desc* owner_struct = nullptr) {
    const auto local_slots = static_cast<std::uint16_t>(max_slots + has_this);
    out_fn.param_count_ = static_cast<std::uint16_t>(param_count);

    const auto b_guard = builder_guard{builder_, out_fn.body_};
    const auto c_guard = ctx_guard{ctx_, fn_ctx{owner_struct, local_slots, 0, 0, has_this}};
    for (auto&& s : body) compile(s);

    auto ends_with_return = [&](this auto&& self, auto&& stmts) noexcept {
      if (stmts.empty()) return false;
      auto&& last = stmts.back();
      if (std::holds_alternative<core::arena_ptr<ast::return_stmt>>(last)) return true;
      if (const auto blk_p = std::get_if<core::arena_ptr<ast::block_stmt>>(&last))
        return *blk_p && self((*blk_p)->statements_);
      return false;
    };
    if (!ends_with_return(body)) {
      const auto ret_slot = ctx_.local_slots_;
      builder_->emit({opcode::load_void, ret_slot}, loc);
      builder_->emit({opcode::ret, ret_slot}, loc);
    }

    out_fn.body_.slot_count_ =
        static_cast<std::uint16_t>(ctx_.local_slots_) + std::max<std::uint16_t>(ctx_.max_temp_sp_, 1);
  }

  void compile(const ast::statement& stmt) {
    std::visit([&](const auto& s) { compile(*s); }, stmt);
  }

  void compile(const ast::expression_stmt& stmt) { compile(stmt.expr_, std::nullopt); }

  void compile(const ast::var_declaration_stmt& stmt) {
    const auto slot = stmt.slot_ + ctx_.has_this_;
    if (slot >= ctx_.local_slots_) ctx_.local_slots_ = static_cast<std::uint16_t>(slot + 1);
    compile(stmt.initializer_, slot);
  }

  void compile(const ast::func_declaration_stmt&) {}
  void compile(const ast::method_declaration_stmt&) {}
  void compile(const ast::struct_declaration_stmt&) {}

  void compile(const ast::block_stmt& stmt) {
    for (auto&& s : stmt.statements_) compile(s);
  }

  void compile(const ast::while_stmt& stmt) {
    const auto loop_start = builder_->current_pc();
    auto cond_t = temp_guard{ctx_, 1};
    compile(stmt.condition_, cond_t.slot());
    const auto jump_out = builder_->emit({opcode::jump_if_false, cond_t.slot()}, stmt.loc_);

    compile(stmt.block_);
    builder_->emit({opcode::jump, 0, static_cast<std::uint16_t>(loop_start)}, stmt.loc_);
    builder_->patch_jump(jump_out, builder_->current_pc());
  }

  void compile(const ast::for_stmt& stmt) {
    if (stmt.initializer_) compile(*stmt.initializer_);

    const auto loop_start = builder_->current_pc();
    auto jump_out = std::size_t{};
    auto has_cond = false;
    if (stmt.condition_) {
      has_cond = true;
      auto cond_t = temp_guard{ctx_, 1};
      compile(*stmt.condition_, cond_t.slot());
      jump_out = builder_->emit({opcode::jump_if_false, cond_t.slot()}, stmt.loc_);
    }

    compile(stmt.block_);

    if (stmt.increment_) {
      auto inc_t = temp_guard{ctx_, 1};
      compile(*stmt.increment_, inc_t.slot());
    }

    builder_->emit({opcode::jump, 0, static_cast<std::uint16_t>(loop_start)}, stmt.loc_);
    if (has_cond) builder_->patch_jump(jump_out, builder_->current_pc());
  }

  void compile(const ast::if_stmt& stmt) {
    auto cond_t = temp_guard{ctx_, 1};
    compile(stmt.condition_, cond_t.slot());
    const auto jump_else = builder_->emit({opcode::jump_if_false, cond_t.slot()}, stmt.loc_);

    compile(stmt.then_block_);

    if (stmt.else_block_) {
      const auto jump_end = builder_->emit({opcode::jump}, stmt.loc_);
      builder_->patch_jump(jump_else, builder_->current_pc());
      compile(*stmt.else_block_);
      builder_->patch_jump(jump_end, builder_->current_pc());
    } else {
      builder_->patch_jump(jump_else, builder_->current_pc());
    }
  }

  void compile(const ast::return_stmt& stmt) {
    auto ret_t = temp_guard{ctx_, 1};
    if (stmt.value_) {
      compile(*stmt.value_, ret_t.slot());
    } else {
      builder_->emit({opcode::load_void, ret_t.slot()}, stmt.loc_);
    }
    builder_->emit({opcode::ret, ret_t.slot()}, stmt.loc_);
  }

  std::uint16_t compile(const ast::expression& expr, std::optional<std::uint16_t> dst_slot = std::nullopt) {
    return std::visit([&](const auto& e) { return compile(*e, dst_slot); }, expr);
  }

  std::uint16_t compile(const ast::literal_expr& expr, std::optional<std::uint16_t> dst_slot) {
    auto tmp = temp_guard{ctx_, dst_slot};
    const auto out = tmp.slot();
    const auto c_idx = builder_->add_constant(*std::next(literals_.begin(), expr.pool_idx_));
    builder_->emit({opcode::load_const, out, c_idx}, expr.literal_.loc_);
    return out;
  }

  std::uint16_t compile(const ast::variable_expr& expr, std::optional<std::uint16_t> dst_slot) {
    const auto [_, name, loc] = expr.name_;
    if (name == "this") {
      if (!ctx_.has_this_) sink_.report(err::this_outside_method, loc);
      auto tmp = temp_guard{ctx_, dst_slot};
      const auto out = tmp.slot();
      builder_->emit({opcode::load_this, out}, loc);
      return out;
    }

    const auto slot = static_cast<std::size_t>(expr.slot_) + ctx_.has_this_;
    if (!dst_slot || *dst_slot == slot) return slot;

    builder_->emit({opcode::move, *dst_slot, static_cast<std::uint16_t>(slot)}, loc);
    return *dst_slot;
  }

  std::uint16_t compile(const ast::binary_expr& expr, std::optional<std::uint16_t> dst_slot) {
    const auto [type, op, loc] = expr.op_;
    auto out_t = temp_guard{ctx_, dst_slot};
    const auto out = out_t.slot();

    if (type == tt::LOGICAL_AND || type == tt::LOGICAL_OR) {
      auto tmp = temp_guard{ctx_, 1};
      compile(expr.left_, tmp.slot());
      const auto jump_short =
          builder_->emit({type == tt::LOGICAL_AND ? opcode::jump_if_false : opcode::jump_if_true, tmp.slot()}, loc);

      compile(expr.right_, out);
      const auto jump_end = builder_->emit({opcode::jump}, loc);

      builder_->patch_jump(jump_short, builder_->current_pc());
      if (out != tmp.slot()) builder_->emit({opcode::move, out, tmp.slot()}, loc);
      builder_->patch_jump(jump_end, builder_->current_pc());
      return out;
    }

    auto lr = temp_guard{ctx_, 2};
    const auto l_slot = lr.slot(0);
    const auto r_slot = lr.slot(1);
    compile(expr.left_, l_slot);
    compile(expr.right_, r_slot);

    builder_->emit({lookup_op(type), out, l_slot, r_slot}, loc);
    return out;
  }

  std::uint16_t compile(const ast::assign_expr& expr, std::optional<std::uint16_t> dst_slot) {
    auto rhs_t = temp_guard{ctx_, 1};
    const auto rhs_slot = compile(expr.value_, rhs_t.slot());
    store(expr.target_, rhs_slot, expr.loc_);
    if (dst_slot && *dst_slot != rhs_slot) {
      builder_->emit({opcode::move, *dst_slot, rhs_slot}, expr.loc_);
      return *dst_slot;
    }
    return rhs_slot;
  }

  std::uint16_t compile(const ast::compound_assign_expr& expr, std::optional<std::uint16_t> dst_slot) {
    const auto [type, op, loc] = expr.op_;
    auto rhs_t = temp_guard{ctx_, 1};
    const auto rhs_slot = compile(expr.value_, rhs_t.slot());
    return apply_compound_op(expr.target_, lookup_op(type), rhs_slot, loc, dst_slot);
  }

  std::uint16_t compile(const ast::pre_update_expr& expr, std::optional<std::uint16_t> dst_slot) {
    const auto [type, op, loc] = expr.op_;
    const auto bin_op = (type == tt::INCREMENT) ? opcode::add : opcode::sub;
    const auto one_idx = builder_->add_constant(core::value::int_t{1});
    auto one_t = temp_guard{ctx_, 1};
    builder_->emit({opcode::load_const, one_t.slot(), one_idx}, loc);
    return apply_compound_op(expr.operand_, bin_op, one_t.slot(), loc, dst_slot);
  }

  std::uint16_t compile(const ast::unary_expr& expr, std::optional<std::uint16_t> dst_slot) {
    const auto [type, op, loc] = expr.op_;
    auto out_t = temp_guard{ctx_, dst_slot};
    const auto out = out_t.slot();

    auto op_t = temp_guard{ctx_, 1};
    const auto op_slot = compile(expr.operand_, op_t.slot());

    auto u_op = opcode::neg;
    if (type == tt::BANG)
      u_op = opcode::not_;
    else if (type == tt::BIT_NOT)
      u_op = opcode::bit_not;

    builder_->emit({u_op, out, op_slot}, loc);
    return out;
  }

  std::uint16_t compile(const ast::postfix_expr& expr, std::optional<std::uint16_t> dst_slot) {
    const auto [type, op, loc] = expr.op_;
    auto out_t = temp_guard{ctx_, dst_slot};
    const auto out = out_t.slot();

    compile(expr.operand_, out);

    const auto bin_op = (type == tt::INCREMENT) ? opcode::add : opcode::sub;
    const auto one_idx = builder_->add_constant(core::value::int_t{1});
    auto one_t = temp_guard{ctx_, 1};
    builder_->emit({opcode::load_const, one_t.slot(), one_idx}, loc);

    apply_compound_op(expr.operand_, bin_op, one_t.slot(), loc, std::nullopt);
    return out;
  }

  std::uint16_t compile(const ast::call_expr& expr, std::optional<std::uint16_t> dst_slot) {
    const auto [_, name, loc] = expr.callee_;
    const auto argc = static_cast<std::uint8_t>(expr.args_.size());

    auto args_t = temp_guard{ctx_, argc};
    for (auto&& [idx, arg] : std::views::enumerate(expr.args_))
      compile(arg, args_t.slot(static_cast<std::uint16_t>(idx)));

    auto out_t = temp_guard{ctx_, dst_slot};
    const auto out = out_t.slot();

    if (const auto s_it = struct_indices_.find(name); s_it != struct_indices_.end()) {
      builder_->emit({opcode::new_struct, out, s_it->second}, loc);
      return out;
    }
    if (const auto b_it = builtin_indices_.find(name); b_it != builtin_indices_.end()) {
      builder_->emit({opcode::call_builtin, out, b_it->second, args_t.slot(0), argc}, loc);
      return out;
    }
    if (const auto f_it = fn_indices_.find(name); f_it != fn_indices_.end()) {
      builder_->emit({opcode::call, out, f_it->second, args_t.slot(0), argc}, loc);
      return out;
    }

    sink_.report(err::undefined_function, loc, name);
    return out;
  }

  std::uint16_t compile(const ast::method_call_expr& expr, std::optional<std::uint16_t> dst_slot) {
    const auto [_, name, loc] = expr.method_;
    const auto total_with_recv = static_cast<std::uint8_t>(expr.args_.size() + 1);

    auto args_t = temp_guard{ctx_, total_with_recv};
    compile(expr.object_, args_t.slot(0));
    for (auto&& [idx, arg] : std::views::enumerate(expr.args_))
      compile(arg, args_t.slot(static_cast<std::uint16_t>(idx + 1)));

    auto out_t = temp_guard{ctx_, dst_slot};
    const auto out = out_t.slot();

    const auto name_idx = register_name(mod_.names_, name);
    builder_->emit({opcode::call_method, out, name_idx, args_t.slot(0), total_with_recv}, loc);
    return out;
  }

  std::uint16_t compile(const ast::member_access_expr& expr, std::optional<std::uint16_t> dst_slot) {
    const auto [_, name, loc] = expr.member_;
    auto obj_t = temp_guard{ctx_, 1};
    const auto obj_slot = compile(expr.object_, obj_t.slot());

    auto out_t = temp_guard{ctx_, dst_slot};
    const auto out = out_t.slot();

    const auto field_operand = resolve_field_operand(expr, name, loc);
    if (!field_operand) return out;

    builder_->emit({opcode::get_field, out, obj_slot, *field_operand}, loc);
    return out;
  }

  std::optional<std::uint16_t> resolve_field_operand(const ast::member_access_expr& expr, std::string_view name,
                                                     core::location loc) {
    const auto var_p = std::get_if<core::arena_ptr<ast::variable_expr>>(&expr.object_);
    if (ctx_.has_this_ && ctx_.current_struct_ && var_p && *var_p && (*var_p)->name_.lexeme_ == "this") {
      auto&& fields = ctx_.current_struct_->field_names_;
      const auto it = std::ranges::find(fields, name);
      if (it == fields.end()) {
        sink_.report(err::no_such_field, loc, ctx_.current_struct_->name_, name);
        return std::nullopt;
      }
      return std::distance(fields.begin(), it);
    }
    return register_name(mod_.names_, name);
  }

  void store(const ast::expression& target, std::uint16_t val_slot, core::location loc) {
    if (const auto var_p = std::get_if<core::arena_ptr<ast::variable_expr>>(&target)) {
      if (!*var_p || (*var_p)->name_.lexeme_ == "this") {
        sink_.report(err::not_an_lvalue, loc);
        return;
      }
      const auto slot = static_cast<std::size_t>((*var_p)->slot_) + ctx_.has_this_;
      if (slot != val_slot) builder_->emit({opcode::move, static_cast<std::uint16_t>(slot), val_slot}, loc);
      return;
    }

    if (const auto mem_p = std::get_if<core::arena_ptr<ast::member_access_expr>>(&target)) {
      if (!*mem_p) {
        sink_.report(err::not_an_lvalue, loc);
        return;
      }
      auto obj_t = temp_guard{ctx_, 1};
      const auto obj_slot = compile((*mem_p)->object_, obj_t.slot());
      const auto field_operand = resolve_field_operand(**mem_p, (*mem_p)->member_.lexeme_, (*mem_p)->member_.loc_);
      if (!field_operand) return;

      builder_->emit({opcode::set_field, obj_slot, *field_operand, val_slot}, loc);
      return;
    }

    sink_.report(err::not_an_lvalue, loc);
  }

  std::uint16_t apply_compound_op(const ast::expression& target, opcode bin_op, std::uint16_t rhs_slot,
                                  core::location loc, std::optional<std::uint16_t> dst_slot) {
    auto out_t = temp_guard{ctx_, dst_slot};
    const auto out = out_t.slot();

    if (const auto var_p = std::get_if<core::arena_ptr<ast::variable_expr>>(&target)) {
      if (!*var_p || (*var_p)->name_.lexeme_ == "this") {
        sink_.report(err::not_an_lvalue, loc);
        return out;
      }
      const auto var_slot = static_cast<std::uint16_t>((*var_p)->slot_ + ctx_.has_this_);
      auto cur_t = temp_guard{ctx_, 1};
      builder_->emit({opcode::move, cur_t.slot(), var_slot}, loc);
      builder_->emit({bin_op, cur_t.slot(), cur_t.slot(), rhs_slot}, loc);
      builder_->emit({opcode::move, var_slot, cur_t.slot()}, loc);
      if (dst_slot && out != cur_t.slot()) builder_->emit({opcode::move, out, cur_t.slot()}, loc);
      return out;
    }

    if (const auto mem_p = std::get_if<core::arena_ptr<ast::member_access_expr>>(&target)) {
      if (!*mem_p) {
        sink_.report(err::not_an_lvalue, loc);
        return out;
      }
      auto obj_t = temp_guard{ctx_, 1};
      const auto obj_slot = compile((*mem_p)->object_, obj_t.slot());
      const auto field_operand = resolve_field_operand(**mem_p, (*mem_p)->member_.lexeme_, (*mem_p)->member_.loc_);
      if (!field_operand) return out;

      auto cur_t = temp_guard{ctx_, 1};
      builder_->emit({opcode::get_field, cur_t.slot(), obj_slot, *field_operand}, loc);
      builder_->emit({bin_op, cur_t.slot(), cur_t.slot(), rhs_slot}, loc);
      builder_->emit({opcode::set_field, obj_slot, *field_operand, cur_t.slot()}, loc);
      if (dst_slot && out != cur_t.slot()) builder_->emit({opcode::move, out, cur_t.slot()}, loc);
      return out;
    }

    sink_.report(err::not_an_lvalue, loc);
    return out;
  }

  const core::literal_pool& literals_;
  core::diagnostic_sink& sink_;

  module_entry mod_;
  fn_ctx ctx_;
  std::optional<chunk_builder> builder_;

  std::flat_map<std::string_view, std::uint16_t> fn_indices_;
  std::flat_map<std::string_view, std::uint16_t> struct_indices_;
  std::flat_map<std::string_view, std::uint16_t> builtin_indices_;
};

}  // namespace

module_entry compile(std::span<const ast::statement> statements, const core::literal_pool& literals,
                     core::diagnostic_sink& sink) {
  return compiler{literals, sink}.compile(statements);
}

}  // namespace cint::bytecode::compiler
