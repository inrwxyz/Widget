#include "memory_trim.hpp"

#include <windows.h>

namespace inex {

void TrimProcessMemory() noexcept {
    ::SetProcessWorkingSetSizeEx(
        ::GetCurrentProcess(),
        static_cast<SIZE_T>(-1),
        static_cast<SIZE_T>(-1),
        0);
}

} // namespace inex
