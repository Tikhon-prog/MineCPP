#pragma once

// The four game modes and what each one allows. Pure data, no windowing.

#include <string>
#include <string_view>

namespace minecpp {

enum class GameMode { Survival = 0, Creative = 1, Adventure = 2, Spectator = 3 };

struct GameModeRules {
    bool can_break = false;        // remove blocks
    bool can_place = false;        // put blocks down
    bool instant_break = false;    // blocks break at once
    bool invulnerable = false;     // no damage from falls or drowning
    bool can_fly = false;          // double-tap jump to fly
    bool no_clip = false;          // pass through blocks
    bool infinite_blocks = false;  // placing does not use up items, breaking gives none
    bool uses_health = false;      // health bar, fall damage, drowning
    bool shows_hotbar = true;
};

inline GameModeRules rules_for(GameMode mode) {
    GameModeRules r;
    switch (mode) {
        case GameMode::Survival:
            r.can_break = true;
            r.can_place = true;
            r.uses_health = true;
            break;
        case GameMode::Creative:
            r.can_break = true;
            r.can_place = true;
            r.instant_break = true;
            r.invulnerable = true;
            r.can_fly = true;
            r.infinite_blocks = true;
            break;
        case GameMode::Adventure:
            r.uses_health = true;   // no breaking or placing without special items
            break;
        case GameMode::Spectator:
            r.invulnerable = true;
            r.can_fly = true;
            r.no_clip = true;
            r.shows_hotbar = false;
            break;
    }
    return r;
}

inline std::string_view game_mode_name(GameMode mode) {
    switch (mode) {
        case GameMode::Survival: return "survival";
        case GameMode::Creative: return "creative";
        case GameMode::Adventure: return "adventure";
        case GameMode::Spectator: return "spectator";
    }
    return "survival";
}

inline std::string_view game_mode_title(GameMode mode) {
    switch (mode) {
        case GameMode::Survival: return "Survival";
        case GameMode::Creative: return "Creative";
        case GameMode::Adventure: return "Adventure";
        case GameMode::Spectator: return "Spectator";
    }
    return "Survival";
}

// Accepts the full name, the short form used by /gamemode (s, c, a, sp) or the
// number 0..3, in any case.
inline bool parse_game_mode(std::string_view text, GameMode& out) {
    std::string t(text);
    for (char& c : t) {
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    }
    if (t == "survival" || t == "s" || t == "0") { out = GameMode::Survival; return true; }
    if (t == "creative" || t == "c" || t == "1") { out = GameMode::Creative; return true; }
    if (t == "adventure" || t == "a" || t == "2") { out = GameMode::Adventure; return true; }
    if (t == "spectator" || t == "sp" || t == "3") { out = GameMode::Spectator; return true; }
    return false;
}

inline GameMode next_game_mode(GameMode mode) {
    return static_cast<GameMode>((static_cast<int>(mode) + 1) % 4);
}

}  // namespace minecpp
