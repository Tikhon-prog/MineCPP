#pragma once

// Elytra flight: the vanilla glide formulas, one tick (1/20 s) at a time. Pure
// logic; the game feeds in the look direction and moves the player by the
// result. Velocities here are blocks per tick, like the original.

#include "math.hpp"

#include <algorithm>
#include <cmath>

namespace minecpp {

// One tick of gliding. `look` must be a unit vector.
inline Vec3 elytra_tick(Vec3 v, const Vec3& look) {
    const float pitch = -std::asin(std::clamp(look.y, -1.0F, 1.0F));   // radians, negative when looking up
    const float look_horizontal = std::sqrt(look.x * look.x + look.z * look.z);
    const float velocity_horizontal = std::sqrt(v.x * v.x + v.z * v.z);
    float lift = std::cos(pitch);
    lift = lift * lift;
    v.y += 0.08F * (-1.0F + lift * 0.75F);
    if (v.y < 0.0F && look_horizontal > 0.0F) {
        const float d = v.y * -0.1F * lift;
        v.x += look.x * d / look_horizontal;
        v.y += d;
        v.z += look.z * d / look_horizontal;
    }
    if (pitch < 0.0F && look_horizontal > 0.0F) {
        const float d = velocity_horizontal * -std::sin(pitch) * 0.04F;
        v.x += -look.x * d / look_horizontal;
        v.y += d * 3.2F;
        v.z += -look.z * d / look_horizontal;
    }
    if (look_horizontal > 0.0F) {
        v.x += (look.x / look_horizontal * velocity_horizontal - v.x) * 0.1F;
        v.z += (look.z / look_horizontal * velocity_horizontal - v.z) * 0.1F;
    }
    v.x *= 0.99F;
    v.y *= 0.98F;
    v.z *= 0.99F;
    return v;
}

struct ElytraFlight {
    Vec3 velocity;       // blocks per tick
    float carry = 0.0F;  // ticks not simulated yet

    // Advances by `dt` seconds. Returns how far to move the player in this frame.
    Vec3 advance(float dt, const Vec3& look) {
        const float ticks = dt * 20.0F;
        carry += ticks;
        while (carry >= 1.0F) {
            velocity = elytra_tick(velocity, look);
            carry -= 1.0F;
        }
        return velocity * ticks;
    }

    // Horizontal speed in blocks per tick.
    [[nodiscard]] float horizontal_speed() const { return std::sqrt(velocity.x * velocity.x + velocity.z * velocity.z); }
};

// Damage for flying into a wall: speed (blocks/tick) * 10 - 3, nothing when slow.
inline float elytra_crash_damage(float horizontal_speed) { return std::max(0.0F, horizontal_speed * 10.0F - 3.0F); }

}  // namespace minecpp
