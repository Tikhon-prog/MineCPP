#pragma once

// Furnace: smelting recipes, fuel and the cooking state of one furnace block.
// Pure logic without OpenGL. Numbers follow the game: an item cooks in 10 s
// (200 ticks); coal and charcoal burn 80 s (smelt 8 items), logs and planks
// 15 s, wooden tools 10 s, sticks 5 s. Without fuel the progress runs back
// at twice the speed.

#include "block_inventory.hpp"
#include "item_data.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <map>
#include <vector>

namespace minecpp {

inline constexpr float kSmeltSeconds = 10.0F;

// How long one piece of this stack burns, in seconds. 0 = not a fuel.
inline float fuel_seconds(const BlockSlot& slot) {
    if (slot.empty()) return 0.0F;
    if (!slot.is_item()) {
        switch (slot.block) {
            case Block::Wood:
            case Block::StrippedLog:
            case Block::Planks:
            case Block::CraftingTable: return 15.0F;
            default: return 0.0F;
        }
    }
    const ItemInfo* info = slot.info();
    if (info == nullptr) return 0.0F;
    if (info->key == "coal" || info->key == "charcoal") return 80.0F;
    if (info->key == "stick") return 5.0F;
    if (info->tier == Tier::Wood && info->tool != ToolKind::None) return 10.0F;
    return 0.0F;
}

// What one piece of `input` turns into. Empty when it cannot be smelted.
inline BlockSlot smelting_result(const BlockSlot& input) {
    if (input.empty()) return {};
    auto item = [](const char* key) {
        const ItemInfo* info = find_item_by_key(key);
        return info != nullptr ? make_item_slot(info->id, 1) : BlockSlot{};
    };
    if (!input.is_item()) {
        switch (input.block) {
            case Block::IronOre: return item("iron_ingot");
            case Block::Cobblestone: return make_block_slot(Block::Stone, 1);
            case Block::Wood: return item("charcoal");
            default: return {};
        }
    }
    const ItemInfo* info = input.info();
    if (info == nullptr) return {};
    struct Pair {
        const char* from;
        const char* to;
    };
    static constexpr std::array<Pair, 9> kPairs{{
        {"raw_iron", "iron_ingot"},
        {"beef", "cooked_beef"},
        {"porkchop", "cooked_porkchop"},
        {"chicken", "cooked_chicken"},
        {"mutton", "cooked_mutton"},
        {"rabbit", "cooked_rabbit"},
        {"cod", "cooked_cod"},
        {"salmon", "cooked_salmon"},
        {"potato", "baked_potato"},
    }};
    for (const Pair& p : kPairs) {
        if (info->key == p.from) return item(p.to);
    }
    return {};
}

inline bool can_smelt_item(const BlockSlot& input) { return !smelting_result(input).empty(); }

struct FurnaceState {
    BlockSlot input;
    BlockSlot fuel;
    BlockSlot output;
    float burn_left = 0.0F;    // seconds the current piece of fuel still burns
    float burn_total = 0.0F;   // how long that piece burns in all
    float progress = 0.0F;     // seconds spent on the current item

    [[nodiscard]] bool burning() const { return burn_left > 0.0F; }
    [[nodiscard]] bool empty() const { return input.empty() && fuel.empty() && output.empty(); }
    // Idle furnaces with nothing in them need no state.
    [[nodiscard]] bool idle() const { return empty() && !burning() && progress <= 0.0F; }
    [[nodiscard]] float burn_fraction() const { return burn_total > 0.0F ? std::clamp(burn_left / burn_total, 0.0F, 1.0F) : 0.0F; }
    [[nodiscard]] float cook_fraction() const { return std::clamp(progress / kSmeltSeconds, 0.0F, 1.0F); }

    // True when the input can be smelted and the result fits into the output slot.
    [[nodiscard]] bool can_smelt() const {
        const BlockSlot result = smelting_result(input);
        if (result.empty()) return false;
        if (output.empty()) return true;
        return output.same_kind(result) && output.count + result.count <= output.stack_limit();
    }

    // Advances by `dt` seconds. Light, cook and finish happen at the exact moment they are due,
    // so one long step gives the same result as many short ones.
    void update(float dt) {
        while (dt > 1e-6F) {
            if (burn_left <= 0.0F && can_smelt() && fuel_seconds(fuel) > 0.0F) {
                burn_total = fuel_seconds(fuel);
                burn_left = burn_total;
                if (--fuel.count <= 0) fuel = BlockSlot{};
            }
            if (burn_left > 0.0F && can_smelt()) {
                const float step = std::min({dt, burn_left, kSmeltSeconds - progress});
                burn_left -= step;
                progress += step;
                dt -= step;
                if (progress >= kSmeltSeconds - 1e-4F) finish_item();
            } else if (burn_left > 0.0F) {
                const float step = std::min(dt, burn_left);
                burn_left -= step;
                dt -= step;
                progress = std::max(0.0F, progress - 2.0F * step);
            } else {
                progress = std::max(0.0F, progress - 2.0F * dt);
                dt = 0.0F;
            }
            if (burn_left <= 1e-6F) {
                burn_left = 0.0F;
                burn_total = 0.0F;
            }
        }
    }

private:
    void finish_item() {
        const BlockSlot result = smelting_result(input);
        progress = 0.0F;
        if (result.empty()) return;
        if (output.empty()) output = result;
        else output.count += result.count;
        if (--input.count <= 0) input = BlockSlot{};
    }
};

// All furnaces of a world, found by block position. A reference from `at` is valid
// until the next `update` (which drops idle empty ones): fetch it again each frame.
class Furnaces {
public:
    using Key = std::array<int, 3>;

    FurnaceState& at(int x, int y, int z) { return states_[Key{x, y, z}]; }

    [[nodiscard]] FurnaceState* find(int x, int y, int z) {
        const auto it = states_.find(Key{x, y, z});
        return it != states_.end() ? &it->second : nullptr;
    }

    void update(float dt) {
        dt = std::min(dt, 0.1F);
        for (auto it = states_.begin(); it != states_.end();) {
            it->second.update(dt);
            if (it->second.idle()) it = states_.erase(it);
            else ++it;
        }
    }

    // The furnace block was broken: hands back what was inside (input, fuel, output).
    std::vector<BlockSlot> remove(int x, int y, int z) {
        std::vector<BlockSlot> contents;
        const auto it = states_.find(Key{x, y, z});
        if (it == states_.end()) return contents;
        for (const BlockSlot* s : {&it->second.input, &it->second.fuel, &it->second.output}) {
            if (!s->empty()) contents.push_back(*s);
        }
        states_.erase(it);
        return contents;
    }

    [[nodiscard]] std::size_t size() const { return states_.size(); }
    [[nodiscard]] const std::map<Key, FurnaceState>& all() const { return states_; }
    void clear() { states_.clear(); }

private:
    std::map<Key, FurnaceState> states_;
};

}  // namespace minecpp
