// runtime/vm.hpp

#pragma once

#include "bytecode/module.hpp"
#include "core/error/diagnostic.hpp"

namespace cint::runtime::vm {

void run(const bytecode::module_entry& mod, core::diagnostic_sink& sink);

}  // namespace cint::runtime::vm
