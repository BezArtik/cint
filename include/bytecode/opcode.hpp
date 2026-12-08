// bytecode/opcode.hpp

#pragma once

#include <array>
#include <cstdint>
#include <string_view>

namespace cint::bytecode {

#define OPCODES(X) \
  X(load_const)    \
  X(move)          \
  X(load_this)     \
  X(load_void)     \
  X(add)           \
  X(sub)           \
  X(mul)           \
  X(div)           \
  X(mod)           \
  X(neg)           \
  X(not_)          \
  X(bit_not)       \
  X(bit_and)       \
  X(bit_or)        \
  X(bit_xor)       \
  X(shl)           \
  X(shr)           \
  X(eq)            \
  X(ne)            \
  X(lt)            \
  X(le)            \
  X(gt)            \
  X(ge)            \
  X(jump)          \
  X(jump_if_false) \
  X(jump_if_true)  \
  X(new_struct)    \
  X(get_field)     \
  X(set_field)     \
  X(call_builtin)  \
  X(call)          \
  X(call_method)   \
  X(ret)

enum class opcode : std::uint8_t {
#define X(name) name,
  OPCODES(X)
#undef X
};

inline constexpr auto opcode_names = std::array{
#define X(name) std::string_view{#name},
    OPCODES(X)
#undef X
};

#undef OPCODES

class instruction {
 public:
  using insr_t = std::uint64_t;

  instruction() noexcept = default;

  instruction(opcode op, std::uint16_t a = 0, std::uint16_t b = 0, std::uint16_t c = 0, std::uint8_t ext = 0) noexcept
      : raw_{static_cast<insr_t>(static_cast<std::uint8_t>(op)) | (static_cast<insr_t>(a) << 8) |
             (static_cast<insr_t>(b) << 24) | (static_cast<insr_t>(c) << 40) | (static_cast<insr_t>(ext) << 56)} {}

  [[nodiscard]] auto op() const noexcept { return static_cast<opcode>(raw_ & 0xFFU); }
  [[nodiscard]] auto a() const noexcept { return static_cast<std::uint16_t>((raw_ >> 8) & 0xFFFFU); }
  [[nodiscard]] auto b() const noexcept { return static_cast<std::uint16_t>((raw_ >> 24) & 0xFFFFU); }
  [[nodiscard]] auto c() const noexcept { return static_cast<std::uint16_t>((raw_ >> 40) & 0xFFFFU); }
  [[nodiscard]] auto ext() const noexcept { return static_cast<std::uint8_t>((raw_ >> 56) & 0xFFU); }

  void set_b(std::uint16_t val) noexcept {
    const auto mask = ~(insr_t{0xFFFFU} << 24);
    raw_ = (raw_ & mask) | (static_cast<insr_t>(val) << 24);
  }

 private:
  insr_t raw_{};
};

}  // namespace cint::bytecode
