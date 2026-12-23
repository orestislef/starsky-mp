// the only place the netcode touches the game. everything game specific sits behind this.
#pragma once
#include <cstdint>
#include <memory>
#include <string>

#include "protocol.h"

namespace shmp {

struct IGame {
    virtual ~IGame() = default;
    virtual const char* name() const = 0;
    // fills the local player's car. false when there is no car to report (menus, loading).
    virtual bool readLocal(CarState& out) = 0;
    // called every tick with the interpolated state of a remote player
    virtual void applyRemote(uint8_t id, const CarState& car) = 0;
    virtual void removeRemote(uint8_t id) = 0;
};

// the real game, used when the host process is StarskyPC.exe
std::unique_ptr<IGame> makeStarskyGame();
// a fake car driving in circles, used by the test host so the netcode can run without the game
std::unique_ptr<IGame> makeSimGame(const std::string& playerName);

} // namespace shmp
