// stand in for the game: loads the asi, lets it run with the simulated car, and checks that
// it connects and sees the expected number of remote players moving.
//
// usage: shmp_host <path to starsky_mp.asi> <expected remotes> <timeout seconds>
// exit code 0 on pass.
#include <windows.h>

#include <cmath>
#include <cstdio>
#include <cstdlib>

typedef int (*IntFn)();
typedef int (*PosFn)(int, float*);
typedef void (*VoidFn)();

int wmain(int argc, wchar_t** argv) {
    if (argc < 4) {
        fprintf(stderr, "usage: shmp_host <asi> <expected remotes> <timeout seconds>\n");
        return 2;
    }
    int expected = _wtoi(argv[2]);
    int timeoutMs = _wtoi(argv[3]) * 1000;

    HMODULE mod = LoadLibraryW(argv[1]);
    if (!mod) {
        fprintf(stderr, "cannot load %ls, error %lu\n", argv[1], GetLastError());
        return 2;
    }
    IntFn connected = reinterpret_cast<IntFn>(GetProcAddress(mod, "shmp_connected"));
    IntFn remoteCount = reinterpret_cast<IntFn>(GetProcAddress(mod, "shmp_remote_count"));
    PosFn remotePos = reinterpret_cast<PosFn>(GetProcAddress(mod, "shmp_remote_pos"));
    VoidFn shutdown = reinterpret_cast<VoidFn>(GetProcAddress(mod, "shmp_shutdown"));
    if (!connected || !remoteCount || !remotePos || !shutdown) {
        fprintf(stderr, "asi is missing exports\n");
        return 2;
    }

    const int kMaxPlayers = 8;
    float first[kMaxPlayers][3];
    bool haveFirst[kMaxPlayers] = {};
    bool moved[kMaxPlayers] = {};
    bool pass = false;

    ULONGLONG start = GetTickCount64();
    while (GetTickCount64() - start < static_cast<ULONGLONG>(timeoutMs)) {
        Sleep(50);
        if (!connected()) continue;
        int movedCount = 0;
        for (int id = 0; id < kMaxPlayers; id++) {
            float p[3];
            if (!remotePos(id, p)) continue;
            if (!haveFirst[id]) {
                haveFirst[id] = true;
                first[id][0] = p[0];
                first[id][1] = p[1];
                first[id][2] = p[2];
            }
            float dx = p[0] - first[id][0], dz = p[2] - first[id][2];
            if (std::sqrt(dx * dx + dz * dz) > 1.0f) moved[id] = true;
            if (moved[id]) movedCount++;
        }
        if (remoteCount() == expected && movedCount == expected) {
            pass = true;
            break;
        }
    }

    printf("%s: connected=%d remotes=%d expected=%d\n", pass ? "PASS" : "FAIL", connected(), remoteCount(),
           expected);
    // stay in the room a little so the other hosts can finish their own checks
    if (pass) Sleep(2000);
    shutdown();
    return pass ? 0 : 1;
}
