#pragma once

// Item entities: dropped items lying in the world. Pure logic (no OpenGL): the
// caller gives a `solid(x, y, z)` callback for block collision. Numbers follow
// the game: gravity 0.04 blocks/tick^2 with 0.98 drag, 0.25 x 0.25 box, pickup
// radius about 1 block, pickup delay 10 ticks (40 after a player throw), merge
// of equal stacks nearby, despawn after 5 minutes.

#include "block_inventory.hpp"
#include "math.hpp"

#include <algorithm>
#include <cmath>
#include <vector>

namespace minecpp {

inline constexpr float kItemHalfSize = 0.125F;
inline constexpr float kItemLifetimeSeconds = 300.0F;
inline constexpr float kItemPickupRadius = 1.0F;
inline constexpr float kItemMergeRadius = 0.5F;
inline constexpr float kItemGravity = 0.04F * 20.0F * 20.0F;   // blocks/s^2 (0.04 per tick^2)

struct ItemEntity {
    Vec3 position;          // centre of the bottom face
    Vec3 velocity;          // blocks per second
    BlockSlot stack;
    float age = 0.0F;
    float pickup_delay = 0.5F;
    bool on_ground = false;

    [[nodiscard]] bool expired() const { return age >= kItemLifetimeSeconds || stack.empty(); }
};

class ItemEntities {
public:
    static constexpr std::size_t kMaxEntities = 512;

    // Adds a drop. When too many exist the oldest goes away.
    void spawn(const BlockSlot& stack, const Vec3& position, const Vec3& velocity, float pickup_delay = 0.5F) {
        if (stack.empty()) return;
        if (items_.size() >= kMaxEntities) items_.erase(items_.begin());
        ItemEntity e;
        e.position = position;
        e.velocity = velocity;
        e.stack = stack;
        e.pickup_delay = pickup_delay;
        items_.push_back(e);
    }

    // A broken block's drop: pops out of the block centre with a little random-ish spread.
    void spawn_block_drop(const BlockSlot& stack, int bx, int by, int bz, unsigned spread_seed) {
        const float a = static_cast<float>(spread_seed % 628U) / 100.0F;
        const Vec3 pos{static_cast<float>(bx) + 0.5F, static_cast<float>(by) + 0.25F, static_cast<float>(bz) + 0.5F};
        spawn(stack, pos, {std::cos(a) * 0.8F, 3.0F, std::sin(a) * 0.8F}, 0.5F);
    }

    // A player throw (Q): leaves from the eyes along the look direction.
    void spawn_thrown(const BlockSlot& stack, const Vec3& eye, const Vec3& look) {
        const Vec3 pos{eye.x, eye.y - 0.3F, eye.z};
        spawn(stack, pos, {look.x * 4.0F, look.y * 4.0F + 1.5F, look.z * 4.0F}, 2.0F);
    }

    // One physics and lifetime step. `solid(x, y, z)` takes integer block coordinates.
    template <typename SolidFn>
    void update(float dt, const SolidFn& solid) {
        dt = std::min(dt, 0.1F);
        for (ItemEntity& e : items_) {
            e.age += dt;
            e.pickup_delay = std::max(0.0F, e.pickup_delay - dt);
            e.velocity.y -= kItemGravity * dt;
            move_axis(e, 0, e.velocity.x * dt, solid);
            move_axis(e, 1, e.velocity.y * dt, solid);
            move_axis(e, 2, e.velocity.z * dt, solid);
            // Drag: 0.98 per tick in the air, extra friction on the ground (0.6 * 0.98).
            const float ticks = dt * 20.0F;
            const float horizontal = std::pow(e.on_ground ? 0.588F : 0.98F, ticks);
            e.velocity.x *= horizontal;
            e.velocity.z *= horizontal;
            e.velocity.y *= std::pow(0.98F, ticks);
        }
        merge_nearby();
        items_.erase(std::remove_if(items_.begin(), items_.end(), [](const ItemEntity& e) { return e.expired(); }),
                     items_.end());
    }

