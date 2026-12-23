// binding to the real game. it reads the player's car, it does not write to the game yet.
//
// what is still missing:
//   1. how the game spawns a car, or how to draw one, so a remote player gets one
//   2. how to move it from outside
//   3. a per frame hook to do both on the game thread
// see starsky_addrs.h for what is known.
#include <windows.h>

#include <cmath>
#include <cstring>

#include "game.h"
#include "log.h"
#include "starsky_addrs.h"

namespace shmp {

namespace {

bool readMem(uintptr_t at, void* out, size_t n) {
    SIZE_T got = 0;
    return ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<const void*>(at), out, n, &got) && got == n;
}

// addresses are only good for the build they were found in
bool knownBuild() {
    const auto* base = reinterpret_cast<const unsigned char*>(GetModuleHandleW(nullptr));
    const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS*>(base + dos->e_lfanew);
    return nt->FileHeader.TimeDateStamp == addr::kBuild && reinterpret_cast<uintptr_t>(base) == addr::kBase;
}

// the rows are the car's right, up and forward in the world
bool toQuat(const float* m, float q[4]) {
    for (int a = 0; a < 3; a++)
        for (int b = a; b < 3; b++) {
            float d = m[a * 4] * m[b * 4] + m[a * 4 + 1] * m[b * 4 + 1] + m[a * 4 + 2] * m[b * 4 + 2];
            if (!(std::fabs(d - (a == b ? 1.0f : 0.0f)) < 0.03f)) return false; // no car here, or nan
        }
    auto e = [m](int row, int col) { return m[col * 4 + row]; };
    float t = e(0, 0) + e(1, 1) + e(2, 2);
    if (t > 0) {
        float s = std::sqrt(t + 1.0f) * 2;
        q[3] = s / 4;
        q[0] = (e(2, 1) - e(1, 2)) / s;
        q[1] = (e(0, 2) - e(2, 0)) / s;
        q[2] = (e(1, 0) - e(0, 1)) / s;
        return true;
    }
    int i = e(1, 1) > e(0, 0) ? 1 : 0;
    if (e(2, 2) > e(i, i)) i = 2;
    int j = (i + 1) % 3, k = (i + 2) % 3;
    float s = std::sqrt(std::fmax(0.0f, e(i, i) - e(j, j) - e(k, k) + 1.0f)) * 2;
    if (s < 1e-4f) return false;
    q[i] = s / 4;
    q[j] = (e(j, i) + e(i, j)) / s;
    q[k] = (e(k, i) + e(i, k)) / s;
    q[3] = (e(k, j) - e(j, k)) / s;
    return true;
}

class StarskyGame : public IGame {
public:
    StarskyGame() : known_(knownBuild()) {
        logf(known_ ? "starsky: known build, reading the player's car. other players are not shown yet"
                    : "starsky: this build of the game is not known, the car is not read");
    }

    const char* name() const override { return "starsky"; }

    bool readLocal(CarState& out) override {
        float m[16];
        if (!known_ || !readMem(addr::kPlayerMatrix, m, sizeof(m)) || !toQuat(m, out.rot)) return false;
        const float* p = m + 12;
        // before a mission the entry is empty or sits at the origin
        if (!(std::fabs(p[0]) < 1e5f && std::fabs(p[1]) < 1e5f && std::fabs(p[2]) < 1e5f)) return false;
        if (std::fabs(p[0]) + std::fabs(p[2]) < 0.01f) return false;
        std::memcpy(out.pos, p, sizeof(out.pos));

        // the speed comes from the way driven, over a tenth of a second so it does not flicker
        ULONGLONG now = GetTickCount64();
        if (now - last_ >= 100) {
            float dt = static_cast<float>(now - last_) / 1000.0f;
            float d = 0;
            for (int i = 0; i < 3; i++) {
                vel_[i] = (p[i] - pos_[i]) / dt;
                d += vel_[i] * vel_[i];
                pos_[i] = p[i];
            }
            if (dt > 1.0f || d > 200.0f * 200.0f) vel_[0] = vel_[1] = vel_[2] = 0; // just placed there
            last_ = now;
        }
        std::memcpy(out.vel, vel_, sizeof(vel_));
        if (now >= nextLog_ && lines_ < 200) {
            nextLog_ = now + 3000;
            lines_++;
            logf("starsky: my car %.1f %.1f %.1f, speed %.1f", p[0], p[1], p[2],
                 std::sqrt(vel_[0] * vel_[0] + vel_[1] * vel_[1] + vel_[2] * vel_[2]));
        }
        return true;
    }

    void applyRemote(uint8_t id, const CarState& car) override {
        ULONGLONG now = GetTickCount64();
        if (id >= kMaxPlayers || now < nextRemote_[id] || lines_ >= 200) return;
        nextRemote_[id] = now + 10000;
        lines_++;
        logf("starsky: player %d is at %.1f %.1f %.1f", id, car.pos[0], car.pos[1], car.pos[2]);
    }

    void removeRemote(uint8_t) override {}

private:
    bool known_;
    float pos_[3] = {}, vel_[3] = {};
    ULONGLONG last_ = 0, nextLog_ = 0, nextRemote_[kMaxPlayers] = {};
    int lines_ = 0;
};

} // namespace

std::unique_ptr<IGame> makeStarskyGame() {
    return std::make_unique<StarskyGame>();
}

} // namespace shmp
