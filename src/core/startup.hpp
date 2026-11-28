#pragma once

namespace inex {

void RepairStartupIfEnabled();
[[nodiscard]] bool IsStartupEnabled();
bool SetStartupEnabled(bool enable);

} // namespace inex
