#pragma once

// Mobs: pigs (passive) and zombies (hostile). Pure logic without OpenGL, like
// item_entity.hpp. The caller gives a `cell(x, y, z)` callback that tells what
// a block means for movement (open, solid or liquid; an unloaded chunk should
// count as solid so mobs freeze there).
//
// Rough vanilla numbers: pig 10 health, zombie 20 health and 3 damage per hit
// once a second, gravity 32 blocks/s^2, a jump clears one block, hits have
// half a second of damage immunity. The "AI" is only: wander about, or (zombie)
// walk straight at the player and jump when blocked. No pathfinding yet.

#include "math.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <utility>
#include <vector>

namespace minecpp {

enum class MobKind { Pig, Zombie };
enum class MobCell { Open, Solid, Liquid };

struct MobStats {
    const char* name;
    float width;        // box is width x height x width
    float height;
    float max_health;
    float speed;        // blocks per second
};

inline MobStats mob_stats(MobKind kind) {
    switch (kind) {
        case MobKind::Pig: return {"Pig", 0.9F, 0.9F, 10.0F, 1.7F};
        case MobKind::Zombie: return {"Zombie", 0.6F, 1.95F, 20.0F, 3.0F};
    }
    return {"Mob", 0.6F, 1.8F, 10.0F, 1.0F};
}

inline constexpr float kZombieSight = 20.0F;      // blocks
inline constexpr float kZombieReach = 1.3F;       // horizontal distance to bite
inline constexpr float kZombieDamage = 3.0F;      // normal difficulty
inline constexpr float kMobGravity = 32.0F;       // blocks/s^2
inline constexpr float kMobJumpSpeed = 9.0F;      // clears 1.27 blocks
inline constexpr float kMobImmunitySeconds = 0.5F;
inline constexpr float kMobVoidY = -30.0F;

struct Mob {
    MobKind kind = MobKind::Pig;
    Vec3 position;              // centre of the feet
    Vec3 velocity;              // blocks per second
    float yaw = 0.0F;           // degrees, atan2(z, x) of the way it faces
    float health = 10.0F;
    bool on_ground = false;
    float attack_cooldown = 0.0F;
    float hurt_timer = 0.0F;        // red flash
    float immunity_timer = 0.0F;    // half a second after a hit
    float last_damage = 0.0F;
    float knockback_timer = 0.0F;   // AI does not steer while this runs
    float think_timer = 0.0F;
    float wander_x = 0.0F;          // unit vector, or zero when standing
    float wander_z = 0.0F;
    float age = 0.0F;

    [[nodiscard]] bool dead() const { return health <= 0.0F; }
};

struct MobDeath {
    MobKind kind = MobKind::Pig;
    Vec3 position;
};

struct MobHit {
    bool hit = false;
    int index = -1;
    float distance = 0.0F;
};

class Mobs {
public:
    static constexpr std::size_t kMaxMobs = 40;

    explicit Mobs(std::uint32_t seed = 0x9E3779B9U) : rng_(seed != 0U ? seed : 1U) {}

    // False when the cap is reached.
    bool spawn(MobKind kind, const Vec3& position) {
        if (mobs_.size() >= kMaxMobs) return false;
        Mob m;
        m.kind = kind;
        m.position = position;
        m.health = mob_stats(kind).max_health;
        m.yaw = next_float() * 360.0F - 180.0F;
        m.attack_cooldown = 0.4F;
        m.think_timer = next_float() * 2.0F;
        mobs_.push_back(m);
        return true;
    }

