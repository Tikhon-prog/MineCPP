#pragma once

// Projectiles: arrows, thrown snowballs, eggs, ender pearls and tridents. Pure
// logic without OpenGL. The caller gives two callbacks:
//   solid(x, y, z)                      -> bool, true for a block that stops it
//   mob_hit(from, direction, length)    -> MobHit, the first mob on that segment
// and reacts to the returned events (damage, teleport, ...).
//
// Numbers follow the game (per tick -> per second): arrows and tridents fall at
// 0.05 blocks/tick^2 = 20 blocks/s^2, thrown items at 0.03 = 12, all lose 1%
// of their speed per tick. Arrows and tridents stick in blocks and can be
// picked up again; the other projectiles vanish where they land.

#include "block_inventory.hpp"
#include "math.hpp"
#include "mobs.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <vector>

namespace minecpp {

enum class ProjectileKind { Arrow, Snowball, Egg, EnderPearl, Trident };

inline float projectile_gravity(ProjectileKind kind) {
    switch (kind) {
        case ProjectileKind::Arrow:
        case ProjectileKind::Trident: return 20.0F;
        case ProjectileKind::Snowball:
        case ProjectileKind::Egg:
        case ProjectileKind::EnderPearl: return 12.0F;
    }
    return 20.0F;
}

// Arrows and tridents stay in the block they hit.
inline bool projectile_sticks(ProjectileKind kind) {
    return kind == ProjectileKind::Arrow || kind == ProjectileKind::Trident;
}

// Bow power after holding the string for `seconds` (vanilla: t = ticks / 20, (t^2 + 2t) / 3, at most 1).
inline float bow_power(float seconds) {
    const float t = std::clamp(seconds, 0.0F, 1.0F);
    return std::min(1.0F, (t * t + 2.0F * t) / 3.0F);
}

inline constexpr float kProjectileMaxAge = 60.0F;       // seconds in flight or stuck
inline constexpr float kProjectilePickupRadius = 1.0F;

struct Projectile {
    ProjectileKind kind = ProjectileKind::Arrow;
    Vec3 position;
    Vec3 velocity;            // blocks per second
    float damage = 0.0F;      // dealt to a mob it hits
    float age = 0.0F;
    bool stuck = false;
    bool dead = false;
    Vec3 facing{1.0F, 0.0F, 0.0F};   // unit vector it points along (kept once it is stuck)
    BlockSlot payload;        // what the player gets back when picking it up (empty = nothing)
};

struct ProjectileEvent {
    ProjectileKind kind = ProjectileKind::Arrow;
    bool hit_mob = false;
    int mob_index = -1;
    Vec3 position;           // where it hit
    Vec3 direction;          // unit vector of travel
    float damage = 0.0F;
};

class Projectiles {
public:
    static constexpr std::size_t kMaxProjectiles = 128;

    void launch(const Projectile& projectile) {
        if (items_.size() >= kMaxProjectiles) items_.erase(items_.begin());
        items_.push_back(projectile);
        if (length(projectile.velocity) > 1e-6F) items_.back().facing = normalized(projectile.velocity);
    }

    template <typename SolidFn, typename MobFn>
    std::vector<ProjectileEvent> update(float dt, const SolidFn& solid, const MobFn& mob_hit) {
        dt = std::min(dt, 0.1F);
        std::vector<ProjectileEvent> events;
        for (Projectile& p : items_) {
            if (p.dead) continue;
            p.age += dt;
            if (p.age > kProjectileMaxAge || p.position.y < -40.0F) {
                p.dead = true;
                continue;
            }
            if (p.stuck) continue;

            p.velocity.y -= projectile_gravity(p.kind) * dt;
            const float drag = std::pow(0.99F, dt * 20.0F);
            p.velocity = p.velocity * drag;

            const Vec3 move = p.velocity * dt;
            const float distance = length(move);
            if (distance < 1e-6F) continue;
            const Vec3 direction = move * (1.0F / distance);
            p.facing = direction;
            const int steps = std::max(1, static_cast<int>(std::ceil(distance / 0.25F)));
            const float step_length = distance / static_cast<float>(steps);
            for (int i = 0; i < steps && !p.dead && !p.stuck; ++i) {
                const MobHit mob = mob_hit(p.position, direction, step_length);
                if (mob.hit) {
                    ProjectileEvent e;
                    e.kind = p.kind;
                    e.hit_mob = true;
                    e.mob_index = mob.index;
                    e.position = p.position + direction * mob.distance;
                    e.direction = direction;
                    e.damage = p.damage;
                    events.push_back(e);
                    p.dead = true;
                    break;
                }
                const Vec3 next = p.position + direction * step_length;
                if (solid(floor_to_int(next.x), floor_to_int(next.y), floor_to_int(next.z))) {
                    ProjectileEvent e;
                    e.kind = p.kind;
                    e.position = p.position;
                    e.direction = direction;
                    e.damage = p.damage;
                    events.push_back(e);
                    if (projectile_sticks(p.kind)) {
                        p.stuck = true;
                        p.velocity = Vec3{};
                    } else {
                        p.dead = true;
                    }
                    break;
                }
                p.position = next;
            }
        }
        items_.erase(std::remove_if(items_.begin(), items_.end(), [](const Projectile& p) { return p.dead; }), items_.end());
        return events;
    }

    // Stuck arrows and tridents within reach go back into the inventory.
    // Returns how many were picked up. What does not fit stays where it is.
    int collect(const Vec3& player_feet, float player_height, BlockInventory& inventory) {
        int picked = 0;
        for (Projectile& p : items_) {
            if (!p.stuck || p.dead || p.payload.empty()) continue;
            const float dx = p.position.x - player_feet.x;
            const float dz = p.position.z - player_feet.z;
            const float dy = p.position.y - (player_feet.y + player_height * 0.5F);
            if (dx * dx + dz * dz > kProjectilePickupRadius * kProjectilePickupRadius ||
                std::fabs(dy) > player_height * 0.5F + 0.5F) continue;
            if (inventory.add_slot(p.payload) == 0) {
                p.dead = true;
                ++picked;
            }
        }
        items_.erase(std::remove_if(items_.begin(), items_.end(), [](const Projectile& p) { return p.dead; }), items_.end());
        return picked;
    }

    [[nodiscard]] const std::vector<Projectile>& items() const { return items_; }
    [[nodiscard]] std::size_t size() const { return items_.size(); }
    void clear() { items_.clear(); }

private:
    std::vector<Projectile> items_;
};

}  // namespace minecpp
