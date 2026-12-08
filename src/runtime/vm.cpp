// runtime/vm.cpp

#include "runtime/vm.hpp"

#include "bytecode/opcode.hpp"
#include "core/error/diagnostic.hpp"
#include "core/error/error_codes.hpp"
#include "core/value/value.hpp"

#include <algorithm>
#include <cstddef>
#include <exception>
#include <span>
#include <utility>
#include <vector>

namespace cint::runtime::vm {

using op = bytecode::opcode;
using err = core::error_code;

namespace {

struct runtime_error : std::exception {};

template <typename... Args>
[[noreturn]] void raise_error(core::diagnostic_sink& sink, core::error_code code, core::location loc, Args&&... args) {
  sink.report(code, loc, std::forward<Args>(args)...);
  throw runtime_error{};
}

std::size_t resolve_field_index(core::diagnostic_sink& sink, const core::value::struct_t& st, std::uint16_t operand,
                                std::span<const std::string_view> names_pool, core::location loc) {
  auto&& fields = st.desc_->field_names_;
  if ((operand & bytecode::K_NAME_INDEX_FLAG) == 0) return operand;

  const auto name_idx = static_cast<std::size_t>(operand & bytecode::K_INDEX_MASK);
  const auto field_name = names_pool[name_idx];
  const auto it = std::ranges::find(fields, field_name);
  if (it == fields.end()) [[unlikely]]
    raise_error(sink, err::no_such_field, loc, st.desc_->name_, field_name);

  return std::distance(fields.begin(), it);
}

class vm {
 public:
  vm(const bytecode::module_entry& mod, core::diagnostic_sink& sink) : mod_{mod}, sink_{sink} {}

  void run() {
    frames_.clear();
    slots_.clear();
    builtin_args_buf_.clear();
    recursion_depth_ = 0;

    slots_.resize(mod_.main_.slot_count_);
    frames_.emplace_back(&mod_.main_);

    try {
      execute_loop();
    } catch (const runtime_error&) {
    }
  }

 private:
  struct call_frame {
    const bytecode::chunk* fn_chunk_{};
    std::size_t pc_{};
    std::size_t base_slot_{};
    std::uint16_t ret_slot_{};
  };

  std::size_t ensure_frame_slots(std::size_t caller_base, std::size_t caller_slots, std::size_t callee_slots) {
    const auto new_base = caller_base + caller_slots;
    const auto needed = new_base + callee_slots;
    if (needed > slots_.size()) slots_.resize(needed);
    return new_base;
  }

