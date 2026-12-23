#include "session.h"

#include <windows.h>

#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstring>

#include "log.h"

namespace shmp {

namespace {

constexpr int64_t kHelloIntervalMs = 500;
constexpr int64_t kRejectBackoffMs = 5000;
constexpr int64_t kPingIntervalMs = 1000;
constexpr int64_t kStateIntervalMs = 50;  // 20 Hz
constexpr int64_t kServerSilenceMs = 5000;
constexpr int64_t kInterpDelayMs = 100;   // render remotes this far in the past
constexpr int64_t kLogRetryMs = 1000;
constexpr int kLogMaxTries = 10;          // then the server does not want it
constexpr float kMaxExtrapolation = 1.25f;

int64_t nowMs() {
    using namespace std::chrono;
    return duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count();
}

CarState blend(const CarState& a, const CarState& b, float t) {
    CarState o = b;
    for (int i = 0; i < 3; i++) {
        o.pos[i] = a.pos[i] + (b.pos[i] - a.pos[i]) * t;
        o.vel[i] = a.vel[i] + (b.vel[i] - a.vel[i]) * t;
    }
    // nlerp, taking the short way round
    float dot = 0.0f;
    for (int i = 0; i < 4; i++) dot += a.rot[i] * b.rot[i];
    float sign = dot < 0.0f ? -1.0f : 1.0f;
    float len = 0.0f;
    for (int i = 0; i < 4; i++) {
        o.rot[i] = a.rot[i] + (b.rot[i] * sign - a.rot[i]) * t;
        len += o.rot[i] * o.rot[i];
    }
    len = std::sqrt(len);
    if (len > 1e-6f) {
        for (int i = 0; i < 4; i++) o.rot[i] /= len;
    } else {
        std::memcpy(o.rot, b.rot, sizeof(o.rot));
    }
    return o;
}

// zero padded, cut to fit
template <size_t N>
void copyFixed(char (&dst)[N], const std::string& src) {
    std::memset(dst, 0, N);
    std::memcpy(dst, src.data(), src.size() < N ? src.size() : N);
}

} // namespace

Session::Session(const Config& cfg, IGame& game) : cfg_(cfg), game_(game) {}

void Session::run(const std::atomic<bool>& stop) {
    if (!net_.open(cfg_.host, cfg_.port)) return;
    logf("session: server %s:%d room '%s' name '%s' game '%s'", cfg_.host.c_str(), cfg_.port,
         cfg_.room.c_str(), cfg_.name.c_str(), game_.name());

    while (!stop.load()) {
        int64_t now = nowMs();
        pump(now);
        tickSend(now);
        tickLog(now);
        applyRemotes(now);
        Sleep(5);
    }

    if (connected_.load()) {
        MsgBye bye{makeHeader(Bye)};
        net_.send(&bye, sizeof(bye));
    }
    connected_ = false;
    dropAll();
    net_.close();
    logf("session: stopped");
}

void Session::pump(int64_t now) {
    uint8_t buf[512];
    for (int i = 0; i < 64; i++) { // bounded so a flood cannot stall the tick
        int n = net_.recv(buf, sizeof(buf));
        if (n <= 0) break;
        onPacket(buf, n, now);
    }
}

void Session::onPacket(const uint8_t* p, int n, int64_t now) {
    if (n < static_cast<int>(sizeof(Header))) return;
    Header h;
    std::memcpy(&h, p, sizeof(h));
    if (h.magic != kMagic || h.version != kVersion) return;
    lastRx_ = now;

    switch (h.type) {
    case Welcome: {
        if (n != sizeof(MsgWelcome)) return;
        MsgWelcome m;
        std::memcpy(&m, p, sizeof(m));
        if (!connected_.load() || m.playerId != myId_) {
            dropAll();
            myId_ = m.playerId;
            connected_ = true;
            nextPing_ = now;
            nextState_ = now;
            nextLog_ = now;
            logSent_ = 0;
            logTries_ = 0;
            logf("session: connected as player %d", myId_);
        }
        break;
    }
    case Reject: {
        if (n != sizeof(MsgReject)) return;
        MsgReject m;
        std::memcpy(&m, p, sizeof(m));
        logf("session: rejected, reason %d (1 room full, 2 version mismatch, 3 wrong key)", m.reason);
        connected_ = false;
        nextHello_ = now + kRejectBackoffMs;
        break;
    }
    case Join: {
        if (n != sizeof(MsgJoin)) return;
        MsgJoin m;
        std::memcpy(&m, p, sizeof(m));
        if (m.playerId >= kMaxPlayers || m.playerId == myId_) return;
        std::lock_guard<std::mutex> lock(mu_);
        Remote& r = remotes_[m.playerId];
        bool isNew = !r.active;
        r.active = true;
        std::memcpy(r.name, m.name, kNameLen);
        r.name[kNameLen] = 0;
        if (isNew) logf("session: player %d '%s' joined", m.playerId, r.name);
        break;
    }
    case Leave: {
        if (n != sizeof(MsgLeave)) return;
        MsgLeave m;
        std::memcpy(&m, p, sizeof(m));
        if (m.playerId >= kMaxPlayers) return;
        logf("session: player %d left", m.playerId);
        dropRemote(m.playerId);
        break;
    }
    case State: {
        if (n != sizeof(MsgState) || !connected_.load()) return;
        MsgState m;
        std::memcpy(&m, p, sizeof(m));
        if (m.playerId >= kMaxPlayers || m.playerId == myId_) return;
        std::lock_guard<std::mutex> lock(mu_);
        Remote& r = remotes_[m.playerId];
        if (!r.active) { // the Join packet was lost, the roster catches up on the next Hello
            r.active = true;
            std::strcpy(r.name, "?");
        }
        if (r.snaps > 0 && static_cast<int32_t>(m.seq - r.cur.seq) <= 0) return; // old or duplicate
        r.prev = r.cur;
        r.cur = Snapshot{m.car, m.seq, now};
        r.snaps++;
        break;
    }
    case LogAck: {
        if (n != sizeof(MsgLogAck)) return;
        MsgLogAck m;
        std::memcpy(&m, p, sizeof(m));
        if (m.next > logSent_) {
            logSent_ = m.next;
            logTries_ = 0;
            nextLog_ = now;
        }
        break;
    }
    default:
        break; // Pong only needs the lastRx_ update above
    }
}

void Session::tickSend(int64_t now) {
    if (!connected_.load()) {
        if (now >= nextHello_) {
            MsgHello m{};
            m.h = makeHeader(Hello);
            copyFixed(m.key, cfg_.key);
            copyFixed(m.room, cfg_.room);
            copyFixed(m.name, cfg_.name);
            net_.send(&m, sizeof(m));
            nextHello_ = now + kHelloIntervalMs;
        }
        return;
    }

    if (now - lastRx_ > kServerSilenceMs) {
        logf("session: server silent for %lld ms, reconnecting", static_cast<long long>(now - lastRx_));
        connected_ = false;
        dropAll();
        nextHello_ = now;
        return;
    }

    if (now >= nextPing_) {
        MsgPing m{makeHeader(Ping), static_cast<uint32_t>(now)};
        net_.send(&m, sizeof(m));
        nextPing_ = now + kPingIntervalMs;
    }

    if (now >= nextState_) {
        nextState_ = now + kStateIntervalMs;
        MsgState m{};
        if (game_.readLocal(m.car)) {
            m.h = makeHeader(State);
            m.playerId = myId_;
            m.seq = ++seq_;
            m.timeMs = static_cast<uint32_t>(now);
            net_.send(&m, sizeof(m));
        }
    }
}

// one chunk at a time, repeated until the server has it
void Session::tickLog(int64_t now) {
    if (!cfg_.sendLog || !connected_.load() || now < nextLog_ || logTries_ >= kLogMaxTries) return;
    MsgLog m;
    int n = logRead(logSent_, m.data, sizeof(m.data));
    if (n == 0) return;
    m.h = makeHeader(Log);
    m.offset = logSent_;
    net_.send(&m, static_cast<int>(offsetof(MsgLog, data)) + n);
    nextLog_ = now + kLogRetryMs;
    logTries_++;
}

void Session::applyRemotes(int64_t now) {
    // work out the states under the lock, call into the game outside it
    CarState out[kMaxPlayers];
    bool have[kMaxPlayers] = {};
    {
        std::lock_guard<std::mutex> lock(mu_);
        for (int id = 0; id < kMaxPlayers; id++) {
            Remote& r = remotes_[id];
            if (!r.active || r.snaps == 0) continue;
            if (r.snaps == 1 || r.cur.t <= r.prev.t) {
                r.shown = r.cur.car;
            } else {
                float t = static_cast<float>(now - kInterpDelayMs - r.prev.t) /
                          static_cast<float>(r.cur.t - r.prev.t);
                if (t < 0.0f) t = 0.0f;
                if (t > kMaxExtrapolation) t = kMaxExtrapolation;
                r.shown = blend(r.prev.car, r.cur.car, t);
            }
            r.hasShown = true;
            out[id] = r.shown;
            have[id] = true;
        }
    }
    for (int id = 0; id < kMaxPlayers; id++) {
        if (have[id]) game_.applyRemote(static_cast<uint8_t>(id), out[id]);
    }
}

void Session::dropRemote(int id) {
    bool was;
    {
        std::lock_guard<std::mutex> lock(mu_);
        was = remotes_[id].active;
        remotes_[id] = Remote{};
    }
    if (was) game_.removeRemote(static_cast<uint8_t>(id));
}

void Session::dropAll() {
    for (int id = 0; id < kMaxPlayers; id++) dropRemote(id);
}

int Session::remoteCount() {
    std::lock_guard<std::mutex> lock(mu_);
    int n = 0;
    for (const Remote& r : remotes_) n += r.active ? 1 : 0;
    return n;
}

bool Session::remotePos(int id, float out[3]) {
    if (id < 0 || id >= kMaxPlayers) return false;
    std::lock_guard<std::mutex> lock(mu_);
    const Remote& r = remotes_[id];
    if (!r.active || !r.hasShown) return false;
    std::memcpy(out, r.shown.pos, sizeof(r.shown.pos));
    return true;
}

} // namespace shmp