    // One step. Returns the damage the mobs dealt to the player in this step.
    // `hostile_target` is false when the player cannot be hurt (creative,
    // spectator): zombies then just wander.
    template <typename CellFn>
    float update(float dt, const Vec3& player_feet, bool hostile_target, const CellFn& cell) {
        dt = std::min(dt, 0.1F);
        float damage = 0.0F;
        for (Mob& m : mobs_) {
            if (m.dead()) continue;
            const MobStats st = mob_stats(m.kind);
            m.age += dt;
            m.attack_cooldown = std::max(0.0F, m.attack_cooldown - dt);
            m.hurt_timer = std::max(0.0F, m.hurt_timer - dt);
            m.immunity_timer = std::max(0.0F, m.immunity_timer - dt);
            m.knockback_timer = std::max(0.0F, m.knockback_timer - dt);

            // Decide where to walk.
            float want_x = 0.0F;
            float want_z = 0.0F;
            const float dx = player_feet.x - m.position.x;
            const float dz = player_feet.z - m.position.z;
            const float dist = std::sqrt(dx * dx + dz * dz);
            const bool chasing = m.kind == MobKind::Zombie && hostile_target && dist < kZombieSight;
            if (chasing) {
                if (dist > 0.8F) {
                    want_x = dx / dist * st.speed;
                    want_z = dz / dist * st.speed;
                }
                if (dist < kZombieReach && std::fabs(player_feet.y - m.position.y) < st.height &&
                    m.attack_cooldown <= 0.0F) {
                    damage += kZombieDamage;
                    m.attack_cooldown = 1.0F;
                }
            } else {
                m.think_timer -= dt;
                if (m.think_timer <= 0.0F) {
                    m.think_timer = 1.5F + next_float() * 3.5F;
                    if (next_float() < 0.4F) {
                        m.wander_x = 0.0F;
                        m.wander_z = 0.0F;
                    } else {
                        const float angle = next_float() * 6.2831853F;
                        m.wander_x = std::cos(angle);
                        m.wander_z = std::sin(angle);
                    }
                }
                const float slow = m.kind == MobKind::Zombie ? 0.5F : 1.0F;
                want_x = m.wander_x * st.speed * slow;
                want_z = m.wander_z * st.speed * slow;
            }
            const bool wants_to_move = want_x != 0.0F || want_z != 0.0F;
            if (m.knockback_timer <= 0.0F) {
                m.velocity.x = want_x;
                m.velocity.z = want_z;
                if (wants_to_move) m.yaw = std::atan2(want_z, want_x) * 57.2957795F;
            } else {
                const float drag = std::pow(m.on_ground ? 0.55F : 0.9F, dt * 20.0F);
                m.velocity.x *= drag;
                m.velocity.z *= drag;
            }

            // Gravity, or floating in liquid.
            const bool submerged = cell(floor_to_int(m.position.x), floor_to_int(m.position.y + 0.3F),
                                        floor_to_int(m.position.z)) == MobCell::Liquid;
            if (submerged) {
                m.velocity.y += (1.5F - m.velocity.y) * std::min(1.0F, 6.0F * dt);
            } else {
                m.velocity.y = std::max(m.velocity.y - kMobGravity * dt, -60.0F);
            }

            const bool blocked_x = move_axis(m, st, 0, m.velocity.x * dt, cell);
            const bool blocked_z = move_axis(m, st, 2, m.velocity.z * dt, cell);
            (void)move_axis(m, st, 1, m.velocity.y * dt, cell);
            if ((blocked_x || blocked_z) && m.on_ground && m.knockback_timer <= 0.0F && wants_to_move) {
                m.velocity.y = kMobJumpSpeed;
                m.on_ground = false;
            }
        }
        // Mobs that fell out of the world just disappear.
        mobs_.erase(std::remove_if(mobs_.begin(), mobs_.end(), [](const Mob& m) { return m.position.y < kMobVoidY; }),
                    mobs_.end());
        return damage;
    }

