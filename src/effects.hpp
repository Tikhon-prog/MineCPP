#pragma once

// Status effects: absorption, resistance, fire resistance, speed, strength, poison
// and hunger. Pure logic. Numbers follow the game: poison hurts every 25 >> level
// ticks and never kills; hunger adds 0.025 x (level + 1) exhaustion per tick;
// speed is +20 % per level, strength +3 attack damage per level, resistance
// -20 % damage per level, absorption 4 extra health points per level.
// `amplifier` is 0-based (0 = level I).

#include "item_data.hpp"

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

namespace minecpp {

enum class EffectKind { Absorption, Resistance, FireResistance, Speed, Strength, Poison, Hunger };

struct EffectInstance {
    EffectKind kind = EffectKind::Speed;
    int amplifier = 0;
    float seconds = 0.0F;
};

inline std::string effect_name(EffectKind kind) {
    switch (kind) {
        case EffectKind::Absorption: return "Absorption";
        case EffectKind::Resistance: return "Resistance";
        case EffectKind::FireResistance: return "Fire Resistance";
        case EffectKind::Speed: return "Speed";
        case EffectKind::Strength: return "Strength";
        case EffectKind::Poison: return "Poison";
        case EffectKind::Hunger: return "Hunger";
    }
    return "Effect";
}

// "I", "II", ... for amplifier 0, 1, ...; plain digits past X.
inline std::string roman_level(int amplifier) {
    static const char* const kNumerals[] = {"I", "II", "III", "IV", "V", "VI", "VII", "VIII", "IX", "X"};
    return amplifier >= 0 && amplifier < 10 ? kNumerals[amplifier] : std::to_string(amplifier + 1);
}

inline std::string format_effect_time(float seconds) {
    const int total = std::max(0, static_cast<int>(std::ceil(seconds)));
    const int minutes = total / 60;
    const int rest = total % 60;
    return std::to_string(minutes) + ":" + (rest < 10 ? "0" : "") + std::to_string(rest);
}

class StatusEffects {
public:
    struct Tick {
        float poison_damage = 0.0F;      // damage to apply (the caller keeps the player alive)
        float exhaustion = 0.0F;         // hunger effect: add to the hunger bar
        std::vector<EffectKind> expired; // effects that ran out in this step
    };

    // A stronger effect replaces a weaker one; the same strength keeps the longer time;
    // a weaker one is ignored while a stronger one is running.
    void add(EffectKind kind, int amplifier, float seconds) {
        if (seconds <= 0.0F || amplifier < 0) return;
        for (EffectInstance& e : active_) {
            if (e.kind != kind) continue;
            if (amplifier > e.amplifier) {
                e.amplifier = amplifier;
                e.seconds = seconds;
            } else if (amplifier == e.amplifier) {
                e.seconds = std::max(e.seconds, seconds);
            }
            return;
        }
        active_.push_back({kind, amplifier, seconds});
    }

    [[nodiscard]] bool has(EffectKind kind) const { return find(kind) != nullptr; }
    [[nodiscard]] int amplifier(EffectKind kind) const {
        const EffectInstance* e = find(kind);
        return e != nullptr ? e->amplifier : -1;
    }
    [[nodiscard]] float seconds_left(EffectKind kind) const {
        const EffectInstance* e = find(kind);
        return e != nullptr ? e->seconds : 0.0F;
    }
    [[nodiscard]] const std::vector<EffectInstance>& active() const { return active_; }

    void remove(EffectKind kind) {
        active_.erase(std::remove_if(active_.begin(), active_.end(), [kind](const EffectInstance& e) { return e.kind == kind; }),
                      active_.end());
        if (kind == EffectKind::Poison) poison_timer_ = 0.0F;
    }
    void clear() {
        active_.clear();
        poison_timer_ = 0.0F;
    }

