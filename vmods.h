// SirenMod - Safe GTA VI 1.0.2.1 vehicle mod-component & siren/roof-lightbar installer.
#pragma once

#include "vh_api.h"

#include <cstdint>
#include <vector>

namespace sm::vmods {

struct Part {
    uint64_t def = 0;
    uint32_t hash = 0;
};

struct Info {
    uint64_t entity = 0;
    uint64_t vehicle = 0;
    uint32_t ecs = 0;
    uint64_t comp = 0;
    uint64_t compC1E = 0;
};

struct RoofLightbarOption {
    const char* label = nullptr;
    const char* internal_name = nullptr;
    uint32_t hash = 0;
    uint64_t def = 0;
    bool is_amber = false;
    bool available = false;
};

// The 4 verified core GTA VI 1.0.2.1 emergency siren mod-item hashes.
// Fitting these via addPart gives any vehicle or bike a real native horn-toggled siren.
constexpr uint32_t kSirenParts[4] = {0x4FD248B1u, 0xE98F6CA0u, 0xECEABCD5u, 0x8B99F1D5u};

// Verified GTA VI 1.0.2.1 slot hashes for kSirenParts (from GET_VEHICLE_MOD_ITEM_SLOT).
constexpr uint32_t kSirenSlots[4] = {0x6E24E5B7u, 0x6BB95519u, 0x2964C66Au, 0xA239AC32u};

bool isSupportedBuild();
bool inspect(const Vehicle& veh, Info* out);
bool readParts(const Info& info, std::vector<Part>* out);
bool hasNativeSirenParts(const std::vector<Part>& parts, int* countOut = nullptr);
bool hasNativeSiren(const Vehicle& veh, int* countOut = nullptr);

// Installs the core native siren parts on ANY vehicle (uses catalog first, memory scan fallback).
// When includePoliceFlagPart is false (default), skips part 1 (0x4FD248B1) which disables the car
// radio, and installs parts 2-4 (real cop siren + SirenYield + working radio!).
// Returns number of parts newly added (0..4), or -1 on error. Sets *alreadyHad to count already fitted.
int installNativeSiren(const Vehicle& veh, int* alreadyHad, const char** errOut,
                       bool includePoliceFlagPart = false);

// Removes the 4 native siren parts (plus slot hashes & any known roofbar hash).
// Returns count of remaining native siren parts (0 = fully removed), or -1 on error.
int removeNativeSiren(const Vehicle& veh, const std::vector<uint32_t>& extraHashes, const char** errOut);

// Restores any original vehicle parts (e.g. hood/bonnet) that disappeared after a mod change.
int restoreMissingParts(const Vehicle& veh, const std::vector<Part>& snapshot);

// Discovers real roof lightbar & beacon mod items present in g_ModItemCatalog.
const std::vector<RoofLightbarOption>& discoverRoofLightbars();

// Installs a specific roof lightbar / beacon mod item onto the vehicle (bypasses kit check).
bool installRoofLightbar(const Vehicle& veh, uint32_t hash, uint64_t def, const char** errOut);

// Installs a single core siren part (idx 0..3) to test which part controls audio vs radio/cop flag.
bool installSingleSirenPart(const Vehicle& veh, int idx, const char** errOut);

// Removes a single core siren part (idx 0..3) and its verified slot hash.
bool removeSingleSirenPart(const Vehicle& veh, int idx);

// Returns true if the given mod-item hash is currently fitted on the vehicle.
bool hasModPart(const Vehicle& veh, uint32_t hash);

// Removes a specific mod item hash from the vehicle.
bool removeModItem(const Vehicle& veh, uint32_t hash);

// Removes a mod item hash AND its resolved slot hash (GET_VEHICLE_MOD_ITEM_SLOT).
bool removeModItemAndSlot(const Vehicle& veh, uint32_t hash);

// Returns true if hash is one of the 4 siren parts or a known cmn_siren_* lightbar/beacon.
bool isSirenOrLightbarHash(uint32_t hash);

}  // namespace sm::vmods
