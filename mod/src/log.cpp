#include "log.h"

#include <windows.h>

#include <cstdarg>
#include <cstdio>
#include <mutex>

namespace shmp {

static std::mutex g_mu;
static FILE* g_file = nullptr;

void logOpen(const std::wstring& path) {
    std::lock_guard<std::mutex> lock(g_mu);
    if (g_file) fclose(g_file);
    g_file = _wfsopen(path.c_str(), L"a", _SH_DENYNO);
}

void logf(const char* fmt, ...) {
    std::lock_guard<std::mutex> lock(g_mu);
    if (!g_file) return;
    SYSTEMTIME st;
    GetLocalTime(&st);
    fprintf(g_file, "%02d:%02d:%02d.%03d ", st.wHour, st.wMinute, st.wSecond, st.wMilliseconds);
    va_list ap;
    va_start(ap, fmt);
    vfprintf(g_file, fmt, ap);
    va_end(ap);
    fputc('\n', g_file);
    fflush(g_file);
}

} // namespace shmp
