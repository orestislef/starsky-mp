#include <chrono>
#include <cmath>

#include "game.h"
#include "log.h"

namespace shmp {

namespace {

class SimGame : public IGame {
public:
    explicit SimGame(const std::string& playerName) {
        unsigned h = 2166136261u;
        for (char c : playerName) h = (h ^ static_cast<unsigned char>(c)) * 16777619u;
        phase_ = static_cast<float>(h % 628) / 100.0f;
        radius_ = 20.0f + static_cast<float>(h % 30);
        start_ = std::chrono::steady_clock::now();
    }

    const char* name() const override { return "sim"; }

    bool readLocal(CarState& out) override {
        std::chrono::duration<float> dt = std::chrono::steady_clock::now() - start_;
        const float speed = 0.8f; // rad/s
        float a = phase_ + dt.count() * speed;
        out.pos[0] = radius_ * std::cos(a);
        out.pos[1] = 0.0f;
        out.pos[2] = radius_ * std::sin(a);
        out.vel[0] = -radius_ * speed * std::sin(a);
        out.vel[1] = 0.0f;
        out.vel[2] = radius_ * speed * std::cos(a);
        // yaw only, facing along the direction of travel
        float yaw = -a;
        out.rot[0] = 0.0f;
        out.rot[1] = std::sin(yaw * 0.5f);
        out.rot[2] = 0.0f;
        out.rot[3] = std::cos(yaw * 0.5f);
        out.flags = 0;
        return true;
    }

    void applyRemote(uint8_t id, const CarState& car) override {
        if (id < kMaxPlayers && !seen_[id]) {
            seen_[id] = true;
            logf("sim: remote %d first seen at %.1f %.1f %.1f", id, car.pos[0], car.pos[1], car.pos[2]);
        }
    }

    void removeRemote(uint8_t id) override {
        if (id < kMaxPlayers) seen_[id] = false;
    }

private:
    float phase_ = 0.0f;
    float radius_ = 20.0f;
    std::chrono::steady_clock::time_point start_;
    bool seen_[kMaxPlayers] = {};
};

} // namespace

std::unique_ptr<IGame> makeSimGame(const std::string& playerName) {
    return std::make_unique<SimGame>(playerName);
}

} // namespace shmp
