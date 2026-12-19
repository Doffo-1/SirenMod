// SirenMod - Integrated SirenYield (Make Way v1.0) native C++20 port.
// Traffic yields to any vehicle with its emergency siren active (native or SirenMod strobe).
#pragma once

#include "config.h"
#include "vh_api.h"

#include <string>

namespace sm::yield {

enum class TrafficKind {
    None = 0,
    SameDir,
    Oncoming,
    Cross,
};

struct Status {
    bool active = false;
    int found = 0;
    int moved = 0;
    int halted = 0;
    std::string note;
};

// Pure geometry classifier (exposed for unit tests).
// (px, py): player position; (fx, fy): player unit forward vector (2D)
// (vx, vy): NPC vehicle position; (ox, oy): NPC forward vector (2D)
TrafficKind classifyTraffic(
    float px, float py, float fx, float fy,
    float vx, float vy, float ox, float oy,
    float rangeAheadM, const Config& cfg);

// Pure yield target point helper (exposed for unit tests).
// Returns target (tx, ty) for an NPC car making way to side `dir` (+1 right, -1 left).
void computeYieldTarget(
    float vx, float vy, float ox, float oy, float speedMps, int dir,
    const Config& cfg, float* outTx, float* outTy);

// Pure check: has the player passed the vehicle by `marginM`?
bool hasPlayerPassed(float px, float py, float fx, float fy, float rx, float ry, float marginM);

// Crash-guard loader/reset.
void initGuards(const std::string& iniPath);

// Tick update (must run on the ViceHook script thread).
void update(float dt, const Config& cfg, const std::string& iniPath,
            bool sirenActive, bool pausedInShop,
            const Ped& playerPed, const Vehicle& playerVeh);

// Releases all currently tasked NPC drivers back to normal traffic.
void releaseAll(const Config& cfg);

Status getStatus();

}  // namespace sm::yield
