// core/value/value.hpp

#pragma once
#include "ast/nodes.hpp"
#include "core/error/diagnostic.hpp"
#include "core/error/error_codes.hpp"

#include <cstdint>
#include <memory>
#include <string>
#include <utility>
#include <variant>
#include <vector>

namespace cint::core {

struct value_error : std::exception {
  core::error_code code_;
  std::string message_;

  template <typename... Args>
  value_error(core::error_code c, Args&&... args)
      : code_{c}, message_{core::format_message(c, std::forward<Args>(args)...)} {}

  [[nodiscard]] const char* what() const noexcept override { return message_.c_str(); }
};

class value {
 public:
  using int_t = std::int64_t;
  using double_t = double;
  using bool_t = bool;
  using string_t = std::string;
  struct struct_t {
    const ast::struct_declaration_stmt* node_;
    std::vector<value> fields_;
  };
  using struct_ptr = std::shared_ptr<struct_t>;

  value() = default;
  value(int_t v) noexcept : data_{v} {}
  value(double_t v) noexcept : data_{v} {}
  value(bool_t v) noexcept : data_{v} {}
  value(string_t v) : data_{std::move(v)} {}
  value(struct_t v) : data_{std::make_shared<struct_t>(std::move(v))} {}
  value(struct_ptr p) noexcept : data_{std::move(p)} {}

  [[nodiscard]] int_t to_int() const;
  [[nodiscard]] double_t to_double() const;
  [[nodiscard]] bool_t to_bool() const;
  [[nodiscard]] string_t to_string() const;
  [[nodiscard]] const struct_t& to_struct() const;
  [[nodiscard]] struct_t& to_struct();
  [[nodiscard]] struct_ptr to_struct_ptr() const;

  [[nodiscard]] bool is_int() const noexcept;
  [[nodiscard]] bool is_double() const noexcept;
  [[nodiscard]] bool is_bool() const noexcept;
  [[nodiscard]] bool is_string() const noexcept;
  [[nodiscard]] bool is_struct() const noexcept;
  [[nodiscard]] bool is_void() const noexcept;

  friend bool operator==(const value& a, const value& b) noexcept;
  friend bool operator!=(const value& a, const value& b) noexcept;
  friend bool operator<(const value& a, const value& b);
  friend bool operator<=(const value& a, const value& b);
  friend bool operator>(const value& a, const value& b);
  friend bool operator>=(const value& a, const value& b);

  friend value operator+(const value& a, const value& b);
  friend value operator-(const value& a, const value& b);
  friend value operator*(const value& a, const value& b);
  friend value operator/(const value& a, const value& b);
  friend value operator%(const value& a, const value& b);

  friend value operator-(const value& a);
  friend value operator~(const value& a);
  friend value operator!(const value& a);

  friend value operator&(const value& a, const value& b);
  friend value operator|(const value& a, const value& b);
  friend value operator^(const value& a, const value& b);
  friend value operator<<(const value& a, const value& b);
  friend value operator>>(const value& a, const value& b);

 private:
  using void_t = std::monostate;

  std::variant<void_t, int_t, double_t, bool_t, string_t, struct_ptr> data_;
};

}  // namespace cint::core
