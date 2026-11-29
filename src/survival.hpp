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

    [[nodiscard]] bool dead() const { return health <= 0.0F; }

    // Returns the damage actually taken.
    float damage(float amount) {
        if (amount <= 0.0F || dead()) return 0.0F;
        const float taken = std::min(amount, health);
        health -= taken;
        return taken;
    }

    void heal(float amount) { health = std::min(kMaxHealth, health + std::max(0.0F, amount)); }

    void reset() { *this = Vitals{}; }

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
