// core/builtins/builtins.cpp

#include "core/builtins/builtins.hpp"

#include "core/error/error_codes.hpp"
#include "core/value/value.hpp"

#include <cmath>
#include <iostream>
#include <print>
#include <random>
#include <ranges>
#include <span>
#include <string>
#include <string_view>

namespace cint::core::detail {

namespace {

[[noreturn]] void arg_count_mismatch(std::string_view func, std::size_t expects, std::size_t got) {
  throw value_error{core::error_code::argument_count_mismatch, func, expects, got};
}

}  // namespace

value print(std::span<const value> args) {
  for (auto&& [pos, arg] : std::views::enumerate(args)) {
    if (pos) std::print(" ");
    std::print("{}", arg.to_string());
  }
  std::println();
  return {};
}

value input(std::span<const value>) {
  std::string line;
  std::getline(std::cin, line);
  return line;
}

value sqrt(std::span<const value> args) {
  if (args.size() != 1) [[unlikely]]
    arg_count_mismatch("sqrt", 1, args.size());
  return std::sqrt(args[0].to_double());
}

value sin(std::span<const value> args) {
  if (args.size() != 1) [[unlikely]]
    arg_count_mismatch("sin", 1, args.size());
  return std::sin(args[0].to_double());
}

value exp(std::span<const value> args) {
  if (args.size() != 1) [[unlikely]]
    arg_count_mismatch("exp", 1, args.size());
  return std::exp(args[0].to_double());
}

namespace {

auto& generator() {
  static std::mt19937_64 gen(std::random_device{}());
  return gen;
}

}  // namespace

value srand(std::span<const value> args) {
  if (args.size() != 1) [[unlikely]]
    arg_count_mismatch("srand", 1, args.size());
  generator().seed(args[0].to_int());
  return {};
}

value rand_int(std::span<const value> args) {
  if (args.size() != 2) [[unlikely]]
    arg_count_mismatch("rand_int", 2, args.size());
  std::uniform_int_distribution dist(args[0].to_int(), args[1].to_int());
  return dist(generator());
}

value rand_dbl(std::span<const value> args) {
  if (args.size() != 2) [[unlikely]]
    arg_count_mismatch("rand_dbl", 2, args.size());
  std::uniform_real_distribution dist(args[0].to_double(), args[1].to_double());
  return dist(generator());
}

value abs(std::span<const value> args) {
  if (args.size() != 1) [[unlikely]]
    arg_count_mismatch("abs", 1, args.size());
  return std::abs(args[0].to_int());
}

value gcd(std::span<const value> args) {
  if (args.size() != 2) [[unlikely]]
    arg_count_mismatch("gcd", 2, args.size());
  return std::gcd(args[0].to_int(), args[1].to_int());
}

value to_int(std::span<const value> args) {
  if (args.size() != 1) [[unlikely]]
    arg_count_mismatch("to_int", 1, args.size());
  return args[0].to_int();
}

value to_double(std::span<const value> args) {
  if (args.size() != 1) [[unlikely]]
    arg_count_mismatch("to_double", 1, args.size());
  return args[0].to_double();
}

value to_str(std::span<const value> args) {
  if (args.size() != 1) [[unlikely]]
    arg_count_mismatch("to_str", 1, args.size());
  return args[0].to_string();
}

}  // namespace cint::core::detail
