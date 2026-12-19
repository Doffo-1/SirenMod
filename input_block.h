// SirenMod - Safe Win32 IAT keyboard filter for vodka.exe while the Roof Sirens menu is open.
// Chains cleanly onto existing hooks (such as Kerosene.asi) and uses an auto-expiring deadline
// so arrow/Enter/Backspace/Tab/Esc/F8 keys immediately return to the game when the menu closes.
#pragma once

#include <cstdint>

namespace sm::input_block {

void install();
void remove();
void setMenuBlocking(bool active);
void setMenuKeyVk(int vk);
bool isBlockedKey(int vk);

}  // namespace sm::input_block
