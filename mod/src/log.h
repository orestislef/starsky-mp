#pragma once
#include <string>

namespace shmp {

void logOpen(const std::wstring& path);
void logf(const char* fmt, ...);

} // namespace shmp