    [[nodiscard]] float speed_multiplier() const { return has(EffectKind::Speed) ? 1.0F + 0.2F * static_cast<float>(amplifier(EffectKind::Speed) + 1) : 1.0F; }
    [[nodiscard]] float strength_bonus() const { return has(EffectKind::Strength) ? 3.0F * static_cast<float>(amplifier(EffectKind::Strength) + 1) : 0.0F; }
    // Multiplier on damage taken: 0.8 for Resistance I ... 0 at level V.
    [[nodiscard]] float damage_scale() const {
        return has(EffectKind::Resistance) ? std::max(0.0F, 1.0F - 0.2F * static_cast<float>(amplifier(EffectKind::Resistance) + 1)) : 1.0F;
    }
    // Extra health points the Absorption effect gives (0 without it).
    [[nodiscard]] float absorption_points() const { return has(EffectKind::Absorption) ? 4.0F * static_cast<float>(amplifier(EffectKind::Absorption) + 1) : 0.0F; }
    [[nodiscard]] bool fire_immune() const { return has(EffectKind::FireResistance); }

    Tick tick(float dt) {
        Tick result;
        if (dt <= 0.0F) return result;
        if (const EffectInstance* poison = find(EffectKind::Poison)) {
            const float interval = std::max(0.05F, 1.25F / static_cast<float>(1 << std::min(poison->amplifier, 5)));
            const float active = std::min(dt, poison->seconds);
            poison_timer_ += active;
            while (poison_timer_ >= interval) {
                poison_timer_ -= interval;
                result.poison_damage += 1.0F;
            }
        }
        if (const EffectInstance* hunger = find(EffectKind::Hunger)) {
            result.exhaustion = 0.5F * static_cast<float>(hunger->amplifier + 1) * std::min(dt, hunger->seconds);
        }
        for (EffectInstance& e : active_) e.seconds -= dt;
        for (const EffectInstance& e : active_) {
            if (e.seconds <= 0.0F) result.expired.push_back(e.kind);
        }
        active_.erase(std::remove_if(active_.begin(), active_.end(), [](const EffectInstance& e) { return e.seconds <= 0.0F; }),
                      active_.end());
        if (!has(EffectKind::Poison)) poison_timer_ = 0.0F;
        return result;
    }

private:
    [[nodiscard]] const EffectInstance* find(EffectKind kind) const {
        for (const EffectInstance& e : active_) {
            if (e.kind == kind) return &e;
        }
        return nullptr;
    }

    std::vector<EffectInstance> active_;
    float poison_timer_ = 0.0F;
};

// What eating an item adds. `roll` is a random number in [0, 1) for the chancy foods.
inline std::vector<EffectInstance> food_effects(const ItemInfo& item, float roll) {
    std::vector<EffectInstance> effects;
    if (item.key == "golden_apple") {
        effects.push_back({EffectKind::Absorption, 0, 120.0F});
    } else if (item.key == "enchanted_golden_apple") {
        effects.push_back({EffectKind::Absorption, 3, 120.0F});
        effects.push_back({EffectKind::Resistance, 0, 300.0F});
        effects.push_back({EffectKind::FireResistance, 0, 300.0F});
    } else if (item.key == "rotten_flesh") {
        if (roll < 0.8F) effects.push_back({EffectKind::Hunger, 0, 30.0F});
    } else if (item.key == "chicken") {
        if (roll < 0.3F) effects.push_back({EffectKind::Hunger, 0, 30.0F});
    } else if (item.key == "spider_eye") {
        effects.push_back({EffectKind::Poison, 0, 5.0F});
    } else if (item.key == "poisonous_potato") {
        if (roll < 0.6F) effects.push_back({EffectKind::Poison, 0, 4.0F});
    } else if (item.key == "pufferfish") {
        effects.push_back({EffectKind::Hunger, 2, 15.0F});
        effects.push_back({EffectKind::Poison, 1, 60.0F});
    }
    return effects;
}

// Honey cures poison.
inline bool cures_poison(const ItemInfo& item) { return item.key == "honey_bottle"; }
// Chorus fruit teleports the player.
inline bool teleports_player(const ItemInfo& item) { return item.key == "chorus_fruit"; }

}  // namespace minecpp
