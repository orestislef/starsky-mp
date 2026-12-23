#pragma once
#include <string>

namespace shmp {

void logOpen(const std::wstring& path);
void logf(const char* fmt, ...);
// copies what this run logged from offset on, returns the bytes copied
int logRead(size_t offset, char* buf, int cap);
size_t logSize();

} // namespace shmp
