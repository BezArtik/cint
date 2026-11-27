// core/value/value.cpp
#include "core/value/value.hpp"

#include "ast/statement.hpp"
#include "core/utils/overloaded.hpp"
#include "core/value/conversions.hpp"

#include <cmath>
#include <cstddef>
#include <format>
#include <iterator>
#include <limits>
#include <ranges>
#include <string_view>
#include <variant>

namespace cint::core {

namespace {

[[noreturn]] void invalid_conversion() { throw value_error{error_code::invalid_conversion}; }
[[noreturn]] void division_by_zero() { throw value_error{error_code::division_by_zero}; }

template <typename T>
auto from_string(std::string_view text) {
  auto num = to_numbers<T>(text);
  if (!num) invalid_conversion();
  return *num;
}

template <typename Op>
value arith_op(const auto& a, const auto& b, Op&& op) {
  return std::visit(
      overloaded{
          [&](value::int_t l, value::int_t r) -> value { return op(l, r); },
          [&](value::int_t l, value::double_t r) -> value { return op(static_cast<value::double_t>(l), r); },
          [&](value::double_t l, value::int_t r) -> value { return op(l, static_cast<value::double_t>(r)); },
          [&](value::double_t l, value::double_t r) -> value { return op(l, r); },
          [](const auto&, const auto&) -> value { invalid_conversion(); },
      },
      a, b);
}

template <typename BitOp>
value bitwise_op(const auto& a, const auto& b, BitOp&& op) {
  return std::visit(overloaded{
                        [&](value::int_t l, value::int_t r) -> value { return op(l, r); },
                        [](const auto&, const auto&) -> value { invalid_conversion(); },
                    },
                    a, b);
}

auto format_struct(const value::struct_t& s) {
  std::string out;
  out.reserve(s.node_->name_.size() + s.fields_.size() * 16 + 4);
  const auto it = std::back_inserter(out);

  std::format_to(it, "{} (", s.node_->name_);
  for (auto&& [i, name, field_val] :
       std::views::zip(std::views::iota(std::size_t{0}), s.node_->field_names_, s.fields_)) {
    if (i > 0) std::format_to(it, ", ");
    std::format_to(it, "{}: {}", name, field_val.to_string());
  }
  std::format_to(it, ")");
  return out;
}

}  // namespace

value::int_t value::to_int() const {
  if (auto p = std::get_if<value::int_t>(&data_)) return *p;
  return std::visit(overloaded{
                        [](value::double_t v) -> value::int_t {
                          if (!std::isfinite(v) ||
                              v < static_cast<value::double_t>(std::numeric_limits<value::int_t>::min()) ||
                              v > static_cast<value::double_t>(std::numeric_limits<value::int_t>::max())) {
                            invalid_conversion();
                          }
                          return static_cast<value::int_t>(v);
                        },
                        [](value::bool_t v) noexcept -> value::int_t { return static_cast<value::int_t>(v); },
                        [](const value::string_t& s) -> value::int_t { return from_string<value::int_t>(s); },
                        [](const auto&) -> value::int_t { invalid_conversion(); },
                    },
                    data_);
}

value::double_t value::to_double() const {
  if (auto p = std::get_if<value::double_t>(&data_)) return *p;
  return std::visit(overloaded{
                        [](value::int_t v) noexcept -> value::double_t { return static_cast<value::double_t>(v); },
                        [](value::bool_t v) noexcept -> value::double_t { return static_cast<value::double_t>(v); },
                        [](const value::string_t& s) -> value::double_t { return from_string<value::double_t>(s); },
                        [](const auto&) -> value::double_t { invalid_conversion(); },
                    },
                    data_);
}

value::bool_t value::to_bool() const {
  if (auto p = std::get_if<value::bool_t>(&data_)) return *p;
  return std::visit(overloaded{
                        [](value::void_t) noexcept { return false; },
                        [](value::int_t v) noexcept { return v != 0; },
                        [](value::double_t v) noexcept { return v != 0.0; },
                        [](value::bool_t v) noexcept { return v; },
                        [](const value::string_t& s) noexcept { return !s.empty(); },
                        [](const value::struct_ptr& p) noexcept { return static_cast<value::bool_t>(p); },
                    },
                    data_);
}

value::string_t value::to_string() const {
  if (auto p = std::get_if<value::string_t>(&data_)) return *p;
  return std::visit(overloaded{
                        [](value::void_t) { return std::string{"void"}; },
                        [](value::int_t v) { return std::format("{}", v); },
                        [](value::double_t v) { return std::format("{}", v); },
                        [](value::bool_t v) { return std::format("{}", v); },
                        [](const value::string_t& s) { return s; },
                        [](const value::struct_ptr& p) { return p ? format_struct(*p) : std::string{"null"}; },
                    },
                    data_);
}

const value::struct_t& value::to_struct() const {
  auto p = std::get_if<value::struct_ptr>(&data_);
  if (p && *p) return **p;
  invalid_conversion();
}

value::struct_t& value::to_struct() {
  auto p = std::get_if<value::struct_ptr>(&data_);
  if (p && *p) return **p;
  invalid_conversion();
}

value::struct_ptr value::to_struct_ptr() const {
  auto p = std::get_if<value::struct_ptr>(&data_);
  if (p && *p) return *p;
  invalid_conversion();
}

bool value::is_int() const noexcept { return std::holds_alternative<value::int_t>(data_); }
bool value::is_double() const noexcept { return std::holds_alternative<value::double_t>(data_); }
bool value::is_bool() const noexcept { return std::holds_alternative<value::bool_t>(data_); }
bool value::is_string() const noexcept { return std::holds_alternative<value::string_t>(data_); }
bool value::is_struct() const noexcept { return std::holds_alternative<value::struct_ptr>(data_); }
bool value::is_void() const noexcept { return std::holds_alternative<value::void_t>(data_); }

bool operator==(const value& a, const value& b) noexcept {
  return std::visit(overloaded{
                        [](value::int_t l, value::int_t r) noexcept { return l == r; },
                        [](value::double_t l, value::double_t r) noexcept { return l == r; },
                        [](value::int_t l, value::double_t r) noexcept { return static_cast<value::double_t>(l) == r; },
                        [](value::double_t l, value::int_t r) noexcept { return l == static_cast<value::double_t>(r); },
                        [](value::bool_t l, value::bool_t r) noexcept { return l == r; },
                        [](const value::string_t& l, const value::string_t& r) noexcept { return l == r; },
                        [](const value::struct_ptr& l, const value::struct_ptr& r) noexcept { return l == r; },
                        [](value::void_t, value::void_t) noexcept { return true; },
                        [](const auto&, const auto&) noexcept { return false; },
                    },
                    a.data_, b.data_);
}

bool operator<(const value& a, const value& b) {
  return std::visit(overloaded{
                        [](value::int_t l, value::int_t r) noexcept { return l < r; },
                        [](value::double_t l, value::double_t r) noexcept { return l < r; },
                        [](value::int_t l, value::double_t r) noexcept { return static_cast<value::double_t>(l) < r; },
                        [](value::double_t l, value::int_t r) noexcept { return l < static_cast<value::double_t>(r); },
                        [](const value::string_t& l, const value::string_t& r) noexcept { return l < r; },
                        [](const auto&, const auto&) -> bool { invalid_conversion(); },
                    },
                    a.data_, b.data_);
}

bool operator!=(const value& a, const value& b) noexcept { return !(a == b); }
bool operator<=(const value& a, const value& b) { return !(b < a); }
bool operator>(const value& a, const value& b) { return b < a; }
bool operator>=(const value& a, const value& b) { return !(a < b); }

value operator+(const value& a, const value& b) {
  if (a.is_string() && b.is_string()) return std::get<value::string_t>(a.data_) + std::get<value::string_t>(b.data_);
  return arith_op(a.data_, b.data_, [](auto l, auto r) { return l + r; });
}

value operator-(const value& a, const value& b) {
  return arith_op(a.data_, b.data_, [](auto l, auto r) { return l - r; });
}

value operator*(const value& a, const value& b) {
  auto repeat_str = [](const value::string_t& s, value::int_t n) -> value {
    if (n < 0) invalid_conversion();
    const auto count = static_cast<std::size_t>(n);
    auto out = value::string_t{};
    out.reserve(s.size() * count);
    for (std::size_t i = 0; i < count; ++i) out += s;
    return out;
  };

  if (a.is_string() && b.is_int())
    return repeat_str(std::get<value::string_t>(a.data_), std::get<value::int_t>(b.data_));
  if (a.is_int() && b.is_string())
    return repeat_str(std::get<value::string_t>(b.data_), std::get<value::int_t>(a.data_));

  return arith_op(a.data_, b.data_, [](auto l, auto r) { return l * r; });
}

value operator/(const value& a, const value& b) {
  return arith_op(a.data_, b.data_, [](auto l, auto r) {
    if (r == 0) division_by_zero();
    return l / r;
  });
}

value operator%(const value& a, const value& b) {
  return std::visit(overloaded{
                        [](value::int_t l, value::int_t r) -> value {
                          if (r == 0) division_by_zero();
                          return l % r;
                        },
                        [](const auto&, const auto&) -> value { invalid_conversion(); },
                    },
                    a.data_, b.data_);
}

value operator-(const value& a) {
  return std::visit(overloaded{
                        [](value::int_t v) -> value { return -v; },
                        [](value::double_t v) -> value { return -v; },
                        [](const auto&) -> value { invalid_conversion(); },
                    },
                    a.data_);
}

value operator~(const value& a) {
  return std::visit(overloaded{
                        [](value::int_t v) -> value { return ~v; },
                        [](const auto&) -> value { invalid_conversion(); },
                    },
                    a.data_);
}

value operator!(const value& a) { return !a.to_bool(); }

value operator&(const value& a, const value& b) {
  return bitwise_op(a.data_, b.data_, [](auto l, auto r) { return l & r; });
}
value operator|(const value& a, const value& b) {
  return bitwise_op(a.data_, b.data_, [](auto l, auto r) { return l | r; });
}
value operator^(const value& a, const value& b) {
  return bitwise_op(a.data_, b.data_, [](auto l, auto r) { return l ^ r; });
}
value operator<<(const value& a, const value& b) {
  return bitwise_op(a.data_, b.data_, [](auto l, auto r) { return l << r; });
}
value operator>>(const value& a, const value& b) {
  return bitwise_op(a.data_, b.data_, [](auto l, auto r) { return l >> r; });
}

}  // namespace cint::core
