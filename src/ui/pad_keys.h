#pragma once
#include <cstdint>
#include "imgui.h"

namespace dod3pad {
// Indexed by CELL_PAD_CTRL bit. The launcher always uses physical inputs.
inline constexpr ImGuiKey padKeys[] = {
    ImGuiKey_GamepadBack, ImGuiKey_GamepadL3, ImGuiKey_GamepadR3, ImGuiKey_GamepadStart,
    ImGuiKey_GamepadDpadUp, ImGuiKey_GamepadDpadRight, ImGuiKey_GamepadDpadDown, ImGuiKey_GamepadDpadLeft,
    ImGuiKey_GamepadL2, ImGuiKey_GamepadR2, ImGuiKey_GamepadL1, ImGuiKey_GamepadR1,
    ImGuiKey_GamepadFaceUp, ImGuiKey_GamepadFaceRight, ImGuiKey_GamepadFaceDown, ImGuiKey_GamepadFaceLeft
};
#if defined(_WIN32) || defined(__APPLE__)
extern "C" int cellPad_preview(uint16_t* buttons);

// Win32 only reads XInput. Cocoa leaves Start out. Fill missing keys
// from the same backend that the game uses.
inline void preview(bool focused)
{
    auto& io = ImGui::GetIO();
    static bool live = true;
    uint16_t buttons = 0;
    const int kind = cellPad_preview(&buttons);
    if (!focused) live = false;
    else if (!buttons) live = true;
    static bool connected = false;
    const bool release = connected && !kind;
    connected = kind != 0;
    if (!connected && !release) return;
    const bool native = (io.BackendFlags & ImGuiBackendFlags_HasGamepad) != 0;
    io.BackendFlags |= ImGuiBackendFlags_HasGamepad;
    for (int i = 0; i < 16; ++i) {
#ifdef __APPLE__
        if (native && i != 3) continue;
#else
        if (native) continue;
#endif
        io.AddKeyEvent(padKeys[i], live && (buttons & (1u << i)));
    }
}
#endif
} // namespace dod3pad
