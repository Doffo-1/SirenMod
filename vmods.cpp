// SirenMod - Safe GTA VI 1.0.2.1 vehicle mod-component & siren/roof-lightbar installer.
#include "vmods.h"

#include <algorithm>
#include <cstring>

namespace sm::vmods {

namespace {

// Verified GTA VI Xbox Series 1.0.2.1 RVAs (game_scarlett_master.exe)
constexpr uint64_t kEntityResolveRva    = 0x007BA630;
constexpr uint64_t kVehicleResolveRva   = 0x00D35050;
constexpr uint64_t kModCompRva          = 0x04E681D0;
constexpr uint64_t kModCompC1ERva       = 0x04E68150;
constexpr uint64_t kAddPartRva          = 0x03D1E560;
constexpr uint64_t kItemDatabaseBaseRva = 0x0AB83EC0;
constexpr uint64_t kModItemCatalogRva   = 0x0AB83EB8;

const uint8_t kAddPartSig[] = {
    0x41, 0x57, 0x41, 0x56, 0x41, 0x55, 0x41, 0x54,
    0x56, 0x57, 0x55, 0x53, 0x48, 0x81, 0xEC, 0x58,
    0x04, 0x00, 0x00, 0x48, 0x89, 0xCE
};

using ResolveFn = uint64_t(__fastcall*)(const void*);
using CompFn    = uint64_t(__fastcall*)(uint32_t);
using AddPartFn = void(__fastcall*)(uint64_t comp, uint64_t def, uint32_t flag, uint8_t b);

constexpr uint32_t kHashOff = 0x20;
constexpr uint64_t kTagAt8  = 0xFFFFull;
constexpr size_t   kChunk   = 0x10000;
constexpr size_t   kPerFrame = size_t(8) << 20;
constexpr uintptr_t kNear   = uintptr_t(128) << 20;
constexpr size_t   kMaxBlock = size_t(4) << 30;

uint64_t g_base = 0;
int g_buildState = 0; // 0 unchecked, 1 ok, -1 unsupported
int g_addSigState = 0;
uint64_t g_sirenDefs[4] = {};
bool g_catalogScanned = false;
std::vector<RoofLightbarOption> g_roofOptions;

bool pointerLike(uint64_t p) { return p >= 0x10000ull && (p >> 47) == 0; }

// ---- SEH-guarded helpers (no C++ objects with unwindable destructors) ----

bool guardedCopy(void* dst, uintptr_t src, size_t n) {
    if (!pointerLike(src)) return false;
    __try {
        std::memcpy(dst, reinterpret_cast<const void*>(src), n);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool readable(uint64_t p, size_t n) {
    if (p < 0x10000ull || p + n < p) return false;
    MEMORY_BASIC_INFORMATION mi{};
    for (uint64_t q = p & ~0xFFFull; q < p + n; q += 0x1000) {
        if (!VirtualQuery(reinterpret_cast<void*>(q), &mi, sizeof(mi))) return false;
        if (mi.State != MEM_COMMIT) return false;
        if (mi.Protect & (PAGE_GUARD | PAGE_NOACCESS)) return false;
        if (!(mi.Protect & 0xEEu)) return false;
    }
    return true;
}

bool executable(uint64_t rva) {
    if (!g_base) return false;
    MEMORY_BASIC_INFORMATION mi{};
    return VirtualQuery(reinterpret_cast<void*>(g_base + rva), &mi, sizeof(mi)) &&
           mi.State == MEM_COMMIT &&
           (mi.Protect & (PAGE_EXECUTE | PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY));
}

uint64_t guardedResolve(uint64_t rva, uint64_t a, uint64_t b) {
    uint64_t guid[2] = {a, b};
    __try {
        return reinterpret_cast<ResolveFn>(g_base + rva)(guid);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0;
    }
}

uint64_t guardedComp(uint64_t rva, uint32_t ecs) {
    __try {
        return reinterpret_cast<CompFn>(g_base + rva)(ecs);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0;
    }
}

int guardedReadParts(uint64_t comp, uint64_t* defs, uint32_t* hashes, int cap) {
    __try {
        const uint32_t n = *reinterpret_cast<const uint32_t*>(comp + 0x304);
        const uint64_t arr = *reinterpret_cast<const uint64_t*>(comp + 0x308);
        if (n > static_cast<uint32_t>(cap) || (n && !pointerLike(arr))) return -1;
        for (uint32_t i = 0; i < n; ++i) {
            const uint64_t d = reinterpret_cast<const uint64_t*>(arr)[i];
            if (!pointerLike(d)) return -1;
            defs[i] = d;
            hashes[i] = *reinterpret_cast<const uint32_t*>(d + kHashOff);
        }
        return static_cast<int>(n);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return -1;
    }
}

bool guardedFindItems(const uint32_t* hashes, int n, uint64_t* out) {
    __try {
        const uint64_t cat = *reinterpret_cast<const uint64_t*>(g_base + kModItemCatalogRva);
        const uint64_t db = *reinterpret_cast<const uint64_t*>(g_base + kItemDatabaseBaseRva);
        if (!pointerLike(cat) || !pointerLike(db)) return false;
        const uint32_t count = *reinterpret_cast<const uint32_t*>(cat + 0x14);
        const uint64_t offsetsAt = *reinterpret_cast<const uint64_t*>(cat + 0x18);
        if (count == 0 || count > 262144u || !pointerLike(offsetsAt)) return false;
        const auto* offsets = reinterpret_cast<const uint32_t*>(offsetsAt);
        for (uint32_t i = 0; i < count; ++i) {
            const uint32_t off = offsets[i];
            if (!off) continue;
            const auto* e = reinterpret_cast<const uint8_t*>(db + off);
            if (e[0x19] != 1) continue;
            const uint32_t h = *reinterpret_cast<const uint32_t*>(e + kHashOff);
            for (int k = 0; k < n; ++k) {
                if (h == hashes[k] && !out[k]) {
                    out[k] = db + off;
                }
            }
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool guardedCallAddPart(uint64_t compC1E, uint64_t def) {
    __try {
        reinterpret_cast<AddPartFn>(g_base + kAddPartRva)(compC1E, def, 0, 1);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool checkBuild() {
    if (g_buildState != 0) return g_buildState > 0;
    g_buildState = -1;
    if (!g_vh.getGameBase || !g_vh.getGameVersion) return false;
    if (g_vh.getGameVersion() != kGameBuild1021) return false;
    g_base = reinterpret_cast<uint64_t>(g_vh.getGameBase());
    if (!g_base) return false;

    uint32_t pe = 0, stamp = 0, size = 0;
    if (!readable(g_base + 0x3C, 4) || !guardedCopy(&pe, g_base + 0x3C, 4)) return false;
    if (pe < 0x40 || pe > 0x1000) return false;
    if (!guardedCopy(&stamp, g_base + pe + 8, 4)) return false;
    if (!guardedCopy(&size, g_base + pe + 0x18 + 0x38, 4)) return false;
    if (stamp != kGameBuild1021 || size != kImageSize1021) return false;

    const uint64_t req[] = {kEntityResolveRva, kVehicleResolveRva, kModCompRva, kModCompC1ERva};
    for (uint64_t rva : req) {
        if (!executable(rva)) return false;
    }
    g_buildState = 1;
    return true;
}

bool knownType(uint64_t t) {
    return g_base && t >= g_base && t < (g_base + kImageSize1021);
}

bool isValidSirenDef(uint64_t def, uint32_t expectedHash) {
    uint64_t head[2] = {};
    uint32_t hash = 0;
    return def &&
           guardedCopy(head, def, sizeof(head)) &&
           guardedCopy(&hash, def + kHashOff, 4) &&
           knownType(head[0]) &&
           (head[1] & 0xFFFFull) == kTagAt8 &&
           hash == expectedHash;
}

bool haveAllSirenDefs() {
    for (int i = 0; i < 4; ++i) {
        if (!isValidSirenDef(g_sirenDefs[i], kSirenParts[i])) return false;
    }
    return true;
}

bool checkAddPartSig() {
    if (g_addSigState != 0) return g_addSigState > 0;
    uint8_t got[sizeof(kAddPartSig)] = {};
    if (executable(kAddPartRva) && guardedCopy(got, g_base + kAddPartRva, sizeof(got)) &&
        std::memcmp(got, kAddPartSig, sizeof(got)) == 0) {
        g_addSigState = 1;
    } else {
        g_addSigState = -1;
        logf("[SirenMod] vmods: addPart signature mismatch at 0x%llX",
             static_cast<unsigned long long>(kAddPartRva));
    }
    return g_addSigState > 0;
}

bool callAddPart(const Info& info, uint64_t def) {
    if (!checkBuild() || !info.compC1E || !def || !checkAddPartSig()) return false;
    if (!guardedCallAddPart(info.compC1E, def)) {
        g_addSigState = -1;
        logf("[SirenMod] vmods: addPart faulted; disabled for this session");
        return false;
    }
    return true;
}

bool findSirenDefsFromCatalog(const std::vector<Part>& carParts) {
    if (carParts.empty()) return false;
    uint32_t hashes[5] = {kSirenParts[0], kSirenParts[1], kSirenParts[2], kSirenParts[3], carParts.front().hash};
    uint64_t found[5] = {};
    if (!guardedFindItems(hashes, 5, found)) {
        logf("[SirenMod] vmods: item catalog unreadable");
        return false;
    }
    if (found[4] != carParts.front().def) {
        logf("[SirenMod] vmods: catalog probe mismatch (%08X -> %llX vs car %llX), falling back to scan",
             carParts.front().hash,
             static_cast<unsigned long long>(found[4]),
             static_cast<unsigned long long>(carParts.front().def));
        return false;
    }
    for (int i = 0; i < 4; ++i) {
        if (!isValidSirenDef(found[i], kSirenParts[i])) {
            logf("[SirenMod] vmods: siren part %08X missing/invalid in catalog", kSirenParts[i]);
            return false;
        }
    }
    for (int i = 0; i < 4; ++i) {
        g_sirenDefs[i] = found[i];
    }
    return true;
}

int indexOfSirenHash(uint32_t h) {
    for (int i = 0; i < 4; ++i) {
        if (kSirenParts[i] == h) return i;
    }
    return -1;
}

void scanRangeForSirenDefs(uintptr_t lo, uintptr_t hi, std::vector<uint8_t>& buf, size_t& frame, size_t& total) {
    const DWORD kReadable = PAGE_READONLY | PAGE_READWRITE | PAGE_WRITECOPY |
                            PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY;
    const uintptr_t own = reinterpret_cast<uintptr_t>(buf.data());
    uintptr_t at = lo;
    MEMORY_BASIC_INFORMATION mi{};
    while (at < hi && !haveAllSirenDefs() && VirtualQuery(reinterpret_cast<const void*>(at), &mi, sizeof(mi))) {
        const uintptr_t rb = reinterpret_cast<uintptr_t>(mi.BaseAddress);
        const uintptr_t re = std::min<uintptr_t>(rb + mi.RegionSize, hi);
        if (re <= at) break;
        const bool ok = (mi.State == MEM_COMMIT) && (mi.Protect & kReadable) &&
                        !(mi.Protect & (PAGE_GUARD | PAGE_NOACCESS));
        for (uintptr_t p = ok ? (at & ~uintptr_t(15)) : re; p < re; p += kChunk) {
            const size_t len = static_cast<size_t>(std::min<uintptr_t>(kChunk, re - p));
            if (p < own + kChunk && p + len > own) continue; // skip our own buffer
            if (!guardedCopy(buf.data(), p, len)) continue;
            for (size_t o = 0; o + kHashOff + 4 <= len; o += 16) {
                uint32_t hash = 0;
                std::memcpy(&hash, &buf[o + kHashOff], 4);
                const int idx = indexOfSirenHash(hash);
                if (idx < 0) continue;
                uint64_t tag = 0;
                std::memcpy(&tag, &buf[o + 8], 8);
                if ((tag & 0xFFFFull) != kTagAt8) continue;
                uint64_t type = 0;
                std::memcpy(&type, &buf[o], 8);
                if (knownType(type) && !isValidSirenDef(g_sirenDefs[idx], kSirenParts[idx])) {
                    g_sirenDefs[idx] = p + o;
                }
            }
            frame += len;
            total += len;
            if (frame >= kPerFrame) {
                frame = 0;
                g_vh.scriptWait(0);
            }
        }
        at = re;
    }
}

void scanNearCarForSirenDefs(const std::vector<Part>& carParts) {
    if (carParts.empty()) return;
    std::vector<uint8_t> buf(kChunk);
    size_t frame = 0, total = 0;
    uintptr_t lo = UINTPTR_MAX, hi = 0;
    std::vector<std::pair<uintptr_t, uintptr_t>> blocks;

    for (const auto& part : carParts) {
        lo = std::min<uintptr_t>(lo, part.def);
        hi = std::max<uintptr_t>(hi, part.def);
        MEMORY_BASIC_INFORMATION mi{};
        if (blocks.size() >= 4 || !VirtualQuery(reinterpret_cast<const void*>(part.def), &mi, sizeof(mi))) continue;
        const uintptr_t ab = reinterpret_cast<uintptr_t>(mi.AllocationBase);
        bool seen = false;
        for (const auto& b : blocks) seen = seen || (b.first == ab);
        if (!seen) blocks.push_back({ab, ab + kMaxBlock});
    }
    if (hi > 0) {
        scanRangeForSirenDefs(lo > kNear ? lo - kNear : 0x10000, hi + kNear, buf, frame, total);
    }
    for (const auto& b : blocks) {
        if (!haveAllSirenDefs()) {
            scanRangeForSirenDefs(b.first, b.second, buf, frame, total);
        }
    }
    logf("[SirenMod] vmods: fallback scan read %u MB, found=%d",
         static_cast<unsigned>(total >> 20), haveAllSirenDefs() ? 1 : 0);
}

}  // namespace

bool isSupportedBuild() {
    return checkBuild();
}

bool inspect(const Vehicle& veh, Info* out) {
    *out = Info{};
    if (!checkBuild() || !veh.valid()) return false;
    out->entity = guardedResolve(kEntityResolveRva, veh.a, veh.b);
    out->vehicle = guardedResolve(kVehicleResolveRva, veh.a, veh.b);
    const uint64_t at = out->vehicle ? out->vehicle : out->entity;
    uint32_t ecs = 0;
    if (at && guardedCopy(&ecs, at + 0x9C, 4)) out->ecs = ecs;
    if (out->ecs) {
        out->comp = guardedComp(kModCompRva, out->ecs);
        out->compC1E = guardedComp(kModCompC1ERva, out->ecs);
    }
    return true;
}

bool readParts(const Info& info, std::vector<Part>* out) {
    out->clear();
    if (!checkBuild() || !info.compC1E) return false;
    constexpr int kCap = 1024;
    std::vector<uint64_t> defs(kCap);
    std::vector<uint32_t> hashes(kCap);
    const int n = guardedReadParts(info.compC1E, defs.data(), hashes.data(), kCap);
    if (n < 0) return false;
    out->reserve(static_cast<size_t>(n));
    for (int i = 0; i < n; ++i) {
        out->push_back({defs[static_cast<size_t>(i)], hashes[static_cast<size_t>(i)]});
    }
    return true;
}

bool hasNativeSirenParts(const std::vector<Part>& parts, int* countOut) {
    int count = 0;
    bool present[4] = {};
    for (int i = 0; i < 4; ++i) {
        for (const auto& p : parts) {
            if (p.hash == kSirenParts[i]) {
                present[i] = true;
                ++count;
                break;
            }
        }
    }
    if (countOut) *countOut = count;
    // Parts 2, 3, 4 (0xE98F6CA0, 0xECEABCD5, 0x8B99F1D5) are sufficient for the real
    // horn-toggled cop siren while keeping the car radio unlocked (part 1 disables radio).
    return present[1] && present[2] && present[3];
}

bool hasNativeSiren(const Vehicle& veh, int* countOut) {
    if (countOut) *countOut = 0;
    Info info{};
    std::vector<Part> parts;
    if (!inspect(veh, &info) || !info.compC1E || !readParts(info, &parts)) return false;
    return hasNativeSirenParts(parts, countOut);
}

int installNativeSiren(const Vehicle& veh, int* alreadyHad, const char** errOut,
                       bool includePoliceFlagPart) {
    if (alreadyHad) *alreadyHad = 0;
    if (errOut) *errOut = nullptr;
    if (!checkBuild()) {
        if (errOut) *errOut = "Needs GTA VI build 1.0.2.1";
        return -1;
    }

    Info info{};
    std::vector<Part> now;
    if (!inspect(veh, &info) || !info.compC1E || !readParts(info, &now)) {
        if (errOut) *errOut = "Cannot read this vehicle's mod parts";
        return -1;
    }

    if (!haveAllSirenDefs()) {
        bool viaCatalog = findSirenDefsFromCatalog(now);
        if (!viaCatalog) {
            scanNearCarForSirenDefs(now);
        }
        if (!haveAllSirenDefs()) {
            if (errOut) *errOut = "Could not locate game siren part definitions";
            return -1;
        }
        logf("[SirenMod] vmods: siren definitions found (%s)",
             viaCatalog ? "item catalog" : "memory scan");
        // Re-read after potential frame waits during fallback scan.
        if (!inspect(veh, &info) || !info.compC1E || !readParts(info, &now)) {
            if (errOut) *errOut = "Vehicle changed during siren lookup";
            return -1;
        }
    }

    const int startIdx = includePoliceFlagPart ? 0 : 1;
    // In radio-friendly mode, strip part 1 (0x4FD248B1 / slot 0x6E24E5B7) if already fitted
    // so the car radio stays unlocked.
    if (!includePoliceFlagPart) {
        for (const auto& p : now) {
            if (p.hash == kSirenParts[0]) {
                removeModItem(veh, kSirenParts[0]);
                removeModItem(veh, kSirenSlots[0]);
                logf("[SirenMod] vmods: removed radio-blocking part 1 (0x%08X)", kSirenParts[0]);
                break;
            }
        }
    }

    int added = 0;
    int had = 0;
    for (int i = startIdx; i < 4; ++i) {
        bool present = false;
        for (const auto& p : now) {
            if (p.hash == kSirenParts[i]) {
                present = true;
                break;
            }
        }
        if (present) {
            ++had;
            continue;
        }
        if (!callAddPart(info, g_sirenDefs[i])) {
            if (alreadyHad) *alreadyHad = had;
            if (errOut) *errOut = "Game refused a siren part";
            return -1;
        }
        ++added;
    }
    if (alreadyHad) *alreadyHad = had;
    logf("[SirenMod] vmods: installed %s siren (%d added, %d already on)",
         includePoliceFlagPart ? "4-part police" : "3-part radio-friendly", added, had);
    return added;
}

bool hasModPart(const Vehicle& veh, uint32_t hash) {
    if (!veh.valid() || !hash) return false;
    Info info{};
    std::vector<Part> now;
    if (!inspect(veh, &info) || !info.compC1E || !readParts(info, &now)) return false;
    for (const auto& p : now) {
        if (p.hash == hash) return true;
    }
    return false;
}

bool installSingleSirenPart(const Vehicle& veh, int idx, const char** errOut) {
    if (errOut) *errOut = nullptr;
    if (idx < 0 || idx >= 4 || !checkBuild() || !veh.valid()) {
        if (errOut) *errOut = "Invalid siren part index or build";
        return false;
    }
    Info info{};
    std::vector<Part> now;
    if (!inspect(veh, &info) || !info.compC1E || !readParts(info, &now)) {
        if (errOut) *errOut = "Cannot read vehicle mod parts";
        return false;
    }
    if (!haveAllSirenDefs()) {
        bool viaCatalog = findSirenDefsFromCatalog(now);
        if (!viaCatalog) scanNearCarForSirenDefs(now);
        if (!haveAllSirenDefs()) {
            if (errOut) *errOut = "Could not locate siren definitions";
            return false;
        }
        if (!inspect(veh, &info) || !info.compC1E || !readParts(info, &now)) {
            if (errOut) *errOut = "Vehicle changed during lookup";
            return false;
        }
    }
    for (const auto& p : now) {
        if (p.hash == kSirenParts[idx]) return true;
    }
    if (!callAddPart(info, g_sirenDefs[idx])) {
        if (errOut) *errOut = "Game refused siren part";
        return false;
    }
    logf("[SirenMod] vmods: test installed siren part %d (0x%08X)", idx + 1, kSirenParts[idx]);
    return true;
}

bool removeSingleSirenPart(const Vehicle& veh, int idx) {
    if (idx < 0 || idx >= 4 || !veh.valid()) return false;
    if (g_vh.nativeExists(natives::SET_VEHICLE_SIREN)) {
        invoke<void>(natives::SET_VEHICLE_SIREN, veh, false);
    }
    bool ok = removeModItem(veh, kSirenParts[idx]);
    if (removeModItem(veh, kSirenSlots[idx])) ok = true;
    logf("[SirenMod] vmods: test removed siren part %d (0x%08X / slot 0x%08X)",
         idx + 1, kSirenParts[idx], kSirenSlots[idx]);
    return ok;
}

bool removeModItem(const Vehicle& veh, uint32_t hash) {
    if (!veh.valid() || !hash) return false;
    bool ok = false;
    if (g_vh.removeVehiclePart) {
        ok = g_vh.removeVehiclePart(veh, hash) != FALSE;
    }
    if (!ok && g_vh.nativeExists(natives::REMOVE_MOD_ITEM_FROM_VEHICLE)) {
        invoke<void>(natives::REMOVE_MOD_ITEM_FROM_VEHICLE, veh, hash);
        ok = true;
    }
    return ok;
}

bool removeModItemAndSlot(const Vehicle& veh, uint32_t hash) {
    if (!veh.valid() || !hash) return false;
    bool any = removeModItem(veh, hash);
    if (g_vh.nativeExists(natives::GET_VEHICLE_MOD_ITEM_SLOT)) {
        const uint32_t slot = invoke<uint32_t>(natives::GET_VEHICLE_MOD_ITEM_SLOT, hash);
        if (slot != 0 && slot != 0xFFFFFFFFu && slot != hash) {
            logf("[SirenMod] vmods: removing slot 0x%08X (for part 0x%08X)", slot, hash);
            if (removeModItem(veh, slot)) any = true;
        }
    }
    return any;
}

bool isSirenOrLightbarHash(uint32_t hash) {
    if (!hash) return false;
    for (uint32_t h : kSirenParts) {
        if (h == hash) return true;
    }
    static const char* kLightbarNames[] = {
        "cmn_siren_roofbar1_01", "cmn_siren_roofbar1_02", "cmn_siren_roofbar1_02_tinted_rb",
        "cmn_siren_roofbar1_03", "cmn_siren_roofbar1_04", "cmn_siren_roofbar1_05",
        "cmn_siren_roofbar1_06", "cmn_siren_roofbar2_01", "cmn_siren_roofbar2_02",
        "cmn_siren_roofbar2_03", "cmn_siren_roofbar2_04", "cmn_siren_roofbar3_01",
        "cmn_siren_roofbar3_02", "cmn_siren_roof_round_01_am", "cmn_siren_roof_round_02_am",
        "cmn_siren_roof_round_01_rb", "cmn_siren_roof_round_01_bl", "cmn_siren_roof_round_01_rd",
        "cmn_siren_roof_round_02_rd", "cmn_siren_roof_round_02_bl", "cmn_siren_roof_round_02_rb",
        "cmn_siren_roof_round_01_sml_x1", "cmn_siren_roof_round_01_med_x1",
        "cmn_siren_roof_round_02a_am_x1",
    };
    for (const char* name : kLightbarNames) {
        if (joaat(name) == hash) return true;
    }
    return false;
}

int removeNativeSiren(const Vehicle& veh, const std::vector<uint32_t>& extraHashes, const char** errOut) {
    if (errOut) *errOut = nullptr;
    if (!veh.valid()) {
        if (errOut) *errOut = "Invalid vehicle";
        return -1;
    }
    if (g_vh.nativeExists(natives::SET_VEHICLE_SIREN)) {
        invoke<void>(natives::SET_VEHICLE_SIREN, veh, false);
    }
    if (g_vh.nativeExists(natives::SET_VEHICLE_HAS_MUTED_SIRENS)) {
        invoke<void>(natives::SET_VEHICLE_HAS_MUTED_SIRENS, veh, false);
    }
    if (g_vh.nativeExists(natives::SET_VEHICLE_EMERGENCY_SIREN_STATE)) {
        invoke<void>(natives::SET_VEHICLE_EMERGENCY_SIREN_STATE, veh, 0, 0, 0);
    }

    int calls = 0;
    // 1. Remove the 4 core siren parts + their resolved slot hashes.
    for (uint32_t h : kSirenParts) {
        if (removeModItemAndSlot(veh, h)) ++calls;
    }
    // 2. Also remove the 4 verified 1.0.2.1 siren slot hashes directly (fallback for older versions/saves).
    for (uint32_t slot : kSirenSlots) {
        if (removeModItem(veh, slot)) ++calls;
    }
    // 3. Scan the vehicle's live mod parts list to catch any siren/roofbar left over from an older version.
    Info info{};
    std::vector<Part> now;
    if (inspect(veh, &info) && info.compC1E && readParts(info, &now)) {
        for (const auto& p : now) {
            if (isSirenOrLightbarHash(p.hash)) {
                logf("[SirenMod] vmods: removing live siren/lightbar part 0x%08X", p.hash);
                if (removeModItemAndSlot(veh, p.hash)) ++calls;
            }
        }
    }
    // 4. Known slot names & caller-supplied extra hashes (avoid blindly resolving shared slot 0x3B15E7E2).
    removeModItem(veh, joaat("siren"));
    removeModItem(veh, joaat("lights_roof"));
    for (uint32_t h : extraHashes) {
        if (removeModItem(veh, h)) ++calls;
    }

    int remaining = 0;
    hasNativeSiren(veh, &remaining);
    logf("[SirenMod] vmods: removeNativeSiren (%d calls), %d of 4 siren part(s) still present immediately",
         calls, remaining);
    return remaining;
}

int restoreMissingParts(const Vehicle& veh, const std::vector<Part>& snapshot) {
    if (snapshot.empty() || !checkBuild() || !veh.valid()) return 0;
    Info info{};
    std::vector<Part> now;
    if (!inspect(veh, &info) || !info.compC1E || !readParts(info, &now)) return 0;

    int restored = 0;
    for (const auto& orig : snapshot) {
        bool isSiren = false;
        for (uint32_t sh : kSirenParts) if (orig.hash == sh) isSiren = true;
        if (isSiren) continue;
        bool present = false;
        for (const auto& cur : now) if (cur.hash == orig.hash) { present = true; break; }
        if (!present && orig.def && callAddPart(info, orig.def)) {
            ++restored;
            logf("[SirenMod] vmods: restored missing original part 0x%08X (e.g. hood/body)", orig.hash);
        }
    }
    return restored;
}

const std::vector<RoofLightbarOption>& discoverRoofLightbars() {
    if (g_catalogScanned) return g_roofOptions;
    g_catalogScanned = true;

    struct Candidate {
        const char* label;
        const char* name;
        bool amber;
    };
    static const Candidate kCandidates[] = {
        {"Roof Lightbar 1A", "cmn_siren_roofbar1_01", false},
        {"Roof Lightbar 1B", "cmn_siren_roofbar1_02", false},
        {"Roof Lightbar 1C", "cmn_siren_roofbar1_03", false},
        {"Roof Lightbar 1D", "cmn_siren_roofbar1_04", false},
        {"Roof Lightbar 1E", "cmn_siren_roofbar1_05", false},
        {"Roof Lightbar 1F", "cmn_siren_roofbar1_06", false},
        {"Roof Lightbar 2A", "cmn_siren_roofbar2_01", false},
        {"Roof Lightbar 2B", "cmn_siren_roofbar2_02", false},
        {"Roof Lightbar 2C", "cmn_siren_roofbar2_03", false},
        {"Roof Lightbar 2D", "cmn_siren_roofbar2_04", false},
        {"Roof Lightbar 3A", "cmn_siren_roofbar3_01", false},
        {"Roof Lightbar 3B", "cmn_siren_roofbar3_02", false},
        {"Amber Beacon 1",   "cmn_siren_roof_round_01_am", true},
        {"Amber Beacon 2",   "cmn_siren_roof_round_02_am", true},
        {"R/B Beacon",       "cmn_siren_roof_round_01_rb", false},
        {"Blue Beacon",      "cmn_siren_roof_round_01_bl", false},
        {"Red Beacon",       "cmn_siren_roof_round_01_rd", false},
        {"Red Beacon 2",     "cmn_siren_roof_round_02_rd", false},
        {"Blue Beacon 2",    "cmn_siren_roof_round_02_bl", false},
        {"R/B Beacon 2",     "cmn_siren_roof_round_02_rb", false},
    };
    constexpr int kNum = static_cast<int>(sizeof(kCandidates) / sizeof(kCandidates[0]));

    if (!checkBuild()) return g_roofOptions;

    uint32_t hashes[kNum] = {};
    uint64_t defs[kNum] = {};
    for (int i = 0; i < kNum; ++i) {
        hashes[i] = joaat(kCandidates[i].name);
    }
    if (!guardedFindItems(hashes, kNum, defs)) {
        logf("[SirenMod] vmods: roof lightbar catalog scan skipped (unreadable)");
        return g_roofOptions;
    }

    for (int i = 0; i < kNum; ++i) {
        if (!defs[i]) continue;
        uint64_t head = 0;
        uint32_t h = 0;
        if (guardedCopy(&head, defs[i], 8) && knownType(head) &&
            guardedCopy(&h, defs[i] + kHashOff, 4) && h == hashes[i]) {
            RoofLightbarOption opt{};
            opt.label = kCandidates[i].label;
            opt.internal_name = kCandidates[i].name;
            opt.hash = hashes[i];
            opt.def = defs[i];
            opt.is_amber = kCandidates[i].amber;
            opt.available = true;
            g_roofOptions.push_back(opt);
            logf("[SirenMod] vmods: found roof lightbar %s (0x%08X)", opt.internal_name, opt.hash);
        }
    }
    logf("[SirenMod] vmods: %d physical roof lightbar option(s) found in catalog",
         static_cast<int>(g_roofOptions.size()));
    return g_roofOptions;
}

bool installRoofLightbar(const Vehicle& veh, uint32_t hash, uint64_t def, const char** errOut) {
    if (errOut) *errOut = nullptr;
    if (!checkBuild() || !veh.valid()) {
        if (errOut) *errOut = "Unsupported build or invalid vehicle";
        return false;
    }
    Info info{};
    if (!inspect(veh, &info) || !info.compC1E) {
        if (errOut) *errOut = "Cannot read vehicle mod component";
        return false;
    }
    if (def && callAddPart(info, def)) {
        logf("[SirenMod] vmods: fitted roof lightbar 0x%08X via addPart", hash);
        return true;
    }
    if (g_vh.addVehiclePart && g_vh.addVehiclePart(veh, hash)) {
        logf("[SirenMod] vmods: fitted roof lightbar 0x%08X via ViceHook addVehiclePart", hash);
        return true;
    }
    if (g_vh.nativeExists(natives::ADD_MOD_ITEM_TO_VEHICLE)) {
        invoke<void>(natives::ADD_MOD_ITEM_TO_VEHICLE, veh, hash, false);
        logf("[SirenMod] vmods: attempted roof lightbar 0x%08X via native", hash);
        return true;
    }
    if (errOut) *errOut = "Could not apply roof lightbar part";
    return false;
}

}  // namespace sm::vmods
