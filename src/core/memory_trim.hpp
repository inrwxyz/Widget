#pragma once

#include "win_raii.hpp"

namespace inex {

// Trims idle process working set (keeps active code/data tiny in Task Manager RAM column).
void TrimProcessMemory() noexcept;

} // namespace inex
