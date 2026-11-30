#pragma once

// 36-slot inventory: slots 0-8 are the hotbar, 9-35 the main inventory. A slot
// holds either placeable blocks (stack of 64) or one kind of item from
// item_data.hpp (stack size and durability from the table).

#include "block.hpp"
#include "item_data.hpp"

#include <algorithm>
#include <array>

namespace minecpp {

struct BlockSlot {
    Block block = Block::Air;
    int count = 0;
    int item = 0;     // item id (>= kFirstItemId) when this is an item; then `block` is Air
    int damage = 0;   // uses so far, for tools and armor
    bool charged = false;   // a loaded crossbow

    [[nodiscard]] bool empty() const { return count <= 0 || (block == Block::Air && item == 0); }
    [[nodiscard]] bool is_item() const { return item != 0; }
    [[nodiscard]] bool same_kind(const BlockSlot& other) const { return block == other.block && item == other.item; }
    [[nodiscard]] const ItemInfo* info() const { return item != 0 ? find_item(item) : nullptr; }
    // Largest stack of this kind.
    [[nodiscard]] int stack_limit() const {
        if (item == 0) return 64;
        const ItemInfo* i = find_item(item);
        return i != nullptr ? std::max(1, i->max_stack) : 1;
    }
};

inline BlockSlot make_item_slot(int item, int count, int damage = 0) {
    BlockSlot s;
    s.item = item;
    s.count = count;
    s.damage = damage;
    return s;
}

inline BlockSlot make_block_slot(Block block, int count) {
    BlockSlot s;
    s.block = block;
    s.count = count;
    return s;
}

// What breaking a block gives: usually the block itself; grass gives dirt, stone
// gives cobblestone, ores give their item, gravel sometimes flint, leaves
// sometimes a stick (or themselves with shears). `roll` in [0, 1) decides the
// chances. Empty when the tool is not good enough.
inline BlockSlot block_drop(Block block, const ItemInfo* held, float roll) {
    if (!drops_block(block, held)) return {};
    auto item = [](const char* key) {
        const ItemInfo* info = find_item_by_key(key);
        return info != nullptr ? make_item_slot(info->id, 1) : BlockSlot{};
    };
    switch (block) {
        case Block::Air:
        case Block::Water:
        case Block::Bedrock: return {};
        case Block::Grass:
        case Block::Farmland:
        case Block::DirtPath: return make_block_slot(Block::Dirt, 1);
        case Block::Stone: return make_block_slot(Block::Cobblestone, 1);
        case Block::CoalOre: return item("coal");
        case Block::IronOre: return item("raw_iron");
        case Block::Gravel: return roll < 0.1F ? item("flint") : make_block_slot(Block::Gravel, 1);
        case Block::Leaves:
            if (held != nullptr && held->tool == ToolKind::Shears) return make_block_slot(Block::Leaves, 1);
            return roll < 0.1F ? item("stick") : BlockSlot{};
        default: break;
    }
    return make_block_slot(block, 1);
}

class BlockInventory {
public:
    static constexpr int kSlots = 36;
    static constexpr int kHotbarSlots = 9;
    static constexpr int kMaxStack = 64;

    [[nodiscard]] const BlockSlot& at(int slot) const { return slots_[static_cast<std::size_t>(valid(slot))]; }

    // Puts blocks in a slot (replacing whatever was there).
    void set(int slot, Block block, int count) {
        BlockSlot s;
        s.block = block;
        s.count = count;
        set_slot(slot, s);
    }

    // Puts any slot contents in a slot; the count is limited to the stack size.
    void set_slot(int slot, BlockSlot value) {
        BlockSlot& s = slots_[static_cast<std::size_t>(valid(slot))];
        value.count = std::clamp(value.count, 0, value.stack_limit());
        if (value.empty()) s = BlockSlot{};
        else s = value;
    }

    // Adds blocks, topping up existing stacks first (hotbar before main), then
    // empty slots. Returns how many did not fit.
    int add(Block block, int count) {
        BlockSlot wanted;
        wanted.block = block;
        wanted.count = count;
        return add_slot(wanted);
    }

    int add_item(int item, int count, int damage = 0) { return add_slot(make_item_slot(item, count, damage)); }

    // Adds any stack. Worn tools are not merged. Returns how many did not fit.
    int add_slot(BlockSlot stack) {
        if (stack.empty()) return 0;
        int left = stack.count;
        const int limit = stack.stack_limit();
        if (stack.damage == 0) {
            for (BlockSlot& s : slots_) {
                if (left == 0) break;
                if (s.empty() || !s.same_kind(stack) || s.damage != 0 || s.count >= limit) continue;
                const int moved = std::min(left, limit - s.count);
                s.count += moved;
                left -= moved;
            }
        }
        for (BlockSlot& s : slots_) {
            if (left == 0) break;
            if (!s.empty()) continue;
            const int moved = std::min(left, limit);
            s = stack;
            s.count = moved;
            left -= moved;
        }
        return left;
    }

    // Uses up one from a slot. False when the slot is empty.
    bool take_one(int slot) {
        BlockSlot& s = slots_[static_cast<std::size_t>(valid(slot))];
        if (s.empty()) return false;
        if (--s.count <= 0) s = BlockSlot{};
        return true;
    }

    // Removes one or the whole stack; returns what was removed.
    BlockSlot drop(int slot, bool whole_stack) {
        BlockSlot& s = slots_[static_cast<std::size_t>(valid(slot))];
        if (s.empty()) return {};
        BlockSlot removed = s;
        removed.count = whole_stack ? s.count : 1;
        s.count -= removed.count;
        if (s.count <= 0) s = BlockSlot{};
        return removed;
    }

