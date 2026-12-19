// SirenMod - Compact non-activating Win32 popup menu window (no fullscreen overlay).
// Avoids ViceHook 0.3.2's fullscreen 1920x1080 layered overlay window, which triggers
// black screens with VODKA / MFG-Unlocker DLSS Frame Generation.
#pragma once

#include <string>
#include <vector>

namespace sm::popup {

struct Row {
    std::string label;
    std::string value;
    bool selected = false;
};

struct FrameData {
    std::string title;
    std::string subtitle;
    int activeTab = 0;
    std::string tab0Label;
    std::string tab1Label;
    std::vector<Row> rows;
    std::string footer1;
    std::string footer2;
    std::string toast; // optional inline toast inside popup
};

void show(const FrameData& data);
void hide();
void destroy();

}  // namespace sm::popup
