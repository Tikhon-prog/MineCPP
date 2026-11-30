#pragma once

// Item table with the vanilla numbers for tools, weapons, armor and food, plus
// the rules that connect tools to blocks. The values are written down from
// Minecraft: Java Edition 1.21 and are NOT read from the jar (the jar holds
// names and textures, not these stats). Only part of the abilities is
// implemented in the sandbox: mining speed, durability, food and armor numbers.
// The `ability` text describes the vanilla behaviour for the tooltip.

#include "block.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

namespace minecpp {

enum class ItemCategory { Tool, Weapon, Armor, Food, Misc };
enum class ToolKind { None, Sword, Pickaxe, Axe, Shovel, Hoe, Shears };
enum class Tier { None, Wood, Stone, Gold, Iron, Diamond, Netherite };
enum class ArmorSlot { None, Head, Chest, Legs, Feet };

inline constexpr int kFirstItemId = 100;   // ids below are block items (Block values)

struct ItemInfo {
    int id = 0;
    std::string key;            // registry name and texture file: textures/item/<key>.png
    std::string name;
    ItemCategory category = ItemCategory::Misc;
    int max_stack = 64;
    int durability = 0;         // 0 = does not wear out
    ToolKind tool = ToolKind::None;
    Tier tier = Tier::None;
    float attack_damage = 1.0F; // bare hand = 1
    float attack_speed = 4.0F;  // attacks per second
    float mining_speed = 1.0F;  // multiplier on blocks the tool is made for
    ArmorSlot armor_slot = ArmorSlot::None;
    int armor_points = 0;
    float armor_toughness = 0.0F;
    float knockback_resistance = 0.0F;
    int food = 0;               // hunger points restored (2 = one drumstick)
    float saturation = 0.0F;
    bool always_edible = false;
    std::string ability;
};

namespace detail {

struct TierData {
    Tier tier;
    const char* prefix;     // texture key prefix
    const char* title;
    int durability;
    float speed;
    float sword_damage;     // total attack damage of the sword
    float axe_damage;
    float axe_speed;
    float hoe_speed;
};

inline constexpr TierData kTiers[] = {
    {Tier::Wood, "wooden", "Wooden", 59, 2.0F, 4.0F, 7.0F, 0.8F, 1.0F},
    {Tier::Stone, "stone", "Stone", 131, 4.0F, 5.0F, 9.0F, 0.8F, 2.0F},
    {Tier::Gold, "golden", "Golden", 32, 12.0F, 4.0F, 7.0F, 1.0F, 1.0F},
    {Tier::Iron, "iron", "Iron", 250, 6.0F, 6.0F, 9.0F, 0.9F, 3.0F},
    {Tier::Diamond, "diamond", "Diamond", 1561, 8.0F, 7.0F, 9.0F, 1.0F, 4.0F},
    {Tier::Netherite, "netherite", "Netherite", 2031, 9.0F, 8.0F, 10.0F, 1.0F, 4.0F},
};

struct ArmorMaterial {
    const char* prefix;
    const char* title;
    int durability_factor;   // times 11/16/15/13 for helmet/chestplate/leggings/boots
    int points[4];           // helmet, chestplate, leggings, boots
    float toughness;
    float knockback;
};

inline constexpr ArmorMaterial kArmorMaterials[] = {
    {"leather", "Leather", 5, {1, 3, 2, 1}, 0.0F, 0.0F},
    {"chainmail", "Chainmail", 15, {2, 5, 4, 1}, 0.0F, 0.0F},
    {"iron", "Iron", 15, {2, 6, 5, 2}, 0.0F, 0.0F},
    {"golden", "Golden", 7, {2, 5, 3, 1}, 0.0F, 0.0F},
    {"diamond", "Diamond", 33, {3, 8, 6, 3}, 2.0F, 0.0F},
    {"netherite", "Netherite", 37, {3, 8, 6, 3}, 3.0F, 0.1F},
};

struct FoodData {
    const char* key;
    const char* name;
    int food;
    float saturation;
    int stack;
    bool always;
    const char* ability;
};

inline constexpr FoodData kFoods[] = {
    {"apple", "Apple", 4, 2.4F, 64, false, ""},
    {"bread", "Bread", 5, 6.0F, 64, false, ""},
    {"cooked_beef", "Steak", 8, 12.8F, 64, false, "Best everyday meat"},
    {"cooked_porkchop", "Cooked Porkchop", 8, 12.8F, 64, false, ""},
    {"cooked_chicken", "Cooked Chicken", 6, 7.2F, 64, false, ""},
    {"cooked_mutton", "Cooked Mutton", 6, 9.6F, 64, false, ""},
    {"cooked_rabbit", "Cooked Rabbit", 5, 6.0F, 64, false, ""},
    {"cooked_salmon", "Cooked Salmon", 6, 9.6F, 64, false, ""},
    {"cooked_cod", "Cooked Cod", 5, 6.0F, 64, false, ""},
    {"beef", "Raw Beef", 3, 1.8F, 64, false, "Cook it first"},
    {"porkchop", "Raw Porkchop", 3, 1.8F, 64, false, "Cook it first"},
    {"chicken", "Raw Chicken", 2, 1.2F, 64, false, "30% chance of Hunger"},
    {"mutton", "Raw Mutton", 2, 1.2F, 64, false, "Cook it first"},
    {"rabbit", "Raw Rabbit", 3, 1.8F, 64, false, "Cook it first"},
    {"cod", "Raw Cod", 2, 0.4F, 64, false, "Cook it first"},
    {"salmon", "Raw Salmon", 2, 0.4F, 64, false, "Cook it first"},
    {"tropical_fish", "Tropical Fish", 1, 0.2F, 64, false, ""},
    {"pufferfish", "Pufferfish", 1, 0.2F, 64, false, "Poison, Hunger and Nausea"},
    {"carrot", "Carrot", 3, 3.6F, 64, false, "Plants into a farm"},
    {"golden_carrot", "Golden Carrot", 6, 14.4F, 64, false, "Best saturation of any food"},
    {"potato", "Potato", 1, 0.6F, 64, false, "Plants into a farm"},
    {"baked_potato", "Baked Potato", 5, 6.0F, 64, false, ""},
    {"poisonous_potato", "Poisonous Potato", 2, 1.2F, 64, false, "60% chance of Poison"},
    {"beetroot", "Beetroot", 1, 1.2F, 64, false, ""},
    {"beetroot_soup", "Beetroot Soup", 6, 7.2F, 1, false, "Leaves a bowl"},
    {"mushroom_stew", "Mushroom Stew", 6, 7.2F, 1, false, "Leaves a bowl"},
    {"rabbit_stew", "Rabbit Stew", 10, 12.0F, 1, false, "Leaves a bowl"},
    {"cookie", "Cookie", 2, 0.4F, 64, false, ""},
    {"melon_slice", "Melon Slice", 2, 1.2F, 64, false, ""},
    {"pumpkin_pie", "Pumpkin Pie", 8, 4.8F, 64, false, ""},
    {"sweet_berries", "Sweet Berries", 2, 0.4F, 64, false, "Plants into a bush"},
    {"glow_berries", "Glow Berries", 2, 0.4F, 64, false, ""},
    {"dried_kelp", "Dried Kelp", 1, 0.6F, 64, false, "Eaten twice as fast"},
    {"honey_bottle", "Honey Bottle", 6, 1.2F, 16, false, "Cures Poison"},
    {"rotten_flesh", "Rotten Flesh", 4, 0.8F, 64, false, "80% chance of Hunger"},
    {"spider_eye", "Spider Eye", 2, 3.2F, 64, false, "Poison"},
    {"chorus_fruit", "Chorus Fruit", 4, 2.4F, 64, true, "Teleports you a short distance"},
    {"golden_apple", "Golden Apple", 4, 9.6F, 64, true, "Regeneration II 5 s, Absorption 2 minutes"},
    {"enchanted_golden_apple", "Enchanted Golden Apple", 4, 9.6F, 64, true,
     "Regeneration II 20 s, Absorption IV, Resistance and Fire Resistance 5 minutes"},
};

struct MiscData {
    const char* key;
    const char* name;
    int stack;
    int durability;
    const char* ability;
};

inline constexpr MiscData kMisc[] = {
    {"stick", "Stick", 64, 0, "Crafting material"},
    {"coal", "Coal", 64, 0, "Fuel: smelts 8 items"},
    {"charcoal", "Charcoal", 64, 0, "Fuel: smelts 8 items"},
    {"raw_iron", "Raw Iron", 64, 0, "Smelts into an iron ingot"},
    {"iron_ingot", "Iron Ingot", 64, 0, "Crafting material"},
    {"gold_ingot", "Gold Ingot", 64, 0, "Crafting material"},
    {"copper_ingot", "Copper Ingot", 64, 0, "Crafting material"},
    {"diamond", "Diamond", 64, 0, "Crafting material"},
    {"netherite_ingot", "Netherite Ingot", 64, 0, "Upgrades diamond gear at a smithing table"},
    {"emerald", "Emerald", 64, 0, "Villager currency"},
    {"redstone", "Redstone Dust", 64, 0, "Powers circuits"},
    {"lapis_lazuli", "Lapis Lazuli", 64, 0, "Enchanting and dye"},
    {"quartz", "Nether Quartz", 64, 0, "Crafting material"},
    {"flint", "Flint", 64, 0, "Makes arrows and flint and steel"},
    {"string", "String", 64, 0, "Makes bows and fishing rods"},
    {"feather", "Feather", 64, 0, "Fletches arrows"},
    {"bone", "Bone", 64, 0, "Tames wolves, makes bone meal"},
    {"gunpowder", "Gunpowder", 64, 0, "Makes TNT and fireworks"},
    {"arrow", "Arrow", 64, 0, "Ammunition for bows and crossbows"},
    {"bow", "Bow", 1, 384, "Fires arrows; hold to charge for up to 9 damage at full draw"},
    {"crossbow", "Crossbow", 1, 465, "Loaded once, fires at full power instantly"},
    {"trident", "Trident", 1, 250, "Melee 9 damage; can be thrown (8 damage)"},
    {"mace", "Mace", 1, 500, "Smash attack: damage grows with the distance fallen"},
    {"shield", "Shield", 1, 336, "Blocks attacks while right-click is held"},
    {"fishing_rod", "Fishing Rod", 1, 64, "Catches fish, treasure and junk"},
    {"flint_and_steel", "Flint and Steel", 1, 64, "Lights fires and portals"},
    {"bucket", "Bucket", 16, 0, "Picks up water, lava, milk"},
    {"water_bucket", "Water Bucket", 1, 0, "Places a water source"},
    {"lava_bucket", "Lava Bucket", 1, 0, "Places lava; fuel for 100 smelts"},
    {"ender_pearl", "Ender Pearl", 16, 0, "Throw it to teleport to where it lands (costs 5 health)"},
    {"snowball", "Snowball", 16, 0, "Throwable; knocks mobs back"},
    {"egg", "Egg", 16, 0, "Throwable; may hatch a chicken"},
    {"totem_of_undying", "Totem of Undying", 1, 0, "In hand: saves you from death once"},
    {"elytra", "Elytra", 1, 432, "Glide while falling; wear it on the chest"},
    {"compass", "Compass", 64, 0, "Points to the world spawn"},
    {"clock", "Clock", 64, 0, "Shows the time of day"},
    {"name_tag", "Name Tag", 64, 0, "Names a mob"},
    {"lead", "Lead", 64, 0, "Leashes mobs"},
    {"saddle", "Saddle", 1, 0, "Lets you ride horses and pigs"},
};

inline std::vector<ItemInfo> build_item_table() {
    std::vector<ItemInfo> items;
    int next_id = kFirstItemId;
    auto add = [&](ItemInfo info) {
        info.id = next_id++;
        items.push_back(std::move(info));
    };

    for (const TierData& t : kTiers) {
        const std::string prefix = t.prefix;
        const std::string title = t.title;
        const float bonus = t.sword_damage - 4.0F;   // 0 wood ... 4 netherite

        ItemInfo sword;
        sword.key = prefix + "_sword";
        sword.name = title + " Sword";
        sword.category = ItemCategory::Weapon;
        sword.max_stack = 1;
        sword.durability = t.durability;
        sword.tool = ToolKind::Sword;
        sword.tier = t.tier;
        sword.attack_damage = t.sword_damage;
        sword.attack_speed = 1.6F;
        sword.ability = "Sweeping attack; cuts cobweb and bamboo fast";
        add(sword);

        ItemInfo pickaxe;
        pickaxe.key = prefix + "_pickaxe";
        pickaxe.name = title + " Pickaxe";
        pickaxe.category = ItemCategory::Tool;
        pickaxe.max_stack = 1;
        pickaxe.durability = t.durability;
        pickaxe.tool = ToolKind::Pickaxe;
        pickaxe.tier = t.tier;
        pickaxe.attack_damage = 2.0F + bonus;
        pickaxe.attack_speed = 1.2F;
        pickaxe.mining_speed = t.speed;
        pickaxe.ability = "Mines stone, ores and metal; stone drops nothing without a pickaxe";
        add(pickaxe);

        ItemInfo axe;
        axe.key = prefix + "_axe";
        axe.name = title + " Axe";
        axe.category = ItemCategory::Tool;
        axe.max_stack = 1;
        axe.durability = t.durability;
        axe.tool = ToolKind::Axe;
        axe.tier = t.tier;
        axe.attack_damage = t.axe_damage;
        axe.attack_speed = t.axe_speed;
        axe.mining_speed = t.speed;
        axe.ability = "Chops wood fast; strips logs; can disable a shield";
        add(axe);

        ItemInfo shovel;
        shovel.key = prefix + "_shovel";
        shovel.name = title + " Shovel";
        shovel.category = ItemCategory::Tool;
        shovel.max_stack = 1;
        shovel.durability = t.durability;
        shovel.tool = ToolKind::Shovel;
        shovel.tier = t.tier;
        shovel.attack_damage = 2.5F + bonus;
        shovel.attack_speed = 1.0F;
        shovel.mining_speed = t.speed;
        shovel.ability = "Digs dirt, sand and gravel fast; makes paths on grass";
        add(shovel);

        ItemInfo hoe;
        hoe.key = prefix + "_hoe";
        hoe.name = title + " Hoe";
        hoe.category = ItemCategory::Tool;
        hoe.max_stack = 1;
        hoe.durability = t.durability;
        hoe.tool = ToolKind::Hoe;
        hoe.tier = t.tier;
        hoe.attack_damage = 1.0F;
        hoe.attack_speed = t.hoe_speed;
        hoe.mining_speed = t.speed;
        hoe.ability = "Tills dirt into farmland; mines leaves and hay fast";
        add(hoe);
    }

    ItemInfo shears;
    shears.key = "shears";
    shears.name = "Shears";
    shears.category = ItemCategory::Tool;
    shears.max_stack = 1;
    shears.durability = 238;
    shears.tool = ToolKind::Shears;
    shears.mining_speed = 15.0F;
    shears.ability = "Shears sheep; collects leaves, vines and cobweb";
    add(shears);

    static constexpr const char* kPieces[4] = {"helmet", "chestplate", "leggings", "boots"};
    static constexpr const char* kPieceTitles[4] = {"Helmet", "Chestplate", "Leggings", "Boots"};
    static constexpr int kPieceDurability[4] = {11, 16, 15, 13};
    static constexpr ArmorSlot kSlots[4] = {ArmorSlot::Head, ArmorSlot::Chest, ArmorSlot::Legs, ArmorSlot::Feet};
    for (const ArmorMaterial& m : kArmorMaterials) {
        for (int i = 0; i < 4; ++i) {
            ItemInfo armor;
            armor.key = std::string(m.prefix) + "_" + kPieces[i];
            armor.name = std::string(m.title) + " " + kPieceTitles[i];
            armor.category = ItemCategory::Armor;
            armor.max_stack = 1;
            armor.durability = m.durability_factor * kPieceDurability[i];
            armor.armor_slot = kSlots[i];
            armor.armor_points = m.points[i];
            armor.armor_toughness = m.toughness;
            armor.knockback_resistance = m.knockback;
            armor.ability = "Wear it to reduce damage";
            add(armor);
        }
    }
    ItemInfo turtle;
    turtle.key = "turtle_helmet";
    turtle.name = "Turtle Shell";
    turtle.category = ItemCategory::Armor;
    turtle.max_stack = 1;
    turtle.durability = 275;
    turtle.armor_slot = ArmorSlot::Head;
    turtle.armor_points = 2;
    turtle.ability = "Water Breathing for 10 s after leaving the water";
    add(turtle);

    for (const FoodData& f : kFoods) {
        ItemInfo food;
        food.key = f.key;
        food.name = f.name;
        food.category = ItemCategory::Food;
        food.max_stack = f.stack;
        food.food = f.food;
        food.saturation = f.saturation;
        food.always_edible = f.always;
        food.ability = f.ability;
        add(food);
    }

    for (const MiscData& m : kMisc) {
        ItemInfo misc;
        misc.key = m.key;
        misc.name = m.name;
        misc.category = ItemCategory::Misc;
        misc.max_stack = m.stack;
        misc.durability = m.durability;
        misc.ability = m.ability;
        if (misc.key == "trident") { misc.attack_damage = 9.0F; misc.attack_speed = 1.1F; }
        if (misc.key == "elytra") { misc.armor_slot = ArmorSlot::Chest; misc.category = ItemCategory::Armor; }
        if (misc.key == "mace") { misc.attack_damage = 6.0F; misc.attack_speed = 0.6F; }
        add(misc);
    }
    return items;
}

}  // namespace detail

inline const std::vector<ItemInfo>& all_items() {
    static const std::vector<ItemInfo> table = detail::build_item_table();
    return table;
}

inline const ItemInfo* find_item(int id) {
    if (id < kFirstItemId) return nullptr;
    const std::size_t index = static_cast<std::size_t>(id - kFirstItemId);
    const auto& table = all_items();
    return index < table.size() ? &table[index] : nullptr;
}

inline const ItemInfo* find_item_by_key(std::string_view key) {
    for (const ItemInfo& item : all_items()) {
        if (item.key == key) return &item;
    }
    return nullptr;
}

// ---- Food -------------------------------------------------------------------

// Seconds of Regeneration II that eating the item gives.
inline float food_regeneration_seconds(const ItemInfo& item) {
    if (item.key == "golden_apple") return 5.0F;
    if (item.key == "enchanted_golden_apple") return 20.0F;
    return 0.0F;
}

// Eating takes 1.6 seconds, dried kelp half of that.
inline float eating_seconds(const ItemInfo& item) { return item.key == "dried_kelp" ? 0.8F : 1.6F; }

// ---- Tools and blocks -------------------------------------------------------

inline ToolKind preferred_tool(Block block) {
    switch (block) {
        case Block::Stone:
        case Block::Cobblestone:
        case Block::Furnace:
        case Block::CoalOre:
        case Block::IronOre: return ToolKind::Pickaxe;
        case Block::Dirt:
        case Block::Grass:
        case Block::Sand:
        case Block::Gravel:
        case Block::Farmland:
        case Block::DirtPath: return ToolKind::Shovel;
        case Block::Wood:
        case Block::Planks:
        case Block::CraftingTable:
        case Block::StrippedLog: return ToolKind::Axe;
        case Block::Leaves: return ToolKind::Hoe;
        case Block::Bedrock:
        case Block::Air:
        case Block::Water: break;
    }
    return ToolKind::None;
}

// How good a pickaxe is: wood and gold 1, stone 2, iron 3, diamond and netherite 4.
inline int mining_level_of(Tier tier) {
    switch (tier) {
        case Tier::None: return 0;
        case Tier::Wood:
        case Tier::Gold: return 1;
        case Tier::Stone: return 2;
        case Tier::Iron: return 3;
        case Tier::Diamond:
        case Tier::Netherite: return 4;
    }
    return 0;
}

// Pickaxe level a block needs before it gives anything (0 = no tool needed).
inline int required_pickaxe_level(Block block) {
    switch (block) {
        case Block::Stone:
        case Block::Cobblestone:
        case Block::Furnace:
        case Block::CoalOre: return 1;
        case Block::IronOre: return 2;
        default: break;
    }
    return 0;
}

inline bool needs_pickaxe_to_drop(Block block) { return required_pickaxe_level(block) > 0; }

// True when the held item can harvest the block (it drops something).
inline bool drops_block(Block block, const ItemInfo* held) {
    const int need = required_pickaxe_level(block);
    if (need == 0) return true;
    return held != nullptr && held->tool == ToolKind::Pickaxe && mining_level_of(held->tier) >= need;
}

inline float mining_multiplier(const ItemInfo* held, Block block) {
    if (held == nullptr || held->tool == ToolKind::None) return 1.0F;
    if (held->tool == ToolKind::Shears) return block == Block::Leaves ? held->mining_speed : 1.0F;
    return held->tool == preferred_tool(block) ? held->mining_speed : 1.0F;
}

// Seconds to break `block` while holding `held` (nullptr = bare hand), like the
// game: hardness * 1.5 / speed, or hardness * 5 / speed when the block needs a
// tool that is not held. Unbreakable blocks return -1.
inline float break_time_with(Block block, const ItemInfo* held) {
    const float hardness = block_hardness(block);
    if (hardness < 0.0F) return -1.0F;
    const float speed = mining_multiplier(held, block);
    const float factor = drops_block(block, held) ? 1.5F : 5.0F;
    return hardness * factor / speed;
}

// Durability bookkeeping: `damage` counts uses so far.
inline int worn_damage(int damage, int uses = 1) { return damage + uses; }
inline bool is_broken(const ItemInfo& item, int damage) { return item.durability > 0 && damage >= item.durability; }

// Vanilla armor formula: damage after armor points and toughness.
inline float damage_after_armor(float damage, float armor, float toughness) {
    if (damage <= 0.0F) return 0.0F;
    const float defence = std::fmin(20.0F, std::fmax(armor / 5.0F, armor - damage / (2.0F + toughness / 4.0F)));
    return damage * (1.0F - defence / 25.0F);
}

// ---- Tooltips ---------------------------------------------------------------

inline std::string format_stat(float value) {
    std::ostringstream out;
    const float rounded = std::round(value);
    if (std::fabs(value - rounded) < 0.0001F) {
        out << static_cast<int>(rounded);
    } else {
        out.setf(std::ios::fixed);
        out.precision(1);
        out << value;
    }
    return out.str();
}

// Lines for the inventory tooltip. `damage` = uses so far.
inline std::vector<std::string> item_tooltip(const ItemInfo& item, int damage) {
    std::vector<std::string> lines;
    lines.push_back(item.name);
    if (item.category == ItemCategory::Weapon || item.category == ItemCategory::Tool || item.attack_damage > 1.0F) {
        lines.push_back("Attack damage: " + format_stat(item.attack_damage) + "  speed " + format_stat(item.attack_speed));
    }
    if (item.category == ItemCategory::Tool && item.mining_speed > 1.0F) {
        lines.push_back("Mining speed: " + format_stat(item.mining_speed));
    }
    if (item.category == ItemCategory::Armor) {
        lines.push_back("Armor: " + std::to_string(item.armor_points) +
                        (item.armor_toughness > 0.0F ? "  toughness " + format_stat(item.armor_toughness) : std::string()));
    }
    if (item.category == ItemCategory::Food) {
        lines.push_back("Food: " + std::to_string(item.food) + "  saturation " + format_stat(item.saturation));
    }
    if (item.durability > 0) {
        lines.push_back("Durability: " + std::to_string(std::max(0, item.durability - damage)) + "/" + std::to_string(item.durability));
    }
    if (!item.ability.empty()) lines.push_back(item.ability);
    return lines;
}

}  // namespace minecpp
