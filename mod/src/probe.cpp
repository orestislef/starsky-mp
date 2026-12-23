// finds out where the game keeps its cars, on the pc of someone who has the game.
//
// a car has a rotation matrix with a position next to it, and it moves the way its nose points.
// so: scan the game's own memory for rotation matrices, keep the ones that move, and rank them by how
// well the movement follows one axis. for the best ones log the address, the class (vtable), static
// pointers to them, where a matching velocity sits, and a trace of the path.
//
// everything is read with ReadProcessMemory on our own process, so memory that goes away is an error
// code and not a crash. nothing is written.
#include "probe.h"

#include <windows.h>
#include <mmsystem.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <string>
#include <vector>

#include "log.h"
#include "starsky_addrs.h"

namespace shmp {

namespace {

constexpr int kRounds = 4;
constexpr int kSamples = 80; // 8 seconds at 10 Hz
constexpr int kTraceTicks = 20; // every 2 seconds
constexpr size_t kChunk = 1 << 20;
constexpr size_t kMaxHits = 200000;
constexpr int kSpan = 0x800; // how far around a matrix we look

struct Vec {
    float x, y, z;
};
Vec operator-(Vec a, Vec b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
float dot(Vec a, Vec b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
float len(Vec a) { return std::sqrt(dot(a, a)); }

// where the floats of a matrix sit, counted in floats from its start
struct Layout {
    const char* name;
    int row;    // from one row to the next
    int pos[3];
};
const Layout kLayouts[] = {
    {"4x4", 4, {12, 13, 14}},
    {"3x4", 4, {3, 7, 11}},
    {"3x3+pos", 3, {9, 10, 11}},
    {"pos+3x3", 3, {-3, -2, -1}},
};

struct Hit {
    uintptr_t at;
    uint8_t layout;
    Vec pos;
};

struct Pose {
    Vec row[3];
    Vec pos;
};

struct Track {
    Hit hit;
    std::vector<Pose> poses;
    std::vector<DWORD> times;
    float path = 0, align = 0;
    int axis = 0; // 0-2 rows, 3-5 columns
    int members = 1;
};

uintptr_t g_base, g_end;
char* g_buf; // own allocation, so the scan can skip it
std::vector<std::pair<uintptr_t, uintptr_t>> g_code, g_const; // read only parts of the exe

bool readMem(uintptr_t at, void* out, size_t n) {
    SIZE_T got = 0;
    return ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<const void*>(at), out, n, &got) && got == n;
}

bool inside(const std::vector<std::pair<uintptr_t, uintptr_t>>& v, uintptr_t p) {
    for (const auto& r : v)
        if (p >= r.first && p < r.second) return true;
    return false;
}

bool okPos(Vec p) {
    auto ok = [](float f) { return std::fabs(f) < 1e6f; }; // false for nan too
    return ok(p.x) && ok(p.y) && ok(p.z) && std::fabs(p.x) + std::fabs(p.y) + std::fabs(p.z) > 0.01f;
}

// three unit rows at right angles
bool isRotation(const float* m, int row) {
    Vec r[3];
    for (int i = 0; i < 3; i++) {
        r[i] = {m[i * row], m[i * row + 1], m[i * row + 2]};
        float n = dot(r[i], r[i]);
        if (!(n > 0.98f && n < 1.02f)) return false;
    }
    return std::fabs(dot(r[0], r[1])) < 0.02f && std::fabs(dot(r[0], r[2])) < 0.02f &&
           std::fabs(dot(r[1], r[2])) < 0.02f;
}

bool readPose(const Hit& h, Pose& p) {
    float f[19];
    if (!readMem(h.at - 12, f, sizeof(f))) return false;
    const float* m = f + 3;
    const Layout& l = kLayouts[h.layout];
    if (!isRotation(m, l.row)) return false;
    for (int i = 0; i < 3; i++) p.row[i] = {m[i * l.row], m[i * l.row + 1], m[i * l.row + 2]};
    p.pos = {m[l.pos[0]], m[l.pos[1]], m[l.pos[2]]};
    return okPos(p.pos);
}

// the exe's own data and everything the game allocated, not other dlls and not our buffer
std::vector<std::pair<uintptr_t, uintptr_t>> gameMemory() {
    std::vector<std::pair<uintptr_t, uintptr_t>> out;
    MEMORY_BASIC_INFORMATION mi;
    for (uintptr_t p = 0x10000; VirtualQuery(reinterpret_cast<void*>(p), &mi, sizeof(mi)) == sizeof(mi);) {
        uintptr_t start = reinterpret_cast<uintptr_t>(mi.BaseAddress), end = start + mi.RegionSize;
        const DWORD rw = PAGE_READWRITE | PAGE_WRITECOPY | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY;
        bool ours = reinterpret_cast<uintptr_t>(mi.AllocationBase) == reinterpret_cast<uintptr_t>(g_buf);
        bool exe = start >= g_base && start < g_end;
        if (mi.State == MEM_COMMIT && (mi.Protect & rw) && !(mi.Protect & PAGE_GUARD) && !ours &&
            (exe || mi.Type == MEM_PRIVATE))
            out.push_back({start, end});
        if (end <= p) break;
        p = end;
    }
    return out;
}

std::vector<Hit> scan(size_t& bytes) {
    std::vector<Hit> hits;
    const size_t margin = 64; // a matrix may start at the end of a chunk
    bytes = 0;
    for (const auto& r : gameMemory()) {
        for (uintptr_t at = r.first; at < r.second && hits.size() < kMaxHits; at += kChunk) {
            size_t n = std::min<size_t>(kChunk + margin, r.second - at);
            if (!readMem(at, g_buf, n)) continue;
            bytes += std::min(n, kChunk);
            const float* f = reinterpret_cast<const float*>(g_buf);
            size_t count = n / 4;
            for (size_t i = 3; i + 16 <= count; i++) {
                float n0 = f[i] * f[i] + f[i + 1] * f[i + 1] + f[i + 2] * f[i + 2];
                if (!(n0 > 0.98f && n0 < 1.02f)) continue;
                for (uint8_t l = 0; l < 4; l++) {
                    const Layout& k = kLayouts[l];
                    if (!isRotation(f + i, k.row)) continue;
                    Vec p = {f[i + k.pos[0]], f[i + k.pos[1]], f[i + k.pos[2]]};
                    if (okPos(p)) hits.push_back({at + i * 4, l, p});
                }
            }
            Sleep(1);
        }
    }
    return hits;
}

Vec axisOf(const Pose& p, int a) {
    if (a < 3) return p.row[a];
    auto pick = [a](Vec v) { return a == 3 ? v.x : a == 4 ? v.y : v.z; };
    return {pick(p.row[0]), pick(p.row[1]), pick(p.row[2])};
}

void score(Track& t) {
    float sum[6] = {};
    float weight = 0;
    for (size_t i = 1; i < t.poses.size(); i++) {
        Vec d = t.poses[i].pos - t.poses[i - 1].pos;
        float n = len(d);
        t.path += n;
        weight += n;
        for (int a = 0; a < 6; a++) sum[a] += std::fabs(dot(d, axisOf(t.poses[i], a)));
    }
    if (weight <= 0) return;
    for (int a = 0; a < 6; a++)
        if (sum[a] / weight > t.align) {
            t.align = sum[a] / weight;
            t.axis = a;
        }
}

// parts of one car travel together
bool together(const Track& a, const Track& b) {
    if (a.poses.size() != b.poses.size()) return false;
    float limit = std::max(3.0f, 0.05f * a.path);
    for (size_t i = 0; i < a.poses.size(); i += 8)
        if (len(a.poses[i].pos - b.poses[i].pos) > limit) return false;
    return true;
}

// what the memory around the matrix says about the object it belongs to
void describe(const Track& t, int id, bool dump) {
    const uintptr_t at = t.hit.at;
    std::string line;
    char s[64];

    // a dword that points to a table of code addresses is a vtable, the object starts there
    int found = 0;
    for (int off = 0; off <= kSpan && found < 4; off += 4) {
        uint32_t v = 0, first = 0;
        if (!readMem(at - off, &v, 4)) break;
        if (inside(g_const, v) && readMem(v, &first, 4) && inside(g_code, first)) {
            snprintf(s, sizeof(s), " %08x@-%x", v, off);
            line += s;
            found++;
        }
    }
    logf("probe: car%d vtables%s", id, line.empty() ? " none" : line.c_str());

    // static pointers into the object
    line.clear();
    found = 0;
    for (const auto& r : gameMemory()) {
        if (r.first < g_base || r.first >= g_end) continue;
        for (uintptr_t p = r.first; p < r.second; p += kChunk) {
            size_t n = std::min<size_t>(kChunk, r.second - p);
            if (!readMem(p, g_buf, n)) continue;
            const uint32_t* d = reinterpret_cast<const uint32_t*>(g_buf);
            for (size_t i = 0; i < n / 4 && found < 12; i++)
                if (d[i] <= at && at - d[i] <= kSpan) {
                    snprintf(s, sizeof(s), " [%08x]+%x", static_cast<unsigned>(p + i * 4), static_cast<unsigned>(at - d[i]));
                    line += s;
                    found++;
                }
        }
    }
    logf("probe: car%d static pointers%s", id, line.empty() ? " none" : line.c_str());

    // the velocity must match the measured one at three different moments
    std::vector<int> vel, pos;
    float v2 = 0;
    int good = 0;
    for (int tries = 0; tries < 12 && good < 3; tries++) {
        Pose a{}, b{};
        float mem[kSpan / 2];
        DWORD t0 = timeGetTime();
        if (!readPose(t.hit, a)) continue;
        Sleep(100);
        // in small pieces, the object may sit at the edge of what is allocated
        for (size_t i = 0; i < sizeof(mem) / 4; i += 64)
            if (!readMem(at - kSpan + i * 4, mem + i, 256)) memset(mem + i, 0, 256);
        bool ok = readPose(t.hit, b);
        float dt = static_cast<float>(timeGetTime() - t0) / 1000.0f;
        if (!ok || dt <= 0) continue;
        Vec v = b.pos - a.pos;
        v = {v.x / dt, v.y / dt, v.z / dt};
        if (len(v) < 1.0f) continue;
        v2 = len(v);
        std::vector<int> nv, np;
        for (int i = 0; i + 3 <= kSpan / 2; i++) {
            Vec m = {mem[i], mem[i + 1], mem[i + 2]};
            int off = i * 4 - kSpan;
            // the scale is not known (per second, per frame), so compare the direction
            float lm = len(m);
            if (lm > 1e-3f && lm < 1e5f && dot(m, v) > 0.995f * lm * v2 &&
                (good == 0 || std::find(vel.begin(), vel.end(), off) != vel.end()))
                nv.push_back(off);
            if (len(m - b.pos) < 0.05f * v2 && (good == 0 || std::find(pos.begin(), pos.end(), off) != pos.end()))
                np.push_back(off);
        }
        vel = nv;
        pos = np;
        good++;
    }
    line.clear();
    for (size_t i = 0; i < vel.size() && i < 10; i++) {
        Vec m = {};
        readMem(at + vel[i], &m, sizeof(m));
        snprintf(s, sizeof(s), " %+d(%.3g)", vel[i], len(m));
        line += s;
    }
    logf("probe: car%d speed %.2f, along the velocity in %d checks:%s", id, v2, good, line.c_str());
    line.clear();
    for (size_t i = 0; i < pos.size() && i < 16; i++) {
        snprintf(s, sizeof(s), " %+d", pos[i]);
        line += s;
    }
    logf("probe: car%d position copies%s", id, line.c_str());

    if (!dump) return;
    uint32_t d[8];
    for (int off = -0x100; off < 0x180; off += 32) {
        if (!readMem(at + off, d, sizeof(d))) continue;
        logf("probe: car%d %+05d %08x %08x %08x %08x %08x %08x %08x %08x", id, off, d[0], d[1], d[2], d[3], d[4],
             d[5], d[6], d[7]);
    }
}

// true when it found something that drives
bool lookForCars(int round, int attempt) {
    size_t bytes = 0;
    ULONGLONG t0 = GetTickCount64();
    std::vector<Hit> hits = scan(bytes);
    ULONGLONG scanMs = GetTickCount64() - t0;
    Sleep(700);

    std::vector<Track> tracks;
    for (const Hit& h : hits) {
        Pose p;
        if (readPose(h, p) && len(p.pos - h.pos) > 0.05f) {
            Track t;
            t.hit = h;
            tracks.push_back(t);
            if (tracks.size() >= 5000) break;
        }
    }
    const size_t movers = tracks.size();
    for (int i = 0; i < kSamples && !tracks.empty(); i++) {
        for (Track& t : tracks) {
            Pose p;
            if (!readPose(t.hit, p)) { // mid update, or gone. a repeat keeps the samples lined up
                if (t.poses.empty()) p.pos = t.hit.pos, p.row[0] = {1, 0, 0}, p.row[1] = {0, 1, 0}, p.row[2] = {0, 0, 1};
                else p = t.poses.back();
            }
            t.poses.push_back(p);
        }
        Sleep(100);
    }
    for (Track& t : tracks) score(t);
    tracks.erase(std::remove_if(tracks.begin(), tracks.end(),
                                [](const Track& t) {
                                    float jump = 0;
                                    for (size_t i = 1; i < t.poses.size(); i++)
                                        jump = std::max(jump, len(t.poses[i].pos - t.poses[i - 1].pos));
                                    return t.path < 2.0f || t.align < 0.9f || jump > 0.25f * t.path;
                                }),
                 tracks.end());
    std::sort(tracks.begin(), tracks.end(), [](const Track& a, const Track& b) { return a.align > b.align; });

    std::vector<Track> cars;
    std::vector<std::string> parts;
    for (const Track& t : tracks) {
        size_t i = 0;
        while (i < cars.size() && !together(cars[i], t)) i++;
        if (i == cars.size()) {
            if (cars.size() >= 10) continue;
            cars.push_back(t);
            parts.emplace_back();
        } else {
            if (++cars[i].members <= 9) {
                char s[64];
                snprintf(s, sizeof(s), " %08x(%s %.3f)", static_cast<unsigned>(t.hit.at), kLayouts[t.hit.layout].name,
                         t.align);
                parts[i] += s;
            }
        }
    }
    if (cars.empty()) {
        if (attempt < 8 || attempt % 6 == 0)
            logf("probe: nothing drives yet, %zu MB in %llu ms, %zu matrices, %zu moved", bytes >> 20, scanMs,
                 hits.size(), movers);
        return false;
    }

    logf("probe: round %d, %zu MB in %llu ms, %zu matrices, %zu moved, %zu drive, %zu cars", round, bytes >> 20,
         scanMs, hits.size(), movers, tracks.size(), cars.size());
    for (size_t i = 0; i < cars.size(); i++) {
        const Track& c = cars[i];
        bool exe = c.hit.at >= g_base && c.hit.at < g_end;
        logf("probe: car%zu %08x %s %s align %.3f axis %s%d path %.1f parts %d%s", i, static_cast<unsigned>(c.hit.at),
             exe ? "exe" : "heap", kLayouts[c.hit.layout].name, c.align, c.axis < 3 ? "row" : "col", c.axis % 3,
             c.path, c.members, parts[i].c_str());
    }
    for (size_t i = 0; i < cars.size() && i < 6; i++) describe(cars[i], static_cast<int>(i), i < 3 && round <= 2);

    // the driver stops for a while at the end, the trace shows which car did the same
    for (int k = 0; k < kTraceTicks; k++) {
        std::string line;
        for (size_t i = 0; i < cars.size() && i < 8; i++) {
            Pose p;
            char s[64];
            if (readPose(cars[i].hit, p)) snprintf(s, sizeof(s), " | %.1f %.1f %.1f", p.pos.x, p.pos.y, p.pos.z);
            else snprintf(s, sizeof(s), " | -");
            line += s;
        }
        logf("probe: at%s", line.c_str());
        Sleep(2000);
    }
    return true;
}

void logKnown() {
    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS*>(
        g_base + reinterpret_cast<const IMAGE_DOS_HEADER*>(g_base)->e_lfanew);
    g_end = g_base + nt->OptionalHeader.SizeOfImage;
    const IMAGE_SECTION_HEADER* s = IMAGE_FIRST_SECTION(nt);
    for (int i = 0; i < nt->FileHeader.NumberOfSections; i++) {
        uintptr_t a = g_base + s[i].VirtualAddress;
        logf("probe: section %.8s %08x size %x flags %08lx", reinterpret_cast<const char*>(s[i].Name),
             static_cast<unsigned>(a), static_cast<unsigned>(s[i].Misc.VirtualSize), s[i].Characteristics);
        // some old linkers put constants in with the code, so a code section counts as both
        if (s[i].Characteristics & IMAGE_SCN_MEM_EXECUTE) g_code.push_back({a, a + s[i].Misc.VirtualSize});
        if (!(s[i].Characteristics & IMAGE_SCN_MEM_WRITE)) g_const.push_back({a, a + s[i].Misc.VirtualSize});
    }
    // do the public addresses fit this build? the start of a function is usually 55 8b ec or alike
    const std::pair<const char*, uintptr_t> funcs[] = {{"action", addr::kActionFunc},
                                                       {"siren sound", addr::kStartSirenSound},
                                                       {"siren update", addr::kSirenUpdate},
                                                       {"give weapon", addr::kGiveWeapon},
                                                       {"resource open", addr::kResourceOpen}};
    for (const auto& f : funcs) {
        unsigned char b[8] = {};
        bool ok = readMem(f.second, b, sizeof(b));
        logf("probe: %s %08x %s %02x %02x %02x %02x %02x %02x %02x %02x", f.first, static_cast<unsigned>(f.second),
             ok ? "is" : "unreadable", b[0], b[1], b[2], b[3], b[4], b[5], b[6], b[7]);
    }
}

void logPool() {
    uint32_t d[8];
    for (int off = 0; off < 0x80; off += 32)
        if (readMem(addr::kCarPoolGuess + off, d, sizeof(d)))
            logf("probe: pool guess +%02x %08x %08x %08x %08x %08x %08x %08x %08x", off, d[0], d[1], d[2], d[3], d[4],
                 d[5], d[6], d[7]);
}

DWORD WINAPI probeThread(LPVOID) {
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_LOWEST);
    g_base = reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
    g_buf = static_cast<char*>(VirtualAlloc(nullptr, kChunk + 4096, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE));
    if (!g_buf) return 0;
    logf("probe: started, only reads");
    logKnown();
    Sleep(5000); // let the game start up in peace

    int round = 1;
    for (int attempt = 0; round <= kRounds && attempt < 400; attempt++) {
        if (lookForCars(round, attempt)) {
            if (round == 1) logPool();
            round++;
        } else {
            Sleep(4000);
        }
    }
    logf("probe: done");
    for (int i = 0; i < 3; i++) Beep(880, 250), Sleep(150); // tells the driver it is over
    return 0;
}

} // namespace

void startProbe() {
    HANDLE t = CreateThread(nullptr, 0, probeThread, nullptr, 0, nullptr);
    if (t) CloseHandle(t);
}

} // namespace shmp