    // Hurts a mob and pushes it away from `from`. Hits inside the half second
    // of immunity only count when stronger (the difference is applied), like the
    // game. Returns true when this hit killed it.
    bool hit(std::size_t index, float damage, const Vec3& from, float knockback = 1.0F) {
        if (index >= mobs_.size()) return false;
        Mob& m = mobs_[index];
        if (m.dead() || damage <= 0.0F) return false;
        if (m.immunity_timer > 0.0F) {
            if (damage <= m.last_damage) return false;
            const float extra = damage - m.last_damage;
            m.last_damage = damage;
            m.health -= extra;
        } else {
            m.last_damage = damage;
            m.immunity_timer = kMobImmunitySeconds;
            m.health -= damage;
        }
        m.hurt_timer = 0.4F;
        float dx = m.position.x - from.x;
        float dz = m.position.z - from.z;
        const float dist = std::sqrt(dx * dx + dz * dz);
        if (dist < 0.001F) {
            dx = 1.0F;
            dz = 0.0F;
        } else {
            dx /= dist;
            dz /= dist;
        }
        m.velocity.x = dx * 5.0F * knockback;
        m.velocity.z = dz * 5.0F * knockback;
        if (m.on_ground) m.velocity.y = 4.5F;
        m.knockback_timer = 0.35F;
        return m.dead();
    }

    // Shoves a mob away from `from` without hurting it (snowballs).
    void push(std::size_t index, const Vec3& from, float strength) {
        if (index >= mobs_.size()) return;
        Mob& m = mobs_[index];
        if (m.dead()) return;
        float dx = m.position.x - from.x;
        float dz = m.position.z - from.z;
        const float dist = std::sqrt(dx * dx + dz * dz);
        if (dist < 0.001F) {
            dx = 1.0F;
            dz = 0.0F;
        } else {
            dx /= dist;
            dz /= dist;
        }
        m.velocity.x = dx * 5.0F * strength;
        m.velocity.z = dz * 5.0F * strength;
        if (m.on_ground) m.velocity.y = 3.0F * strength;
        m.knockback_timer = 0.3F;
    }

    // The nearest mob the ray hits within `max_distance`.
    [[nodiscard]] MobHit raycast(const Vec3& origin, const Vec3& direction, float max_distance) const {
        MobHit best;
        for (std::size_t i = 0; i < mobs_.size(); ++i) {
            const Mob& m = mobs_[i];
            if (m.dead()) continue;
            const MobStats st = mob_stats(m.kind);
            const float half = st.width * 0.5F + 0.05F;   // a little forgiving
            const float lo[3] = {m.position.x - half, m.position.y - 0.05F, m.position.z - half};
            const float hi[3] = {m.position.x + half, m.position.y + st.height + 0.05F, m.position.z + half};
            const float o[3] = {origin.x, origin.y, origin.z};
            const float d[3] = {direction.x, direction.y, direction.z};
            float t_near = 0.0F;
            float t_far = max_distance;
            bool miss = false;
            for (int axis = 0; axis < 3; ++axis) {
                if (std::fabs(d[axis]) < 1e-6F) {
                    if (o[axis] < lo[axis] || o[axis] > hi[axis]) {
                        miss = true;
                        break;
                    }
                    continue;
                }
                float t0 = (lo[axis] - o[axis]) / d[axis];
                float t1 = (hi[axis] - o[axis]) / d[axis];
                if (t0 > t1) std::swap(t0, t1);
                t_near = std::max(t_near, t0);
                t_far = std::min(t_far, t1);
                if (t_near > t_far) {
                    miss = true;
                    break;
                }
            }
            if (miss) continue;
            if (!best.hit || t_near < best.distance) {
                best.hit = true;
                best.index = static_cast<int>(i);
                best.distance = t_near;
            }
        }
        return best;
    }

    // Removes the dead mobs and returns where they died (for drops).
    std::vector<MobDeath> take_dead() {
        std::vector<MobDeath> deaths;
        for (const Mob& m : mobs_) {
            if (m.dead()) deaths.push_back({m.kind, m.position});
        }
        mobs_.erase(std::remove_if(mobs_.begin(), mobs_.end(), [](const Mob& m) { return m.dead(); }), mobs_.end());
        return deaths;
    }

