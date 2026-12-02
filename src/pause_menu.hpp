#pragma once

// The in-game menu (Esc): entries, their labels and what changing them does.
// Pure logic on Settings and GameMode; the renderer applies the effects.

#include "gamemode.hpp"
#include "menu_layout.hpp"
#include "settings.hpp"

#include <array>
#include <string>
#include <string_view>

namespace minecpp {

enum class PauseItem {
    Resume = 0,
    GameModeChoice,
    RenderDistance,
    Fov,
    Sensitivity,
    Vsync,
    Fullscreen,
    Textures,
    Controls,
    SaveAndQuit,
    Count
};

inline constexpr int kPauseItemCount = static_cast<int>(PauseItem::Count);

struct PauseResult {
    bool resume = false;
    bool quit = false;
    bool show_controls = false;
    bool mode_changed = false;
    bool render_distance_changed = false;
    bool vsync_changed = false;
    bool fullscreen_changed = false;
    bool settings_changed = false;   // anything that should be saved
};

inline std::string pause_label(PauseItem item, const Settings& s, GameMode mode) {
    auto on_off = [](bool v) { return std::string(v ? "ON" : "OFF"); };
    switch (item) {
        case PauseItem::Resume: return "Back to game";
        case PauseItem::GameModeChoice: return "Game mode: " + std::string(game_mode_title(mode));
        case PauseItem::RenderDistance: return "Render distance: " + std::to_string(s.render_distance) + " chunks";
        case PauseItem::Fov: return "FOV: " + std::to_string(static_cast<int>(s.fov + 0.5F));
        case PauseItem::Sensitivity: return "Mouse sensitivity: " + std::to_string(static_cast<int>(s.mouse_sensitivity * 100.0F + 0.5F)) + "%";
        case PauseItem::Vsync: return "VSync: " + on_off(s.vsync);
        case PauseItem::Fullscreen: return "Fullscreen: " + on_off(s.fullscreen);
        case PauseItem::Textures: return "Block textures: " + on_off(s.textures) + " (restart)";
        case PauseItem::Controls: return "Controls...";
        case PauseItem::SaveAndQuit: return "Save and quit";
        case PauseItem::Count: break;
    }
    return {};
}

// `direction`: +1 = right arrow, -1 = left arrow or right click (both stop at
// the ends of a range); 0 = Enter, Space or left click (steps up and wraps
// around to the start after the end).
inline PauseResult pause_activate(PauseItem item, int direction, Settings& s, GameMode& mode) {
    PauseResult r;
    const int dir = direction < 0 ? -1 : 1;
    const bool wrap = direction == 0;
    switch (item) {
        case PauseItem::Resume:
            r.resume = true;
            break;
        case PauseItem::GameModeChoice:
            if (dir > 0) {
                mode = next_game_mode(mode);
            } else {
                mode = next_game_mode(next_game_mode(next_game_mode(mode)));   // three steps forward = one back
            }
            r.mode_changed = true;
            r.settings_changed = true;
            break;
        case PauseItem::RenderDistance: {
            int v = s.render_distance + dir;
            if (v > 8) v = wrap ? 2 : 8;
            if (v < 2) v = 2;
            r.render_distance_changed = v != s.render_distance;
            s.render_distance = v;
            r.settings_changed = true;
            break;
        }
        case PauseItem::Fov: {
            float v = s.fov + 5.0F * static_cast<float>(dir);
            if (v > 110.0F) v = wrap ? 30.0F : 110.0F;
            if (v < 30.0F) v = 30.0F;
            s.fov = v;
            r.settings_changed = true;
            break;
        }
        case PauseItem::Sensitivity: {
            float v = s.mouse_sensitivity + 0.01F * static_cast<float>(dir);
            if (v > 1.0F) v = wrap ? 0.01F : 1.0F;
            if (v < 0.01F) v = 0.01F;
            s.mouse_sensitivity = v;
            s.clamp();
            r.settings_changed = true;
            break;
        }
        case PauseItem::Vsync:
            s.vsync = !s.vsync;
            r.vsync_changed = true;
            r.settings_changed = true;
            break;
        case PauseItem::Fullscreen:
            r.fullscreen_changed = true;   // the renderer toggles it and updates the setting
            r.settings_changed = true;
            break;
        case PauseItem::Textures:
            s.textures = !s.textures;
            r.settings_changed = true;
            break;
        case PauseItem::Controls:
            r.show_controls = true;
            break;
        case PauseItem::SaveAndQuit:
            r.quit = true;
            break;
        case PauseItem::Count:
            break;
    }
    return r;
}

struct ControlHelp {
    std::string_view keys;
    std::string_view action;
};

inline constexpr std::array<ControlHelp, 28> kControlHelp{{
    {"W A S D", "Move"},
    {"Space", "Jump / swim up / fly up"},
    {"Space x2", "Toggle flying (creative)"},
    {"Left Shift", "Sneak / fly down"},
    {"Left Ctrl or W x2", "Sprint"},
    {"Mouse", "Look"},
    {"Left click", "Break block (hold)"},
    {"Right click", "Place block"},
    {"Middle click", "Pick block"},
    {"Wheel or 1-9", "Select hotbar slot"},
    {"Q", "Drop one item (Ctrl+Q: stack)"},
    {"E", "Open inventory"},
    {"Esc", "Menu / close screen"},
    {"F1", "Hide HUD"},
    {"F2", "Screenshot"},
    {"F3", "Debug screen"},
    {"F4", "Next game mode"},
    {"F5", "Camera: first / back / front"},
    {"F11", "Fullscreen"},
    {"V", "VSync"},
    {"[ and ]", "FOV"},
    {"- and =", "Mouse sensitivity"},
    {"T or /", "Chat and commands (/help)"},
    {"Right click", "Use item, eat, open table or furnace"},
    {"Survival", "Health, hunger, fall damage, mobs"},
    {"Creative", "Fly, instant break, free blocks"},
    {"Adventure", "No breaking or placing"},
    {"Spectator", "Fly through blocks"},
}};

}  // namespace minecpp
