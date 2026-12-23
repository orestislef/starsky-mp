// starsky_mp.asi: loaded into StarskyPC.exe by an asi loader, or into the test host.
#include <windows.h>

#include <atomic>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>

#include "config.h"
#include "game.h"
#include "log.h"
#ifdef SHMP_PROBE
#include "probe.h"
#include "update.h"
#endif
#include "session.h"

namespace {

HMODULE g_module = nullptr;
HANDLE g_thread = nullptr;
std::atomic<bool> g_stop{false};
std::atomic<shmp::Session*> g_session{nullptr};

std::wstring modulePath(HMODULE m) {
    wchar_t buf[MAX_PATH];
    DWORD n = GetModuleFileNameW(m, buf, MAX_PATH);
    return std::wstring(buf, n);
}

std::wstring dirOf(const std::wstring& path) {
    size_t slash = path.find_last_of(L"\\/");
    return slash == std::wstring::npos ? L"." : path.substr(0, slash);
}

std::wstring baseOf(const std::wstring& path) {
    size_t slash = path.find_last_of(L"\\/");
    return slash == std::wstring::npos ? path : path.substr(slash + 1);
}

// the game shipped in more than one version and addresses differ between them, so note which one this is
void logExeBuild() {
    const auto* base = reinterpret_cast<const unsigned char*>(GetModuleHandleW(nullptr));
    const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS*>(base + dos->e_lfanew);
    shmp::logf("exe build: timestamp %08lx image size %08lx base %p", nt->FileHeader.TimeDateStamp,
               nt->OptionalHeader.SizeOfImage, static_cast<const void*>(base));
}

#ifdef SHMP_PROBE
// the build in the game folder does the update and then goes quiet. what it wrote about that is only in
// the file, so repeat it here where it gets sent.
void logUpdateLines(const std::wstring& path) {
    FILE* f = _wfsopen(path.c_str(), L"r", _SH_DENYNO);
    if (!f) return;
    char line[512];
    std::string lines[4];
    int n = 0;
    while (fgets(line, sizeof(line), f))
        if (const char* u = strstr(line, " update: ")) lines[n++ % 4] = std::string(u + 1, strcspn(u + 1, "\r\n"));
    fclose(f);
    for (int i = n > 4 ? n - 4 : 0; i < n; i++) shmp::logf("earlier %s", lines[i % 4].c_str());
}
#endif

DWORD WINAPI mainThread(LPVOID) {
    std::wstring dir = dirOf(modulePath(g_module));
#ifdef SHMP_PROBE
    // a newer build loaded by the one in the game folder. it keeps its log and ini there too.
    const bool fromUpdate = _wcsicmp(baseOf(modulePath(g_module)).c_str(), L"starsky_mp.asi") != 0;
    if (fromUpdate) dir = dirOf(modulePath(nullptr));
#endif

    wchar_t logOverride[MAX_PATH];
    DWORD n = GetEnvironmentVariableW(L"SHMP_LOG", logOverride, MAX_PATH);
    shmp::logOpen(n > 0 && n < MAX_PATH ? std::wstring(logOverride, n) : dir + L"\\starsky_mp.log");

    shmp::Config cfg = shmp::loadConfig(dir + L"\\starsky_mp.ini");

    std::wstring exe = baseOf(modulePath(nullptr));
    bool realGame = _wcsicmp(exe.c_str(), L"StarskyPC.exe") == 0;
    shmp::logf("starsky_mp loaded into %ls", exe.c_str());
    logExeBuild();
    // the launcher sits in the same folder and may load the mod too. only the game itself plays.
    if (_wcsicmp(exe.c_str(), L"Starsky.exe") == 0) return 0;
#ifdef SHMP_PROBE
    shmp::logf("test build %d", SHMP_DEV_BUILD);
    if (realGame && !fromUpdate && shmp::runNewerBuild()) return 0;
    if (fromUpdate) logUpdateLines(dir + L"\\starsky_mp.log");
#endif
    std::unique_ptr<shmp::IGame> game = realGame ? shmp::makeStarskyGame() : shmp::makeSimGame(cfg.name);

#ifdef SHMP_PROBE
    if (realGame) shmp::startProbe();
#endif

    shmp::Session session(cfg, *game);
    g_session = &session;
    session.run(g_stop);
    g_session = nullptr;
    return 0;
}

} // namespace

// small c api for the test host and for debugging from outside

extern "C" __declspec(dllexport) int shmp_connected() {
    shmp::Session* s = g_session.load();
    return s && s->connected() ? 1 : 0;
}

extern "C" __declspec(dllexport) int shmp_remote_count() {
    shmp::Session* s = g_session.load();
    return s ? s->remoteCount() : 0;
}

extern "C" __declspec(dllexport) int shmp_remote_pos(int id, float* out3) {
    shmp::Session* s = g_session.load();
    return s && out3 && s->remotePos(id, out3) ? 1 : 0;
}

// stops the session thread. call before unloading, never from DllMain.
extern "C" __declspec(dllexport) void shmp_shutdown() {
    g_stop = true;
    if (g_thread) {
        WaitForSingleObject(g_thread, 3000);
        CloseHandle(g_thread);
        g_thread = nullptr;
    }
}

BOOL APIENTRY DllMain(HMODULE module, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        g_module = module;
        // the thread only starts running once the loader lock is released
        g_thread = CreateThread(nullptr, 0, mainThread, nullptr, 0, nullptr);
    }
    return TRUE;
}
