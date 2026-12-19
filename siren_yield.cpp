// SirenMod - Integrated SirenYield (Make Way v1.0) native C++20 port.
#include "siren_yield.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <unordered_map>
#include <vector>

namespace sm::yield {

namespace {

constexpr int kDriverSeat = -1;
constexpr int kArrayMax = 32;
constexpr int kBrakeToStopAction = 27;

struct EntityKey {
    uint64_t a = 0;
    uint64_t b = 0;
    bool operator==(const EntityKey& o) const { return a == o.a && b == o.b; }
};

struct EntityKeyHash {
    size_t operator()(const EntityKey& k) const noexcept {
        uint64_t x = k.a ^ (k.b * 0x9E3779B97F4A7C15ull + 0xBF58476D1CE4E5B9ull);
        x ^= x >> 30;
        x *= 0xBF58476D1CE4E5B9ull;
        x ^= x >> 27;
        return static_cast<size_t>(x);
    }
};

enum class GuardId : int {
    SeatNative = 0,
    DriveStraight = 1,
    DriveWander = 2,
    TempAction = 3,
    IsMission = 4,
    NearbyVehicles = 5,
    Count = 6
};

enum class GuardState : int {
    Untested = 0,
    Ok = 1,
    Broken = 2
};

const char* guardName(GuardId id) {
    switch (id) {
        case GuardId::SeatNative:     return "GET_PED_IN_VEHICLE_SEAT";
        case GuardId::DriveStraight:  return "TASK_VEHICLE_DRIVE_STRAIGHT_TO_POINT";
        case GuardId::DriveWander:    return "TASK_VEHICLE_DRIVE_WANDER";
        case GuardId::TempAction:     return "TASK_VEHICLE_TEMP_ACTION";
        case GuardId::IsMission:      return "IS_ENTITY_A_MISSION_ENTITY";
        case GuardId::NearbyVehicles: return "GET_PED_NEARBY_VEHICLES";
        default:                      return "UNKNOWN";
    }
}

GuardState g_guards[static_cast<int>(GuardId::Count)] = {};

struct SideRecord {
    int dir = 1;
    double at = 0.0;
};

struct ResumeRecord {
    Ped driver{};
    double at = 0.0;
    float speed = 8.0f;
    bool halt = false;
    double t0 = 0.0;
};

Status g_status{};
double g_clock = 0.0;
float g_scanTimer = 0.0f;
float g_rangeAheadM = 30.0f;
std::unordered_map<EntityKey, double, EntityKeyHash> g_lastMoved;
std::unordered_map<EntityKey, SideRecord, EntityKeyHash> g_givenSide;
std::unordered_map<EntityKey, ResumeRecord, EntityKeyHash> g_resume;
std::string g_iniPath;

EntityKey toKey(const Entity& e) { return {e.a, e.b}; }
Entity fromKey(const EntityKey& k) { return {k.a, k.b}; }

void persistGuard(GuardId id, const char* state) {
    if (g_iniPath.empty()) return;
    ini_detail::writeString(g_iniPath.c_str(), "Guard", guardName(id), state);
}

bool markGuardPending(GuardId id) {
    auto& st = g_guards[static_cast<int>(id)];
    if (st == GuardState::Broken) return false;
    if (st == GuardState::Untested) {
        persistGuard(id, "pending");
        logf("[SirenMod] SirenYield: first call of %s", guardName(id));
    }
    return true;
}

void markGuardOk(GuardId id) {
    auto& st = g_guards[static_cast<int>(id)];
    if (st != GuardState::Ok) {
        st = GuardState::Ok;
        persistGuard(id, "ok");
        logf("[SirenMod] SirenYield: %s -> ok", guardName(id));
    }
}

bool isValidEntity(const Entity& e) {
    return e.valid() && invoke<bool>(natives::DOES_ENTITY_EXIST, e);
}

bool isMissionEntity(const Entity& e) {
    if (!markGuardPending(GuardId::IsMission)) return true; // play safe if unavailable
    if (!g_vh.nativeExists(natives::IS_ENTITY_A_MISSION_ENTITY)) {
        g_guards[static_cast<int>(GuardId::IsMission)] = GuardState::Broken;
        persistGuard(GuardId::IsMission, "broken");
        return true;
    }
    bool m = invoke<bool>(natives::IS_ENTITY_A_MISSION_ENTITY, e);
    markGuardOk(GuardId::IsMission);
    return m;
}

Ped getDriver(const Vehicle& veh) {
    Ped none{};
    if (!markGuardPending(GuardId::SeatNative)) return none;
    if (!g_vh.nativeExists(natives::GET_PED_IN_VEHICLE_SEAT)) {
        g_guards[static_cast<int>(GuardId::SeatNative)] = GuardState::Broken;
        persistGuard(GuardId::SeatNative, "broken");
        return none;
    }
    Ped d = invoke<Ped>(natives::GET_PED_IN_VEHICLE_SEAT, veh, kDriverSeat);
    markGuardOk(GuardId::SeatNative);
    if (isValidEntity(d)) return d;
    // Fallback for seat indexing starting at 0 in some builds/vehicles
    d = invoke<Ped>(natives::GET_PED_IN_VEHICLE_SEAT, veh, 0);
    if (isValidEntity(d)) return d;
    return none;
}

// SEH-guarded read of the unrooted script array returned by GET_PED_NEARBY_VEHICLES.
// Layout verified in VISE entity-lifecycle-1.0.2.1.md:
//   +0x08: u32 count
//   +0x10: u32 element size (must be 0x10)
//   +0x28: array of 16-byte Entity handles (up to 32)
int guardedCopyNearbyArray(uint64_t arrayPtr, Entity* out, int maxItems) {
    if (arrayPtr < 0x10000ull || (arrayPtr >> 47) != 0) return -1;
    __try {
        const auto* base = reinterpret_cast<const uint8_t*>(arrayPtr);
        const uint32_t count = *reinterpret_cast<const uint32_t*>(base + 0x08);
        const uint32_t elemSize = *reinterpret_cast<const uint32_t*>(base + 0x10);
        if (elemSize != 0x10u || count > 0xFFFFu) return -2;
        const int n = static_cast<int>(count < static_cast<uint32_t>(maxItems) ? count : static_cast<uint32_t>(maxItems));
        for (int i = 0; i < n; ++i) {
            std::memcpy(&out[i], base + 0x28 + static_cast<size_t>(i) * 0x10, sizeof(Entity));
        }
        return n;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return -1;
    }
}

std::vector<Vehicle> nearbyVehicles(const Ped& ped) {
    std::vector<Vehicle> list;
    if (!markGuardPending(GuardId::NearbyVehicles)) {
        g_status.note = "nearby disabled";
        return list;
    }
    if (!g_vh.nativeExists(natives::GET_PED_NEARBY_VEHICLES)) {
        g_guards[static_cast<int>(GuardId::NearbyVehicles)] = GuardState::Broken;
        persistGuard(GuardId::NearbyVehicles, "broken");
        g_status.note = "nearby native missing";
        return list;
    }
    uint64_t outSlot[2] = {0, 0};
    invoke<void>(natives::GET_PED_NEARBY_VEHICLES, ped, reinterpret_cast<uint64_t>(&outSlot[0]));
    markGuardOk(GuardId::NearbyVehicles);
    if (outSlot[0] == 0) {
        g_status.note = "no array";
        return list;
    }
    Entity raw[kArrayMax] = {};
    const int n = guardedCopyNearbyArray(outSlot[0], raw, kArrayMax);
    if (n < 0) {
        g_status.note = (n == -2) ? "odd array" : "array unreadable";
        return list;
    }
    g_status.note.clear();
    list.reserve(static_cast<size_t>(n));
    for (int i = 0; i < n; ++i) {
        if (isValidEntity(raw[i])) {
            list.push_back(raw[i]);
        }
    }
    return list;
}

void sendWander(const Ped& driver, const Vehicle& veh, float speed, const Config& cfg) {
    if (!markGuardPending(GuardId::DriveWander)) return;
    if (!g_vh.nativeExists(natives::TASK_VEHICLE_DRIVE_WANDER)) {
        g_guards[static_cast<int>(GuardId::DriveWander)] = GuardState::Broken;
        persistGuard(GuardId::DriveWander, "broken");
        return;
    }
    const float sp = speed > cfg.wander_min_mps ? speed : cfg.wander_min_mps;
    invoke<void>(natives::TASK_VEHICLE_DRIVE_WANDER, driver, veh, sp, cfg.wander_flags, false);
    markGuardOk(GuardId::DriveWander);
}

void resumeDrivers(const Config& cfg, bool hasPlayerPos, float px, float py, float fx, float fy) {
    for (auto it = g_resume.begin(); it != g_resume.end(); ) {
        const Vehicle veh = fromKey(it->first);
        const ResumeRecord& r = it->second;
        const bool exists = isValidEntity(veh);
        bool passed = !hasPlayerPos;
        if (hasPlayerPos && exists) {
            Vector3 rc = invoke<Vector3>(natives::GET_ENTITY_COORDS, veh, true);
            const float margin = r.halt ? cfg.cross_passed_m : cfg.passed_m;
            passed = hasPlayerPassed(px, py, fx, fy, rc.x, rc.y, margin);
        }
        if (passed || g_clock >= r.at || !exists) {
            if (exists && isValidEntity(r.driver)) {
                sendWander(r.driver, veh, r.speed, cfg);
            }
            it = g_resume.erase(it);
        } else {
            g_lastMoved[it->first] = g_clock;
            ++it;
        }
    }
}

void refreshCounts() {
    int moved = 0, halted = 0;
    for (const auto& kv : g_resume) {
        if (kv.second.halt) ++halted;
        else ++moved;
    }
    g_status.moved = moved;
    g_status.halted = halted;
}

void makeWay(const Ped& player, const Vehicle& playerVeh, float px, float py, float fx, float fy, const Config& cfg) {
    resumeDrivers(cfg, true, px, py, fx, fy);
    const std::vector<Vehicle> list = nearbyVehicles(player);
    g_status.found = static_cast<int>(list.size());

    int newMoved = 0, newHalted = 0;
    for (const Vehicle& veh : list) {
        if (veh == playerVeh) continue;
        const EntityKey vkey = toKey(veh);
        auto lm = g_lastMoved.find(vkey);
        if (lm != g_lastMoved.end() && (g_clock - lm->second) < cfg.cooldown_s) continue;

        const Vector3 vc = invoke<Vector3>(natives::GET_ENTITY_COORDS, veh, true);
        const Vector3 vf = invoke<Vector3>(natives::GET_ENTITY_FORWARD_VECTOR, veh);
        const TrafficKind kind = classifyTraffic(px, py, fx, fy, vc.x, vc.y, vf.x, vf.y, g_rangeAheadM, cfg);
        if (kind == TrafficKind::None) continue;

        if (isMissionEntity(veh)) continue;
        const Ped driver = getDriver(veh);
        if (!driver.valid() || driver == player) continue;
        if (isMissionEntity(driver)) continue;

        float speed = invoke<float>(natives::GET_ENTITY_SPEED, veh);
        if (!(speed == speed) || speed < 0.0f) speed = 8.0f;

        if (kind == TrafficKind::Cross) {
            if (!markGuardPending(GuardId::TempAction)) continue;
            if (!g_vh.nativeExists(natives::TASK_VEHICLE_TEMP_ACTION)) {
                g_guards[static_cast<int>(GuardId::TempAction)] = GuardState::Broken;
                persistGuard(GuardId::TempAction, "broken");
                continue;
            }
            invoke<void>(natives::TASK_VEHICLE_TEMP_ACTION, driver, veh, kBrakeToStopAction, cfg.cross_stop_max_s * 1000);
            markGuardOk(GuardId::TempAction);
            g_lastMoved[vkey] = g_clock;
            g_resume[vkey] = {driver, g_clock + cfg.cross_stop_max_s, speed, true, g_clock};
            ++newHalted;
        } else {
            if (!markGuardPending(GuardId::DriveStraight)) continue;
            if (!g_vh.nativeExists(natives::TASK_VEHICLE_DRIVE_STRAIGHT_TO_PT)) {
                g_guards[static_cast<int>(GuardId::DriveStraight)] = GuardState::Broken;
                persistGuard(GuardId::DriveStraight, "broken");
                continue;
            }
            const float dx = vc.x - px;
            const float dy = vc.y - py;
            const float side = dx * fy - dy * fx;
            int dir = 1;
            auto gs = g_givenSide.find(vkey);
            if (gs != g_givenSide.end() && (g_clock - gs->second.at) < cfg.side_keep_s) {
                dir = gs->second.dir;
            } else if (kind == TrafficKind::Oncoming) {
                dir = 1; // oncoming keeps to its own right
            } else {
                dir = (cfg.always_right || side > -cfg.in_front_m) ? 1 : -1;
            }
            g_givenSide[vkey] = {dir, g_clock};

            const float factor = (kind == TrafficKind::Oncoming) ? cfg.oncoming_slow_factor : cfg.slow_factor;
            const float minMps = (kind == TrafficKind::Oncoming) ? cfg.oncoming_min_mps : cfg.slow_min_mps;
            float tx = vc.x, ty = vc.y;
            computeYieldTarget(vc.x, vc.y, vf.x, vf.y, speed, dir, cfg, &tx, &ty);
            const Vector3 target{tx, ty, vc.z, 0.0f};
            const float targetSpeed = std::max(speed * factor, minMps);

            invoke<void>(natives::TASK_VEHICLE_DRIVE_STRAIGHT_TO_PT, driver, veh, target, targetSpeed, 2.0f, 0u, false);
            markGuardOk(GuardId::DriveStraight);
            g_lastMoved[vkey] = g_clock;
            g_resume[vkey] = {driver, g_clock + cfg.make_way_max_s, speed, false, g_clock};
            ++newMoved;
        }
    }

    refreshCounts();
    if (cfg.debug_log) {
        logf("[SirenMod] SirenYield: near=%d new=%d/%d active=%d/%d %s",
             g_status.found, newMoved, newHalted, g_status.moved, g_status.halted, g_status.note.c_str());
    }
}

}  // namespace

TrafficKind classifyTraffic(
    float px, float py, float fx, float fy,
    float vx, float vy, float ox, float oy,
    float rangeAheadM, const Config& cfg) {
    const float dx = vx - px;
    const float dy = vy - py;
    const float ahead = dx * fx + dy * fy;
    const float side = dx * fy - dy * fx; // > 0 means right of player's forward vector
    const float dot = ox * fx + oy * fy;
    const float lat = ox * fy - oy * fx;

    if (ahead <= rangeAheadM && ahead >= -cfg.range_behind_m && std::fabs(side) <= cfg.lane_half_width_m) {
        if (dot >= cfg.same_direction_dot) {
            return TrafficKind::SameDir;
        }
        if (cfg.oncoming && dot <= cfg.oncoming_dot && ahead >= 0.0f) {
            return TrafficKind::Oncoming;
        }
    }
    if (cfg.cross_stop &&
        std::fabs(lat) >= cfg.cross_min_lat &&
        ahead >= 0.0f &&
        ahead <= rangeAheadM &&
        std::fabs(side) >= cfg.cross_clear_m &&
        std::fabs(side) <= cfg.cross_side_max_m &&
        (side * lat) < 0.0f) {
        return TrafficKind::Cross;
    }
    return TrafficKind::None;
}

void computeYieldTarget(
    float vx, float vy, float ox, float oy, float speedMps, int dir,
    const Config& cfg, float* outTx, float* outTy) {
    const float len = std::sqrt(ox * ox + oy * oy);
    const float ux = (len > 0.001f) ? (ox / len) : 0.0f;
    const float uy = (len > 0.001f) ? (oy / len) : 1.0f;
    float aheadM = speedMps * cfg.look_ahead_s;
    if (aheadM < cfg.look_ahead_min_m) aheadM = cfg.look_ahead_min_m;
    if (aheadM > cfg.look_ahead_max_m) aheadM = cfg.look_ahead_max_m;
    // Right of (ux, uy) is (uy, -ux).
    *outTx = vx + ux * aheadM + uy * cfg.side_shift_m * static_cast<float>(dir);
    *outTy = vy + uy * aheadM - ux * cfg.side_shift_m * static_cast<float>(dir);
}

bool hasPlayerPassed(float px, float py, float fx, float fy, float rx, float ry, float marginM) {
    return ((rx - px) * fx + (ry - py) * fy) < -marginM;
}

void initGuards(const std::string& iniPath) {
    g_iniPath = iniPath;
    for (int i = 0; i < static_cast<int>(GuardId::Count); ++i) {
        const auto id = static_cast<GuardId>(i);
        std::string s = ini_detail::readString(iniPath.c_str(), "Guard", guardName(id), "untested");
        if (s == "pending") {
            s = "broken";
            persistGuard(id, "broken");
            logf("[SirenMod] SirenYield: %s crashed the game last time; keeping disabled", guardName(id));
        }
        if (s == "ok") g_guards[i] = GuardState::Ok;
        else if (s == "broken") g_guards[i] = GuardState::Broken;
        else g_guards[i] = GuardState::Untested;
    }
}

void update(float dt, const Config& cfg, const std::string& iniPath,
            bool sirenActive, bool pausedInShop,
            const Ped& playerPed, const Vehicle& playerVeh) {
    if (g_iniPath.empty()) g_iniPath = iniPath;
    const float safeDt = (dt < 0.0f) ? 0.0f : (dt > 0.25f ? 0.25f : dt);
    g_clock += safeDt;

    if (!cfg.yield_enabled || !sirenActive || pausedInShop || !playerPed.valid() || !playerVeh.valid()) {
        g_status.active = false;
        if (!g_resume.empty()) {
            resumeDrivers(cfg, false, 0.0f, 0.0f, 0.0f, 0.0f);
        }
        g_status.found = 0;
        refreshCounts();
        return;
    }

    g_status.active = true;
    g_scanTimer -= safeDt;
    if (g_scanTimer > 0.0f) return;
    g_scanTimer = cfg.scan_interval_s;

    const float speed = invoke<float>(natives::GET_ENTITY_SPEED, playerVeh);
    const Vector3 pc = invoke<Vector3>(natives::GET_ENTITY_COORDS, playerVeh, true);
    const Vector3 pf = invoke<Vector3>(natives::GET_ENTITY_FORWARD_VECTOR, playerVeh);
    const float flen = std::sqrt(pf.x * pf.x + pf.y * pf.y);
    if (flen < 0.01f) return;
    const float fx = pf.x / flen;
    const float fy = pf.y / flen;

    if (!(speed == speed) || speed < cfg.min_player_speed_mps) {
        g_status.found = 0;
        resumeDrivers(cfg, true, pc.x, pc.y, fx, fy);
        refreshCounts();
        return;
    }

    float range = speed * cfg.range_time_s;
    if (range < cfg.range_min_m) range = cfg.range_min_m;
    if (range > cfg.range_max_m) range = cfg.range_max_m;
    g_rangeAheadM = range;

    makeWay(playerPed, playerVeh, pc.x, pc.y, fx, fy, cfg);

    // Prune stale cooldown/side entries
    for (auto it = g_lastMoved.begin(); it != g_lastMoved.end(); ) {
        if ((g_clock - it->second) > 30.0) it = g_lastMoved.erase(it);
        else ++it;
    }
    for (auto it = g_givenSide.begin(); it != g_givenSide.end(); ) {
        if ((g_clock - it->second.at) > 30.0) it = g_givenSide.erase(it);
        else ++it;
    }
}

void releaseAll(const Config& cfg) {
    resumeDrivers(cfg, false, 0.0f, 0.0f, 0.0f, 0.0f);
    g_status.active = false;
    g_status.found = 0;
    refreshCounts();
}

Status getStatus() {
    return g_status;
}

}  // namespace sm::yield