  void execute_loop() {
    while (!frames_.empty()) {
      auto&& frame = frames_.back();
      auto&& ch = *frame.fn_chunk_;
      const auto code = ch.code_;
      const auto constants = ch.constants_;
      const auto locations = ch.locations_;

      if (frame.pc_ >= code.size()) {
        frames_.pop_back();
        continue;
      }

      const auto pc = frame.pc_++;
      const auto ins = code[pc];
      const auto loc = locations[pc];
      const auto code_op = ins.op();
      const auto a = ins.a();
      const auto b = ins.b();
      const auto c = ins.c();
      const auto ext = ins.ext();

      auto slot_at = [&](std::uint16_t idx) -> core::value& {
        const auto abs = frame.base_slot_ + idx;
        if (abs >= slots_.size()) slots_.resize(abs + 1);
        return slots_[abs];
      };

      try {
        switch (code_op) {
          case op::load_const: {
            if (b >= constants.size()) [[unlikely]]
              raise_error(sink_, err::stack_overflow, loc);
            slot_at(a) = constants[b];
            break;
          }
          case op::move: {
            if (a != b) slot_at(a) = slot_at(b);
            break;
          }
          case op::load_this: {
            slot_at(a) = slot_at(0);
            break;
          }
          case op::load_void: {
            slot_at(a) = core::value{};
            break;
          }
          case op::add: {
            slot_at(a) = slot_at(b) + slot_at(c);
            break;
          }
          case op::sub: {
            slot_at(a) = slot_at(b) - slot_at(c);
            break;
          }
          case op::mul: {
            slot_at(a) = slot_at(b) * slot_at(c);
            break;
          }
          case op::div: {
            slot_at(a) = slot_at(b) / slot_at(c);
            break;
          }
          case op::mod: {
            slot_at(a) = slot_at(b) % slot_at(c);
            break;
          }
          case op::neg: {
            slot_at(a) = -slot_at(b);
            break;
          }
          case op::not_: {
            slot_at(a) = !slot_at(b);
            break;
          }
          case op::bit_not: {
            slot_at(a) = ~slot_at(b);
            break;
          }
          case op::bit_and: {
            slot_at(a) = slot_at(b) & slot_at(c);
            break;
          }
          case op::bit_or: {
            slot_at(a) = slot_at(b) | slot_at(c);
            break;
          }
          case op::bit_xor: {
            slot_at(a) = slot_at(b) ^ slot_at(c);
            break;
          }
          case op::shl: {
            slot_at(a) = slot_at(b) << slot_at(c);
            break;
          }
          case op::shr: {
            slot_at(a) = slot_at(b) >> slot_at(c);
            break;
          }
          case op::eq: {
            slot_at(a) = (slot_at(b) == slot_at(c));
            break;
          }
          case op::ne: {
            slot_at(a) = (slot_at(b) != slot_at(c));
            break;
          }
          case op::lt: {
            slot_at(a) = (slot_at(b) < slot_at(c));
            break;
          }
          case op::le: {
            slot_at(a) = (slot_at(b) <= slot_at(c));
            break;
          }
          case op::gt: {
            slot_at(a) = (slot_at(b) > slot_at(c));
            break;
          }
          case op::ge: {
            slot_at(a) = (slot_at(b) >= slot_at(c));
            break;
          }
          case op::jump: {
            if (b > code.size()) [[unlikely]]
              raise_error(sink_, err::stack_overflow, loc);
            frame.pc_ = b;
            break;
          }
          case op::jump_if_false: {
            if (b > code.size()) [[unlikely]]
              raise_error(sink_, err::stack_overflow, loc);
            if (!slot_at(a).to_bool()) frame.pc_ = b;
            break;
          }
          case op::jump_if_true: {
            if (b > code.size()) [[unlikely]]
              raise_error(sink_, err::stack_overflow, loc);
            if (slot_at(a).to_bool()) frame.pc_ = b;
            break;
          }
          case op::new_struct: {
            auto&& desc = mod_.structs_[b];
            slot_at(a) = core::value::struct_t{&desc, std::vector<core::value>(desc.field_names_.size())};
            break;
          }
          case op::get_field: {
            auto&& obj = slot_at(b);
            const auto idx = resolve_field_index(sink_, obj.to_struct(), c, mod_.names_, loc);
            slot_at(a) = obj.to_struct().fields_[idx];
            break;
          }
          case op::set_field: {
            auto&& obj = slot_at(a);
            const auto idx = resolve_field_index(sink_, obj.to_struct(), b, mod_.names_, loc);
            obj.to_struct().fields_[idx] = slot_at(c);
            break;
          }
          case op::call_builtin: {
            const auto b_ptr = mod_.builtins_[b];
            const auto argc = static_cast<std::size_t>(ext);
            builtin_args_buf_.clear();
            if (builtin_args_buf_.capacity() < argc) builtin_args_buf_.reserve(argc);
            for (std::size_t i = 0; i < argc; ++i)
              builtin_args_buf_.push_back(slot_at(static_cast<std::uint16_t>(c + i)));

            slot_at(a) = b_ptr->impl_(builtin_args_buf_);
            break;
          }
          case op::call: {
            if (recursion_depth_ >= MAX_RECURSION_DEPTH) [[unlikely]]
              raise_error(sink_, err::stack_overflow, loc);

            auto&& [name, body, param_count] = mod_.fn_chunks_[b];
            const auto argc = static_cast<std::size_t>(ext);
            if (argc != param_count) [[unlikely]]
              raise_error(sink_, err::argument_count_mismatch, loc, name, param_count, argc);

            const auto caller_base = frame.base_slot_;
            const auto new_base = ensure_frame_slots(caller_base, ch.slot_count_, body.slot_count_);
            for (std::size_t i = 0; i < argc; ++i) slots_[new_base + i] = std::move(slots_[caller_base + c + i]);

            ++recursion_depth_;
            frames_.emplace_back(&body, std::size_t{}, new_base, a);
            break;
          }
          case op::call_method: {
            if (recursion_depth_ >= MAX_RECURSION_DEPTH) [[unlikely]]
              raise_error(sink_, err::stack_overflow, loc);

            const auto caller_base = frame.base_slot_;
            const auto recv_slot = caller_base + c;
            const auto recv_val = slots_[recv_slot];
            const auto name_idx = static_cast<std::size_t>(b & bytecode::K_INDEX_MASK);
            const auto method_name = mod_.names_[name_idx];

            auto&& st = recv_val.to_struct();
            auto&& methods = st.desc_->methods_;
            const auto m_it = std::ranges::find(methods, method_name, &core::method_desc::name_);
            if (m_it == methods.end() || m_it->fn_chunk_idx_ >= mod_.fn_chunks_.size()) [[unlikely]]
              raise_error(sink_, err::no_such_method, loc, st.desc_->name_, method_name);

            auto&& [name, body, _] = mod_.fn_chunks_[m_it->fn_chunk_idx_];
            const auto total_passed = static_cast<std::size_t>(ext);
            if (total_passed == 0) [[unlikely]]
              raise_error(sink_, err::argument_count_mismatch, loc, name, m_it->param_count_, std::size_t{});
            const auto argc = total_passed - 1;
            if (argc != m_it->param_count_) [[unlikely]]
              raise_error(sink_, err::argument_count_mismatch, loc, name, m_it->param_count_, argc);

            const auto new_base = ensure_frame_slots(caller_base, ch.slot_count_, body.slot_count_);
            slots_[new_base] = recv_val;
            for (std::size_t i = 0; i < argc; ++i)
              slots_[new_base + i + 1] = std::move(slots_[caller_base + c + i + 1]);

            ++recursion_depth_;
            frames_.emplace_back(&body, std::size_t{}, new_base, a);
            break;
          }
          case op::ret: {
            auto ret_val = std::move(slot_at(a));
            const auto ret_target_slot = frame.ret_slot_;
            frames_.pop_back();
            if (recursion_depth_ > 0) --recursion_depth_;

            if (!frames_.empty()) {
              auto&& caller = frames_.back();
              if (caller.fn_chunk_ && ret_target_slot >= caller.fn_chunk_->slot_count_) [[unlikely]]
                raise_error(sink_, err::stack_overflow, loc);
              const auto abs_dst = caller.base_slot_ + ret_target_slot;
              if (abs_dst >= slots_.size()) slots_.resize(abs_dst + 1);
              slots_[abs_dst] = std::move(ret_val);
            }
            break;
          }
        }
      } catch (const core::value_error& e) {
        raise_error(sink_, e.code_, loc, e.message_);
      }
    }
  }

  const bytecode::module_entry& mod_;
  core::diagnostic_sink& sink_;

  std::vector<core::value> slots_;
  std::vector<call_frame> frames_;
  std::vector<core::value> builtin_args_buf_;
  std::uint32_t recursion_depth_{};

  static constexpr std::uint32_t MAX_RECURSION_DEPTH{250};
};

}  // namespace

void run(const bytecode::module_entry& mod, core::diagnostic_sink& sink) { vm{mod, sink}.run(); }

}  // namespace cint::runtime::vm