    // Adds wear to the tool in a slot; the tool disappears when it breaks.
    // Returns true when it broke.
    bool wear(int slot, int uses = 1) {
        BlockSlot& s = slots_[static_cast<std::size_t>(valid(slot))];
        const ItemInfo* info = s.info();
        if (s.empty() || info == nullptr || info->durability <= 0) return false;
        s.damage = worn_damage(s.damage, uses);
        if (is_broken(*info, s.damage)) {
            s = BlockSlot{};
            return true;
        }
        return false;
    }

    void swap(int a, int b) {
        std::swap(slots_[static_cast<std::size_t>(valid(a))], slots_[static_cast<std::size_t>(valid(b))]);
    }

    [[nodiscard]] int count_of(Block block) const {
        int total = 0;
        for (const BlockSlot& s : slots_) {
            if (!s.empty() && s.item == 0 && s.block == block) total += s.count;
        }
        return total;
    }

    [[nodiscard]] int count_of_item(int item) const {
        int total = 0;
        for (const BlockSlot& s : slots_) {
            if (!s.empty() && s.item == item) total += s.count;
        }
        return total;
    }

    // First slot holding this item id, or -1.
    [[nodiscard]] int find_item(int item) const {
        for (int i = 0; i < kSlots; ++i) {
            const BlockSlot& s = slots_[static_cast<std::size_t>(i)];
            if (!s.empty() && s.item == item) return i;
        }
        return -1;
    }

    // Hotbar slot holding `block`, or -1.
    [[nodiscard]] int find_in_hotbar(Block block) const {
        for (int i = 0; i < kHotbarSlots; ++i) {
            const BlockSlot& s = slots_[static_cast<std::size_t>(i)];
            if (!s.empty() && s.item == 0 && s.block == block) return i;
        }
        return -1;
    }

    void clear() { slots_ = {}; }

private:
    static int valid(int slot) { return std::clamp(slot, 0, kSlots - 1); }
    std::array<BlockSlot, kSlots> slots_{};
};

// The four worn armor pieces: head, chest, legs, feet.
class ArmorSet {
public:
    static constexpr int kPieces = 4;

    // Index of a slot kind, -1 when it is not an armor slot.
    static int index_of(ArmorSlot slot) {
        switch (slot) {
            case ArmorSlot::Head: return 0;
            case ArmorSlot::Chest: return 1;
            case ArmorSlot::Legs: return 2;
            case ArmorSlot::Feet: return 3;
            case ArmorSlot::None: break;
        }
        return -1;
    }

    // Armor slot index an item fits in, or -1 (blocks and other items fit nowhere).
    static int slot_for(const BlockSlot& item) {
        if (item.empty()) return -1;
        const ItemInfo* info = item.info();
        return info != nullptr ? index_of(info->armor_slot) : -1;
    }

    [[nodiscard]] const BlockSlot& at(int index) const { return pieces_[static_cast<std::size_t>(std::clamp(index, 0, kPieces - 1))]; }

    // Wears one piece (count 1) in its own slot and returns what was worn there
    // before. An item that fits no slot is returned unchanged.
    BlockSlot equip(const BlockSlot& item) {
        const int index = slot_for(item);
        if (index < 0) return item;
        BlockSlot old = pieces_[static_cast<std::size_t>(index)];
        pieces_[static_cast<std::size_t>(index)] = item;
        pieces_[static_cast<std::size_t>(index)].count = 1;
        return old;
    }

    // Takes a piece off.
    BlockSlot take(int index) {
        BlockSlot& piece = pieces_[static_cast<std::size_t>(std::clamp(index, 0, kPieces - 1))];
        BlockSlot old = piece;
        piece = BlockSlot{};
        return old;
    }

    [[nodiscard]] int points() const {
        int total = 0;
        for (const BlockSlot& piece : pieces_) {
            if (const ItemInfo* info = piece.info(); info != nullptr && !piece.empty()) total += info->armor_points;
        }
        return std::min(total, 20);
    }

    [[nodiscard]] float toughness() const {
        float total = 0.0F;
        for (const BlockSlot& piece : pieces_) {
            if (const ItemInfo* info = piece.info(); info != nullptr && !piece.empty()) total += info->armor_toughness;
        }
        return total;
    }

    // Damage after the worn armor.
    [[nodiscard]] float reduce(float damage) const { return damage_after_armor(damage, static_cast<float>(points()), toughness()); }

    // Wears one piece by `uses`; the piece disappears when it breaks. True when it broke.
    bool wear_piece(int index, int uses = 1) {
        BlockSlot& piece = pieces_[static_cast<std::size_t>(std::clamp(index, 0, kPieces - 1))];
        const ItemInfo* info = piece.info();
        if (piece.empty() || info == nullptr || info->durability <= 0) return false;
        piece.damage = worn_damage(piece.damage, uses);
        if (is_broken(*info, piece.damage)) {
            piece = BlockSlot{};
            return true;
        }
        return false;
    }

    // Hits wear every piece that gives protection. Returns how many broke.
    int wear_protective(int uses) {
        int broken = 0;
        for (int i = 0; i < kPieces; ++i) {
            const ItemInfo* info = pieces_[static_cast<std::size_t>(i)].info();
            if (info == nullptr || info->armor_points <= 0) continue;   // an elytra is not damaged by hits
            if (wear_piece(i, uses)) ++broken;
        }
        return broken;
    }

    void clear() { pieces_ = {}; }

private:
    std::array<BlockSlot, kPieces> pieces_{};
};

}  // namespace minecpp
