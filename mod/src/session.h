#pragma once
#include <atomic>
#include <cstdint>
#include <mutex>

#include "config.h"
#include "game.h"
#include "net.h"
#include "protocol.h"

namespace shmp {

// owns the connection to the relay server and the table of remote players
class Session {
public:
    Session(const Config& cfg, IGame& game);

    // blocks until stop is set
    void run(const std::atomic<bool>& stop);

    bool connected() const { return connected_.load(); }
    uint32_t logSent() const { return logSent_.load(); } // bytes of the log the server has
    int remoteCount();
    bool remotePos(int id, float out[3]);

private:
    struct Snapshot {
        CarState car;
        uint32_t seq;
        int64_t t; // local receive time, ms
    };
    struct Remote {
        bool active = false;
        char name[kNameLen + 1] = {};
        int snaps = 0;
        Snapshot prev{}, cur{};
        CarState shown{};
        bool hasShown = false;
    };

    void pump(int64_t now);
    void onPacket(const uint8_t* p, int n, int64_t now);
    void tickSend(int64_t now);
    void tickLog(int64_t now);
    void applyRemotes(int64_t now);
    void dropRemote(int id);
    void dropAll();

    Config cfg_;
    IGame& game_;
    NetClient net_;

    std::atomic<bool> connected_{false};
    uint8_t myId_ = 0xFF;
    uint32_t seq_ = 0;
    int64_t lastRx_ = 0;
    int64_t nextHello_ = 0;
    int64_t nextPing_ = 0;
    int64_t nextState_ = 0;
    int64_t nextLog_ = 0;
    std::atomic<uint32_t> logSent_{0};
    int logTries_ = 0;

    std::mutex mu_; // guards remotes_
    Remote remotes_[kMaxPlayers];
};

} // namespace shmp
