// binding to the real game. nothing here reads or writes game memory yet.
//
// what has to be found in the exe before this can do anything:
//   1. the local player's car object: position, orientation, velocity
//   2. how the game spawns a car, so a remote player gets one
//   3. how to drive a spawned car from outside (write transform, or feed inputs)
//   4. a per frame hook (d3d8 Present or the game's own update) to run on the game thread
// see starsky_addrs.h for the few addresses already known.
#include "game.h"
#include "log.h"
#include "starsky_addrs.h"

namespace shmp {

namespace {

class StarskyGame : public IGame {
public:
    StarskyGame() {
        logf("starsky: game binding is a stub, local car is not read and remote cars are not spawned");
    }

    const char* name() const override { return "starsky"; }

    bool readLocal(CarState&) override { return false; }

    void applyRemote(uint8_t, const CarState&) override {}

    void removeRemote(uint8_t) override {}
};

} // namespace

std::unique_ptr<IGame> makeStarskyGame() {
    return std::make_unique<StarskyGame>();
}

} // namespace shmp
