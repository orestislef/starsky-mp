#include "log.h"

#include <windows.h>

#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <mutex>

namespace shmp {

static std::mutex g_mu;
static FILE* g_file = nullptr;
static std::string g_run; // this run's log, kept for sending to the relay
constexpr size_t kMaxRun = 64 * 1024;

void logOpen(const std::wstring& path) {
    std::lock_guard<std::mutex> lock(g_mu);
    if (g_file) fclose(g_file);
    g_file = _wfsopen(path.c_str(), L"a", _SH_DENYNO);
}

void logf(const char* fmt, ...) {
    std::lock_guard<std::mutex> lock(g_mu);
    SYSTEMTIME st;
    GetLocalTime(&st);
    char line[512];
    int n = snprintf(line, sizeof(line), "%02d:%02d:%02d.%03d ", st.wHour, st.wMinute, st.wSecond,
                     st.wMilliseconds);
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(line + n, sizeof(line) - n - 1, fmt, ap); // leaves room for the newline
    va_end(ap);
    strcat(line, "\n");

    if (g_run.size() + strlen(line) <= kMaxRun) g_run += line;
    // the file can be missing when the game folder is not writable, the relay still gets the log
    if (g_file) {
        fputs(line, g_file);
        fflush(g_file);
    }
}

int logRead(size_t offset, char* buf, int cap) {
    std::lock_guard<std::mutex> lock(g_mu);
    if (offset >= g_run.size()) return 0;
    return static_cast<int>(g_run.copy(buf, static_cast<size_t>(cap), offset));
}

size_t logSize() {
    std::lock_guard<std::mutex> lock(g_mu);
    return g_run.size();
}

} // namespace shmp
