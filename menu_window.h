// SirenMod - Compact translucent Win32 popup menu window (VODKA 0.8.1 style).
// Runs on a dedicated UI thread off GTA VI's script fiber and avoids ViceHook 0.3.2's
// fullscreen 1920x1080 layered overlay window.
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
    std::string statusBadge; // e.g. "SIREN ON", "READY", "OFF"
    bool statusOn = false;
    int activeTab = 0;
    std::string tab0Label;
    std::string tab1Label;
    std::vector<Row> rows;
    std::string footer1;
    std::string footer2;
    std::string toast; // optional inline toast inside popup
    int opacityPercent = 82; // 40..100
};

void show(const FrameData& data);
void hide();
void destroy();

}  // namespace sm::popup
