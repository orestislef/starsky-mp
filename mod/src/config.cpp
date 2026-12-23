#include "config.h"

#include <windows.h>

#include <cstdlib>

namespace shmp {

static std::string narrow(const wchar_t* w) {
    int n = WideCharToMultiByte(CP_UTF8, 0, w, -1, nullptr, 0, nullptr, nullptr);
    if (n <= 1) return {};
    std::string s(static_cast<size_t>(n - 1), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w, -1, s.data(), n, nullptr, nullptr);
    return s;
}

static std::string iniString(const std::wstring& ini, const wchar_t* key, const std::string& def) {
    wchar_t buf[256];
    DWORD n = GetPrivateProfileStringW(L"net", key, L"", buf, 256, ini.c_str());
    return n ? narrow(buf) : def;
}

static bool env(const char* key, std::string& out) {
    char buf[256];
    DWORD n = GetEnvironmentVariableA(key, buf, sizeof(buf));
    if (n == 0 || n >= sizeof(buf)) return false;
    out.assign(buf, n);
    return true;
}

static void splitHostPort(const std::string& s, Config& c) {
    size_t colon = s.rfind(':');
    if (colon == std::string::npos) {
        c.host = s;
        return;
    }
    c.host = s.substr(0, colon);
    int port = atoi(s.c_str() + colon + 1);
    if (port > 0 && port < 65536) c.port = port;
}

Config loadConfig(const std::wstring& iniPath) {
    Config c;
    c.host = iniString(iniPath, L"server", c.host);
    int port = static_cast<int>(GetPrivateProfileIntW(L"net", L"port", c.port, iniPath.c_str()));
    if (port > 0 && port < 65536) c.port = port;
    c.room = iniString(iniPath, L"room", c.room);
    c.name = iniString(iniPath, L"name", c.name);

    c.sendLog = GetPrivateProfileIntW(L"net", L"sendlog", 1, iniPath.c_str()) != 0;

    std::string v;
    if (env("SHMP_SERVER", v)) splitHostPort(v, c);
    if (env("SHMP_ROOM", v)) c.room = v;
    if (env("SHMP_NAME", v)) c.name = v;
    if (env("SHMP_JOIN_KEY", v)) c.key = v;
    return c;
}

} // namespace shmp
