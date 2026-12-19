// SirenMod - Read-only Windows HID reader for PlayStation DualSense / Edge / DualShock 4 (USB & BT).
// Never writes to the device so VODKA's own rumble, adaptive triggers, and lightbar remain untouched.
#pragma once

#include "vh_api.h"

#include <cstdint>

namespace sm::hidpad {

enum class PadKind : int {
    None = 0,
    DualShock4 = 1,
    DualSense = 2,
};

// Pure report parser (exposed for unit tests).
// Translates raw Sony HID input report bytes into VhPad button bits + thumbsticks.
bool parseSonyReport(PadKind kind, size_t reportSize, const uint8_t* data, size_t len, VhPad* out);

void start();
void stop();
bool getState(VhPad* out);

}  // namespace sm::hidpad
