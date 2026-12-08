// debug/bytecode_dump.cpp

#include "bytecode/module.hpp"
#include "bytecode/opcode.hpp"
#include "debug/dump.hpp"

#include <cstddef>
#include <format>
#include <ostream>
#include <print>
#include <ranges>
#include <string_view>

namespace cint::debug {

namespace {

class bytecode_dump {
 public:
  explicit bytecode_dump(std::ostream& os) : os_{os} {}

  void dump(const bytecode::module_entry& mod) const {
    std::print(os_,
               "\n═══════════════════════════════════════════════════════\n"
               "  BYTECODE \n"
               "═══════════════════════════════════════════════════════\n");

    dump("<main>", mod.main_);

    for (auto&& [idx, fn] : std::views::enumerate(mod.fn_chunks_)) {
      if (fn.body_.code_.empty()) continue;
      const auto header = std::format("fn[{}] {}", idx, fn.name_);
      dump(header, fn.body_);
    }
  }

 private:
  void dump(std::string_view label, const bytecode::chunk& ch) const {
    std::println(os_, "\n=== {} (slots={}, consts={}) ===", label, ch.slot_count_, ch.constants_.size());

    for (auto&& [idx, val] : std::views::enumerate(ch.constants_))
      std::println(os_, "  const[{:02}] = {}", idx, val.to_string());

    for (auto&& [ins, loc, offset] : std::views::zip(ch.code_, ch.locations_, std::views::iota(0)))
      std::println(os_, "  {:04d}  {:<16} a={} b={} c={} ext={}  {}", offset,
                   bytecode::opcode_names[static_cast<std::size_t>(ins.op())], ins.a(), ins.b(), ins.c(), ins.ext(),
                   loc);
  }

  std::ostream& os_;
};

}  // namespace

void dump(const bytecode::module_entry& mod, std::ostream& os) { bytecode_dump{os}.dump(mod); }

}  // namespace cint::debug
