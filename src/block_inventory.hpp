#pragma once

// 36-slot inventory of placeable blocks: slots 0-8 are the hotbar, 9-35 the
// main inventory. Stacks hold up to 64.

#include "block.hpp"

#include <algorithm>
#include <array>

namespace minecpp {

struct BlockSlot {
    Block block = Block::Air;
    int count = 0;
    [[nodiscard]] bool empty() const { return count <= 0 || block == Block::Air; }
};

class BlockInventory {
public:
    static constexpr int kSlots = 36;
    static constexpr int kHotbarSlots = 9;
    static constexpr int kMaxStack = 64;

    [[nodiscard]] const BlockSlot& at(int slot) const { return slots_[static_cast<std::size_t>(valid(slot))]; }

    void set(int slot, Block block, int count) {
        BlockSlot& s = slots_[static_cast<std::size_t>(valid(slot))];
        count = std::clamp(count, 0, kMaxStack);
        if (block == Block::Air || count == 0) s = BlockSlot{};
        else s = BlockSlot{block, count};
    }

    // Adds blocks, topping up existing stacks first (hotbar before main), then
    // empty slots. Returns how many did not fit.
    int add(Block block, int count) {
        if (block == Block::Air || count <= 0) return 0;
        for (BlockSlot& s : slots_) {
            if (count == 0) break;
            if (s.empty() || s.block != block || s.count >= kMaxStack) continue;
            const int moved = std::min(count, kMaxStack - s.count);
            s.count += moved;
            count -= moved;
        }
        for (BlockSlot& s : slots_) {
            if (count == 0) break;
            if (!s.empty()) continue;
            const int moved = std::min(count, kMaxStack);
            s = BlockSlot{block, moved};
            count -= moved;
        }
        return count;
    }

    // Uses up one block from a slot. False when the slot is empty.
    bool take_one(int slot) {
        BlockSlot& s = slots_[static_cast<std::size_t>(valid(slot))];
        if (s.empty()) return false;
        if (--s.count <= 0) s = BlockSlot{};
        return true;
    }

    // Removes one block or the whole stack; returns what was removed.
    BlockSlot drop(int slot, bool whole_stack) {
        BlockSlot& s = slots_[static_cast<std::size_t>(valid(slot))];
        if (s.empty()) return {};
        const BlockSlot removed{s.block, whole_stack ? s.count : 1};
        s.count -= removed.count;
        if (s.count <= 0) s = BlockSlot{};
        return removed;
    }

    void swap(int a, int b) {
        std::swap(slots_[static_cast<std::size_t>(valid(a))], slots_[static_cast<std::size_t>(valid(b))]);
    }

    [[nodiscard]] int count_of(Block block) const {
        int total = 0;
        for (const BlockSlot& s : slots_) {
            if (!s.empty() && s.block == block) total += s.count;
        }
        return total;
    }

    // Hotbar slot holding `block`, or -1.
    [[nodiscard]] int find_in_hotbar(Block block) const {
        for (int i = 0; i < kHotbarSlots; ++i) {
            if (!slots_[static_cast<std::size_t>(i)].empty() && slots_[static_cast<std::size_t>(i)].block == block) return i;
        }
        return -1;
    }

    void clear() { slots_ = {}; }

private:
    static int valid(int slot) { return std::clamp(slot, 0, kSlots - 1); }
    std::array<BlockSlot, kSlots> slots_{};
};

}  // namespace minecpp
