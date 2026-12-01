#pragma once

// Flowing water. Pure logic: the caller says what is in a cell (`get`) and applies
// changes (`set`). Water blocks that come from a bucket, the sea or the creative
// palette are *sources*; water that spread from them is tracked here as a *flow*
// with a level 1..7 (7 = right next to a source or falling).
//
// Rules (a simplified version of the game's):
//   - air below water fills with water at level 7 (it falls first);
//   - a source spreads sideways over solid ground or a still pool (not over air or a
//     falling column); a flow spreads sideways only over solid ground, one level lower per block;
//   - a flow with nothing to feed it dries up, one block per step;
//   - sources never change, solid blocks stop everything.
// Work is queued: `poke` marks a cell and its neighbours, `update` handles a limited
// number of queued cells so a big spill never stalls a frame.

#include <algorithm>
#include <array>
#include <cstddef>
#include <deque>
#include <map>
#include <set>

namespace minecpp {

enum class FluidCell { Air, Solid, Water };

inline constexpr int kMaxFlowLevel = 7;

class Fluid {
public:
    using Key = std::array<int, 3>;

    // Something changed at (x, y, z): look at it and its six neighbours again.
    void poke(int x, int y, int z) {
        enqueue({x, y, z});
        poke_neighbours({x, y, z});
    }

    // 0 = not a flow (a source, or not water).
    [[nodiscard]] int level(int x, int y, int z) const {
        const auto it = flows_.find(Key{x, y, z});
        return it != flows_.end() ? it->second : 0;
    }

    // Brings a saved flow back (the block itself is already in the world).
    void restore(int x, int y, int z, int level) {
        if (level >= 1 && level <= kMaxFlowLevel) flows_[Key{x, y, z}] = level;
    }

    [[nodiscard]] const std::map<Key, int>& flows() const { return flows_; }
    [[nodiscard]] std::size_t pending() const { return queue_.size(); }
    void clear() {
        flows_.clear();
        queue_.clear();
        queued_.clear();
    }

    // Handles up to `budget` queued cells. Returns how many cells changed.
    template <typename GetFn, typename SetFn>
    int update(const GetFn& get, const SetFn& set, int budget = 64) {
        int changed = 0;
        for (int i = 0; i < budget && !queue_.empty(); ++i) {
            const Key p = queue_.front();
            queue_.pop_front();
            queued_.erase(p);
            if (step_cell(p, get, set)) ++changed;
        }
        return changed;
    }

private:
    static std::array<Key, 6> neighbours(int x, int y, int z) {
        return {{{x + 1, y, z}, {x - 1, y, z}, {x, y + 1, z}, {x, y - 1, z}, {x, y, z + 1}, {x, y, z - 1}}};
    }

    void enqueue(const Key& key) {
        if (queued_.insert(key).second) queue_.push_back(key);
    }

    // The six neighbours, and the four cells beside the one above: whether water above spreads
    // sideways depends on what is below it, so a change here concerns them too.
    void poke_neighbours(const Key& p) {
        for (const Key& n : neighbours(p[0], p[1], p[2])) enqueue(n);
        enqueue({p[0] + 1, p[1] + 1, p[2]});
        enqueue({p[0] - 1, p[1] + 1, p[2]});
        enqueue({p[0], p[1] + 1, p[2] + 1});
        enqueue({p[0], p[1] + 1, p[2] - 1});
    }

    template <typename GetFn, typename SetFn>
    bool step_cell(const Key& p, const GetFn& get, const SetFn& set) {
        const FluidCell here = get(p[0], p[1], p[2]);
        const bool is_flow = flows_.count(p) != 0;
        if (here == FluidCell::Solid) {
            flows_.erase(p);   // a block was placed into the water
            return false;
        }
        if (here == FluidCell::Air && is_flow) flows_.erase(p);   // the water was removed from outside
        if (here == FluidCell::Water && !is_flow) return false;   // a source never changes

        int target = 0;
        if (get(p[0], p[1] + 1, p[2]) == FluidCell::Water) target = kMaxFlowLevel;   // water above: falls
        const std::array<Key, 4> sides = {{{p[0] + 1, p[1], p[2]}, {p[0] - 1, p[1], p[2]}, {p[0], p[1], p[2] + 1}, {p[0], p[1], p[2] - 1}}};
        for (const Key& n : sides) {
            if (get(n[0], n[1], n[2]) != FluidCell::Water) continue;
            const auto flow = flows_.find(n);
            const FluidCell below = get(n[0], n[1] - 1, n[2]);
            const bool below_is_flow = flows_.count({n[0], n[1] - 1, n[2]}) != 0;
            // A source spreads over solid ground or over a still pool; a flow only over solid ground.
            const bool spreads = flow == flows_.end() ? (below == FluidCell::Solid || (below == FluidCell::Water && !below_is_flow))
                                                       : below == FluidCell::Solid;
            if (!spreads) continue;
            const int strength = flow == flows_.end() ? kMaxFlowLevel + 1 : flow->second;
            target = std::max(target, strength - 1);
        }

        if (target > 0) {
            bool changed = false;
            if (here == FluidCell::Air) {
                set(p[0], p[1], p[2], true);
                changed = true;
            }
            int& stored = flows_[p];
            if (stored != target) {
                stored = target;
                changed = true;
            }
            if (changed) poke_neighbours(p);
            return changed;
        }
        if (is_flow && here == FluidCell::Water) {
            set(p[0], p[1], p[2], false);
            flows_.erase(p);
            poke_neighbours(p);
            return true;
        }
        return false;
    }

    std::map<Key, int> flows_;
    std::deque<Key> queue_;
    std::set<Key> queued_;
};

}  // namespace minecpp
