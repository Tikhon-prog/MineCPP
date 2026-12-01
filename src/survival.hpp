#pragma once

// Health, falling damage, drowning and block breaking time. Pure functions and
// small state structs so they can be tested without a window.

#include "block.hpp"

#include <algorithm>
#include <cmath>

namespace minecpp {

inline constexpr float kMaxHealth = 20.0F;        // 10 hearts
inline constexpr float kMaxAirSeconds = 15.0F;    // 300 ticks
inline constexpr float kDrownDamageEvery = 1.0F;  // seconds
inline constexpr float kDrownDamage = 2.0F;       // one heart

// Falling: no damage up to 3 blocks, then one point per extra block.
inline float fall_damage(float blocks_fallen) {
    if (blocks_fallen <= 3.0F) return 0.0F;
    return std::ceil(blocks_fallen - 3.0F);
}

// Seconds to break a block by hand, as in the game for a block that does not
// need a tool: hardness * 1.5. `speed` > 1 for a good tool. Unbreakable blocks
// return a negative number; air and water break at once.
inline float break_seconds(Block block, float speed = 1.0F) {
    const float hardness = block_hardness(block);
    if (hardness < 0.0F) return -1.0F;
    return hardness * 1.5F / std::max(speed, 0.01F);
}

struct Vitals {
    float health = kMaxHealth;
    float air = kMaxAirSeconds;
    float drown_timer = 0.0F;
    float regen_remaining = 0.0F;   // seconds of Regeneration II left (golden apples)
    float regen_timer = 0.0F;
    float absorption = 0.0F;        // extra health points from the Absorption effect, lost first
    float damage_scale = 1.0F;      // Resistance: 0.8 for level I ...

    [[nodiscard]] bool dead() const { return health <= 0.0F; }

    // Returns the damage actually taken (absorbed points count: the hit still lands).
    float damage(float amount) {
        if (amount <= 0.0F || dead()) return 0.0F;
        float rest = amount * damage_scale;
        const float soaked = std::min(absorption, rest);
        absorption -= soaked;
        rest -= soaked;
        const float taken = std::min(rest, health);
        health -= taken;
        return taken + soaked;
    }

    void heal(float amount) { health = std::min(kMaxHealth, health + std::max(0.0F, amount)); }

    void reset() { *this = Vitals{}; }

    void add_regeneration(float seconds) { regen_remaining = std::max(regen_remaining, seconds); }

    // Regeneration II heals one point every 1.25 seconds.
    void tick_regeneration(float dt) {
        if (regen_remaining <= 0.0F || dead()) return;
        const float step = std::min(dt, regen_remaining);
        regen_remaining -= step;
        regen_timer += step;
        while (regen_timer >= 1.25F) {
            regen_timer -= 1.25F;
            heal(1.0F);
        }
        if (regen_remaining <= 0.0F) regen_timer = 0.0F;
    }

    // Advances breathing by `dt` seconds. Air runs out under water; once it is
    // empty, one heart of damage every second. Returns the damage taken.
    float tick_air(bool head_in_water, float dt) {
        if (!head_in_water) {
            air = std::min(kMaxAirSeconds, air + dt * 10.0F);   // refills fast
            drown_timer = 0.0F;
            return 0.0F;
        }
        if (air > 0.0F) {
            air = std::max(0.0F, air - dt);
            return 0.0F;
        }
        drown_timer += dt;
        float taken = 0.0F;
        while (drown_timer >= kDrownDamageEvery) {
            drown_timer -= kDrownDamageEvery;
            taken += damage(kDrownDamage);
        }
        return taken;
    }
};

inline constexpr float kMaxFood = 20.0F;   // 10 drumsticks

// Hunger as in the game: actions add exhaustion; every 4 points of exhaustion
// use up saturation first, then one food point. With 18+ food the player
// heals one point every 4 seconds (at a cost of exhaustion); with 0 food one
// point of damage every 4 seconds, but never below one point (Normal difficulty).
struct Hunger {
    float food = kMaxFood;
    float saturation = 5.0F;
    float exhaustion = 0.0F;
    float heal_timer = 0.0F;
    float starve_timer = 0.0F;

    void add_exhaustion(float amount) { exhaustion += std::max(0.0F, amount); }

    [[nodiscard]] bool can_eat(bool always_edible) const { return always_edible || food < kMaxFood; }

    // `points` hunger points and `saturation_value` saturation of the food item.
    void eat(int points, float saturation_value) {
        food = std::min(kMaxFood, food + static_cast<float>(std::max(0, points)));
        saturation = std::min(food, saturation + std::max(0.0F, saturation_value));
    }

    // Advances by `dt` seconds; heals or hurts `vitals`. Returns the damage dealt.
    float tick(Vitals& vitals, float dt) {
        while (exhaustion >= 4.0F) {
            exhaustion -= 4.0F;
            if (saturation > 0.0F) saturation = std::max(0.0F, saturation - 1.0F);
            else food = std::max(0.0F, food - 1.0F);
        }
        float damage = 0.0F;
        if (food >= 18.0F && vitals.health < kMaxHealth && !vitals.dead()) {
            heal_timer += dt;
            while (heal_timer >= 4.0F) {
                heal_timer -= 4.0F;
                vitals.heal(1.0F);
                add_exhaustion(6.0F);
            }
        } else {
            heal_timer = 0.0F;
        }
        if (food <= 0.0F && !vitals.dead()) {
            starve_timer += dt;
            while (starve_timer >= 4.0F) {
                starve_timer -= 4.0F;
                if (vitals.health > 1.0F) damage += vitals.damage(1.0F);
            }
        } else {
            starve_timer = 0.0F;
        }
        return damage;
    }
};

// Tracks the highest point of a fall and reports the distance on landing.
struct FallTracker {
    float peak_y = 0.0F;
    bool falling = false;

    // Call every frame. Returns blocks fallen on the frame the player lands,
    // otherwise 0. Landing in water or flying resets without damage.
    float update(float y, bool on_ground, bool in_water, bool flying) {
        if (in_water || flying) {
            falling = false;
            peak_y = y;
            return 0.0F;
        }
        if (on_ground) {
            const float distance = falling ? std::max(0.0F, peak_y - y) : 0.0F;
            falling = false;
            peak_y = y;
            return distance;
        }
        if (!falling) {
            falling = true;
            peak_y = y;
        } else {
            peak_y = std::max(peak_y, y);
        }
        return 0.0F;
    }
};

}  // namespace minecpp
