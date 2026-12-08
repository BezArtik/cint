// debug/tokens_dump.cpp

#include "core/token/token.hpp"
#include "debug/dump.hpp"

#include <cstddef>
#include <ostream>
#include <print>

namespace cint::debug {

namespace {

class tokens_dump {
 public:
  explicit tokens_dump(std::ostream& os) : os_{os} {}

  void dump(std::span<const core::token> tokens) const {
    std::print(os_,
               "\n═══════════════════════════════════════════════════════\n"
               "  LEXICAL ANALYSIS\n"
               "═══════════════════════════════════════════════════════\n\n");

    for (auto&& [type, lex, loc] : tokens)
      std::println(os_, "{:<20}{:<25}{}", core::token_type_names[static_cast<std::size_t>(type)], lex, loc);

    std::println(os_);
  }

 private:
  std::ostream& os_;
};

}  // namespace

void dump(std::span<const core::token> tokens, std::ostream& os) { tokens_dump{os}.dump(tokens); }

}  // namespace cint::debug