    // Picks up everything in reach into the inventory. Returns how many items were collected.
    int collect(const Vec3& player_feet, float player_height, BlockInventory& inventory) {
        int collected = 0;
        for (ItemEntity& e : items_) {
            if (e.pickup_delay > 0.0F || e.stack.empty()) continue;
            const float dx = e.position.x - player_feet.x;
            const float dz = e.position.z - player_feet.z;
            const float dy = (e.position.y + kItemHalfSize) - (player_feet.y + player_height * 0.5F);
            if (dx * dx + dz * dz > kItemPickupRadius * kItemPickupRadius || std::fabs(dy) > player_height * 0.5F + 0.5F) continue;
            const int before = e.stack.count;
            const int left = inventory.add_slot(e.stack);
            e.stack.count = left;
            collected += before - left;
        }
        items_.erase(std::remove_if(items_.begin(), items_.end(), [](const ItemEntity& e) { return e.stack.empty(); }),
                     items_.end());
        return collected;
    }

    [[nodiscard]] const std::vector<ItemEntity>& items() const { return items_; }
    [[nodiscard]] std::size_t size() const { return items_.size(); }
    void clear() { items_.clear(); }

private:
    template <typename SolidFn>
    [[nodiscard]] static bool box_hits(const Vec3& p, const SolidFn& solid) {
        const int x0 = static_cast<int>(std::floor(p.x - kItemHalfSize));
        const int x1 = static_cast<int>(std::floor(p.x + kItemHalfSize));
        const int y0 = static_cast<int>(std::floor(p.y + 0.001F));
        const int y1 = static_cast<int>(std::floor(p.y + 2.0F * kItemHalfSize - 0.001F));
        const int z0 = static_cast<int>(std::floor(p.z - kItemHalfSize));
        const int z1 = static_cast<int>(std::floor(p.z + kItemHalfSize));
        for (int y = y0; y <= y1; ++y) {
            for (int z = z0; z <= z1; ++z) {
                for (int x = x0; x <= x1; ++x) {
                    if (solid(x, y, z)) return true;
                }
            }
        }
        return false;
    }

    template <typename SolidFn>
    static void move_axis(ItemEntity& e, int axis, float delta, const SolidFn& solid) {
        if (delta == 0.0F) return;
        // Small steps so a fast item cannot tunnel through a block.
        const int steps = std::max(1, static_cast<int>(std::ceil(std::fabs(delta) / 0.1F)));
        const float step = delta / static_cast<float>(steps);
        if (axis == 1) e.on_ground = false;
        for (int i = 0; i < steps; ++i) {
            Vec3 next = e.position;
            (axis == 0 ? next.x : axis == 1 ? next.y : next.z) += step;
            if (box_hits(next, solid)) {
                // Bisect so the item touches the obstacle instead of stopping up to a step short.
                float lo = 0.0F;
                float hi = 1.0F;
                for (int k = 0; k < 6; ++k) {
                    const float mid = 0.5F * (lo + hi);
                    Vec3 probe = e.position;
                    (axis == 0 ? probe.x : axis == 1 ? probe.y : probe.z) += step * mid;
                    if (box_hits(probe, solid)) hi = mid;
                    else lo = mid;
                }
                (axis == 0 ? e.position.x : axis == 1 ? e.position.y : e.position.z) += step * lo;
                if (axis == 0) e.velocity.x = 0.0F;
                else if (axis == 2) e.velocity.z = 0.0F;
                else {
                    if (step < 0.0F) e.on_ground = true;
                    e.velocity.y = 0.0F;
                }
                return;
            }
            e.position = next;
        }
    }

    // Equal stacks closer than the merge radius join into one (up to the stack limit).
    void merge_nearby() {
        for (std::size_t i = 0; i < items_.size(); ++i) {
            ItemEntity& a = items_[i];
            if (a.stack.empty() || a.stack.damage != 0) continue;
            for (std::size_t j = i + 1; j < items_.size(); ++j) {
                ItemEntity& b = items_[j];
                if (b.stack.empty() || b.stack.damage != 0 || !a.stack.same_kind(b.stack)) continue;
                const float dx = a.position.x - b.position.x;
                const float dy = a.position.y - b.position.y;
                const float dz = a.position.z - b.position.z;
                if (dx * dx + dy * dy + dz * dz > kItemMergeRadius * kItemMergeRadius) continue;
                const int room = a.stack.stack_limit() - a.stack.count;
                const int moved = std::min(room, b.stack.count);
                if (moved <= 0) continue;
                a.stack.count += moved;
                b.stack.count -= moved;
                a.age = std::min(a.age, b.age);
                if (b.stack.count <= 0) b.stack = BlockSlot{};
            }
        }
    }

    std::vector<ItemEntity> items_;
};

}  // namespace minecpp