    // Drops mobs that are farther than `radius` blocks (horizontally) from the player.
    void despawn_far(const Vec3& player, float radius) {
        mobs_.erase(std::remove_if(mobs_.begin(), mobs_.end(),
                                   [&](const Mob& m) {
                                       const float dx = m.position.x - player.x;
                                       const float dz = m.position.z - player.z;
                                       return dx * dx + dz * dz > radius * radius;
                                   }),
                    mobs_.end());
    }

    void remove_kind(MobKind kind) {
        mobs_.erase(std::remove_if(mobs_.begin(), mobs_.end(), [kind](const Mob& m) { return m.kind == kind; }),
                    mobs_.end());
    }

    [[nodiscard]] int count(MobKind kind) const {
        int n = 0;
        for (const Mob& m : mobs_) {
            if (m.kind == kind && !m.dead()) ++n;
        }
        return n;
    }

    [[nodiscard]] const std::vector<Mob>& mobs() const { return mobs_; }
    [[nodiscard]] std::size_t size() const { return mobs_.size(); }
    void clear() { mobs_.clear(); }

    // Random numbers for the callers too (spawning, drop counts): xorshift32.
    float next_float() {
        rng_ ^= rng_ << 13U;
        rng_ ^= rng_ >> 17U;
        rng_ ^= rng_ << 5U;
        return static_cast<float>(rng_ >> 8U) * (1.0F / 16777216.0F);   // [0, 1)
    }

    // Whole number in [lo, hi].
    int next_int(int lo, int hi) {
        if (hi <= lo) return lo;
        return lo + std::min(hi - lo, static_cast<int>(next_float() * static_cast<float>(hi - lo + 1)));
    }

private:
    template <typename CellFn>
    [[nodiscard]] static bool box_hits(const Vec3& p, const MobStats& st, const CellFn& cell) {
        const float half = st.width * 0.5F;
        const int x0 = floor_to_int(p.x - half);
        const int x1 = floor_to_int(p.x + half);
        const int y0 = floor_to_int(p.y + 0.001F);
        const int y1 = floor_to_int(p.y + st.height - 0.001F);
        const int z0 = floor_to_int(p.z - half);
        const int z1 = floor_to_int(p.z + half);
        for (int y = y0; y <= y1; ++y) {
            for (int z = z0; z <= z1; ++z) {
                for (int x = x0; x <= x1; ++x) {
                    if (cell(x, y, z) == MobCell::Solid) return true;
                }
            }
        }
        return false;
    }

    // Moves along one axis in small steps. Returns true when something blocked it.
    template <typename CellFn>
    static bool move_axis(Mob& m, const MobStats& st, int axis, float delta, const CellFn& cell) {
        if (delta == 0.0F) return false;
        const int steps = std::max(1, static_cast<int>(std::ceil(std::fabs(delta) / 0.1F)));
        const float step = delta / static_cast<float>(steps);
        if (axis == 1) m.on_ground = false;
        for (int i = 0; i < steps; ++i) {
            Vec3 next = m.position;
            (axis == 0 ? next.x : axis == 1 ? next.y : next.z) += step;
            if (box_hits(next, st, cell)) {
                // Bisect to touch the obstacle.
                float lo = 0.0F;
                float hi = 1.0F;
                for (int k = 0; k < 6; ++k) {
                    const float mid = 0.5F * (lo + hi);
                    Vec3 probe = m.position;
                    (axis == 0 ? probe.x : axis == 1 ? probe.y : probe.z) += step * mid;
                    if (box_hits(probe, st, cell)) hi = mid;
                    else lo = mid;
                }
                (axis == 0 ? m.position.x : axis == 1 ? m.position.y : m.position.z) += step * lo;
                if (axis == 0) {
                    m.velocity.x = 0.0F;
                } else if (axis == 2) {
                    m.velocity.z = 0.0F;
                } else {
                    if (step < 0.0F) m.on_ground = true;
                    m.velocity.y = 0.0F;
                }
                return true;
            }
            m.position = next;
        }
        return false;
    }

    std::vector<Mob> mobs_;
    std::uint32_t rng_;
};

}  // namespace minecpp
