#include "block_inventory.hpp"
#include "commands.hpp"
#include "crafting.hpp"
#include "daytime.hpp"
#include "elytra.hpp"
#include "item_entity.hpp"
#include "mobs.hpp"
#include "projectiles.hpp"
#include "font.hpp"
#include "fluid.hpp"
#include "effects.hpp"
#include "furnace.hpp"
#include "gamemode.hpp"
#include "item_data.hpp"
#include "png.hpp"
#include "player_save.hpp"
#include "png_write.hpp"
#include "survival.hpp"
#include "tool_use.hpp"

#include <cmath>
#include <iostream>
#include <map>
#include <stdexcept>
#include <string>

using namespace minecpp;

#define CHECK(expression) do { if (!(expression)) throw std::runtime_error("Test failed: " #expression); } while (false)

int main() {
    // Game modes.
    {
        GameMode mode = GameMode::Survival;
        CHECK(parse_game_mode("Creative", mode) && mode == GameMode::Creative);
        CHECK(parse_game_mode("sp", mode) && mode == GameMode::Spectator);
        CHECK(parse_game_mode("2", mode) && mode == GameMode::Adventure);
        CHECK(parse_game_mode("S", mode) && mode == GameMode::Survival);
        CHECK(!parse_game_mode("", mode) && !parse_game_mode("hardcore", mode) && !parse_game_mode("4", mode));
        CHECK(mode == GameMode::Survival);   // untouched on failure

        CHECK(next_game_mode(GameMode::Survival) == GameMode::Creative);
        CHECK(next_game_mode(GameMode::Creative) == GameMode::Adventure);
        CHECK(next_game_mode(GameMode::Adventure) == GameMode::Spectator);
        CHECK(next_game_mode(GameMode::Spectator) == GameMode::Survival);

        for (const GameMode m : {GameMode::Survival, GameMode::Creative, GameMode::Adventure, GameMode::Spectator}) {
            GameMode back = GameMode::Creative;
            CHECK(parse_game_mode(game_mode_name(m), back) && back == m);
        }

        const GameModeRules survival = rules_for(GameMode::Survival);
        CHECK(survival.can_break && survival.can_place && !survival.instant_break && !survival.can_fly &&
              survival.uses_health && !survival.invulnerable && !survival.infinite_blocks);
        const GameModeRules creative = rules_for(GameMode::Creative);
        CHECK(creative.can_break && creative.can_place && creative.instant_break && creative.can_fly &&
              creative.invulnerable && creative.infinite_blocks && !creative.no_clip && !creative.uses_health);
        const GameModeRules adventure = rules_for(GameMode::Adventure);
        CHECK(!adventure.can_break && !adventure.can_place && adventure.uses_health && !adventure.can_fly);
        const GameModeRules spectator = rules_for(GameMode::Spectator);
        CHECK(!spectator.can_break && !spectator.can_place && spectator.no_clip && spectator.can_fly &&
              spectator.invulnerable && !spectator.shows_hotbar);
    }

    // Falling, breaking time, health and drowning.
    {
        CHECK(fall_damage(0.0F) == 0.0F && fall_damage(3.0F) == 0.0F);
        CHECK(fall_damage(3.2F) == 1.0F && fall_damage(4.0F) == 1.0F && fall_damage(10.0F) == 7.0F);
        CHECK(fall_damage(23.0F) == 20.0F);

        CHECK(std::fabs(break_seconds(Block::Stone) - 2.25F) < 1e-5F);
        CHECK(std::fabs(break_seconds(Block::Dirt) - 0.75F) < 1e-5F);
        CHECK(std::fabs(break_seconds(Block::Stone, 3.0F) - 0.75F) < 1e-5F);
        CHECK(break_seconds(Block::Bedrock) < 0.0F);
        CHECK(break_seconds(Block::Air) == 0.0F);

        Vitals v;
        CHECK(v.health == 20.0F && !v.dead());
        CHECK(v.damage(5.0F) == 5.0F && v.health == 15.0F);
        v.heal(100.0F);
        CHECK(v.health == 20.0F);
        CHECK(v.damage(-3.0F) == 0.0F && v.health == 20.0F);
        CHECK(v.damage(100.0F) == 20.0F && v.dead());
        CHECK(v.damage(1.0F) == 0.0F);
        v.reset();
        CHECK(v.health == 20.0F && v.air == kMaxAirSeconds);

        // Holding breath for 15 s costs nothing; then one heart per second.
        float taken = 0.0F;
        for (int i = 0; i < 60; ++i) taken += v.tick_air(true, 0.25F);   // 15 s
        CHECK(taken == 0.0F && v.air < 0.001F);
        taken += v.tick_air(true, 0.5F);
        CHECK(taken == 0.0F);
        taken += v.tick_air(true, 0.5F);
        CHECK(taken == 2.0F && v.health == 18.0F);
        taken += v.tick_air(true, 2.0F);                                  // two more seconds
        CHECK(taken == 6.0F && v.health == 14.0F);
        // Surfacing refills the air and stops the damage.
        for (int i = 0; i < 20; ++i) (void)v.tick_air(false, 0.1F);
        CHECK(v.air == kMaxAirSeconds && v.drown_timer == 0.0F && v.health == 14.0F);

        FallTracker fall;
        CHECK(fall.update(20.0F, true, false, false) == 0.0F);    // standing
        CHECK(fall.update(25.0F, false, false, false) == 0.0F);   // jumped up
        CHECK(fall.update(20.5F, false, false, false) == 0.0F);   // coming down
        CHECK(std::fabs(fall.update(20.0F, true, false, false) - 5.0F) < 1e-5F);   // peak 25 -> 20
        CHECK(fall.update(20.0F, true, false, false) == 0.0F);    // second frame on the ground
        // Water cancels the fall.
        (void)fall.update(40.0F, false, false, false);
        (void)fall.update(30.0F, false, true, false);
        CHECK(fall.update(10.0F, true, false, false) == 0.0F);
        // Flying cancels it too.
        (void)fall.update(50.0F, false, false, false);
        (void)fall.update(45.0F, false, false, true);
        CHECK(fall.update(44.0F, true, false, false) == 0.0F);
    }

    // Block inventory.
    {
        BlockInventory inv;
        CHECK(inv.at(0).empty());
        CHECK(inv.add(Block::Stone, 10) == 0);
        CHECK(inv.at(0).block == Block::Stone && inv.at(0).count == 10);
        CHECK(inv.add(Block::Stone, 60) == 0);                       // tops up slot 0, spills into slot 1
        CHECK(inv.at(0).count == 64 && inv.at(1).block == Block::Stone && inv.at(1).count == 6);
        CHECK(inv.add(Block::Dirt, 1) == 0 && inv.at(2).block == Block::Dirt);
        CHECK(inv.count_of(Block::Stone) == 70);
        CHECK(inv.find_in_hotbar(Block::Dirt) == 2 && inv.find_in_hotbar(Block::Sand) == -1);
        CHECK(inv.add(Block::Air, 5) == 0 && inv.add(Block::Sand, 0) == 0);

        CHECK(inv.take_one(2) && inv.at(2).empty());
        CHECK(!inv.take_one(2));
        const BlockSlot one = inv.drop(0, false);
        CHECK(one.block == Block::Stone && one.count == 1 && inv.at(0).count == 63);
        const BlockSlot all = inv.drop(0, true);
        CHECK(all.count == 63 && inv.at(0).empty());
        CHECK(inv.drop(0, true).empty());

        inv.set(40, Block::Wood, 5);                                  // clamped to the last slot
        CHECK(inv.at(35).block == Block::Wood && inv.at(35).count == 5);
        inv.set(35, Block::Wood, 500);
        CHECK(inv.at(35).count == 64);
        inv.set(35, Block::Wood, 0);
        CHECK(inv.at(35).empty());
        inv.set(3, Block::Sand, 2);
        inv.swap(3, 1);
        CHECK(inv.at(1).block == Block::Sand && inv.at(3).block == Block::Stone);

        // Overflow is reported.
        BlockInventory full;
        for (int i = 0; i < BlockInventory::kSlots; ++i) full.set(i, Block::Dirt, 64);
        CHECK(full.add(Block::Dirt, 5) == 5);
        CHECK(full.add(Block::Stone, 3) == 3);
        full.clear();
        CHECK(full.add(Block::Stone, 64 * 36 + 9) == 9);
        CHECK(full.count_of(Block::Stone) == 64 * 36);
    }


    // Item table: vanilla numbers.
    {
        const auto& items = all_items();
        CHECK(items.size() > 100);
        for (std::size_t i = 0; i < items.size(); ++i) {
            CHECK(items[i].id == kFirstItemId + static_cast<int>(i));
            CHECK(find_item(items[i].id) == &items[i]);
            CHECK(!items[i].key.empty() && !items[i].name.empty() && items[i].max_stack >= 1);
            for (std::size_t j = i + 1; j < items.size(); ++j) CHECK(items[i].key != items[j].key);
        }
        CHECK(find_item(0) == nullptr && find_item(7) == nullptr && find_item(kFirstItemId + 100000) == nullptr);
        CHECK(find_item_by_key("nope") == nullptr);

        const ItemInfo* sword = find_item_by_key("diamond_sword");
        CHECK(sword != nullptr && sword->attack_damage == 7.0F && sword->durability == 1561 && sword->max_stack == 1);
        CHECK(find_item_by_key("wooden_sword")->attack_damage == 4.0F);
        CHECK(find_item_by_key("stone_sword")->attack_damage == 5.0F);
        CHECK(find_item_by_key("iron_sword")->attack_damage == 6.0F);
        CHECK(find_item_by_key("golden_sword")->attack_damage == 4.0F && find_item_by_key("golden_sword")->durability == 32);
        CHECK(find_item_by_key("netherite_sword")->attack_damage == 8.0F && find_item_by_key("netherite_sword")->durability == 2031);
        CHECK(find_item_by_key("wooden_pickaxe")->attack_damage == 2.0F && find_item_by_key("diamond_pickaxe")->attack_damage == 5.0F);
        CHECK(find_item_by_key("netherite_pickaxe")->attack_damage == 6.0F);
        CHECK(find_item_by_key("wooden_shovel")->attack_damage == 2.5F && find_item_by_key("diamond_shovel")->attack_damage == 5.5F);
        CHECK(find_item_by_key("wooden_axe")->attack_damage == 7.0F && find_item_by_key("iron_axe")->attack_damage == 9.0F);
        CHECK(find_item_by_key("netherite_axe")->attack_damage == 10.0F);
        CHECK(find_item_by_key("diamond_hoe")->attack_speed == 4.0F && find_item_by_key("stone_hoe")->attack_speed == 2.0F);
        CHECK(find_item_by_key("golden_pickaxe")->mining_speed == 12.0F && find_item_by_key("iron_pickaxe")->mining_speed == 6.0F);
        CHECK(find_item_by_key("shears")->durability == 238);
        CHECK(find_item_by_key("bow")->durability == 384 && find_item_by_key("trident")->attack_damage == 9.0F);

        const ItemInfo* chest = find_item_by_key("diamond_chestplate");
        CHECK(chest != nullptr && chest->armor_points == 8 && chest->armor_toughness == 2.0F && chest->durability == 528);
        CHECK(chest->armor_slot == ArmorSlot::Chest);
        CHECK(find_item_by_key("leather_helmet")->durability == 55 && find_item_by_key("iron_boots")->durability == 195);
        CHECK(find_item_by_key("netherite_helmet")->durability == 407 && find_item_by_key("netherite_helmet")->knockback_resistance == 0.1F);
        CHECK(find_item_by_key("golden_leggings")->armor_points == 3 && find_item_by_key("chainmail_leggings")->armor_points == 4);
        CHECK(find_item_by_key("turtle_helmet")->armor_slot == ArmorSlot::Head);
        int armor_total = 0;
        for (const char* piece : {"helmet", "chestplate", "leggings", "boots"}) {
            armor_total += find_item_by_key(std::string("diamond_") + piece)->armor_points;
        }
        CHECK(armor_total == 20);                                  // a full diamond set is 20 armor points

        const ItemInfo* steak = find_item_by_key("cooked_beef");
        CHECK(steak != nullptr && steak->food == 8 && steak->saturation == 12.8F && steak->category == ItemCategory::Food);
        CHECK(find_item_by_key("golden_apple")->always_edible && !find_item_by_key("apple")->always_edible);
        CHECK(find_item_by_key("bread")->food == 5 && find_item_by_key("golden_carrot")->saturation == 14.4F);
        CHECK(find_item_by_key("mushroom_stew")->max_stack == 1);
        CHECK(find_item_by_key("ender_pearl")->max_stack == 16);

        // Tools and blocks.
        const ItemInfo* wooden_pickaxe = find_item_by_key("wooden_pickaxe");
        const ItemInfo* diamond_pickaxe = find_item_by_key("diamond_pickaxe");
        const ItemInfo* iron_shovel = find_item_by_key("iron_shovel");
        CHECK(preferred_tool(Block::Stone) == ToolKind::Pickaxe && preferred_tool(Block::Wood) == ToolKind::Axe);
        CHECK(preferred_tool(Block::Dirt) == ToolKind::Shovel && preferred_tool(Block::Bedrock) == ToolKind::None);
        CHECK(std::fabs(break_time_with(Block::Stone, nullptr) - 7.5F) < 1e-4F);              // stone by hand: 7.5 s
        CHECK(std::fabs(break_time_with(Block::Stone, wooden_pickaxe) - 1.125F) < 1e-4F);
        CHECK(std::fabs(break_time_with(Block::Stone, diamond_pickaxe) - 0.28125F) < 1e-4F);
        CHECK(std::fabs(break_time_with(Block::Dirt, nullptr) - 0.75F) < 1e-4F);
        CHECK(std::fabs(break_time_with(Block::Dirt, iron_shovel) - 0.125F) < 1e-4F);
        CHECK(std::fabs(break_time_with(Block::Dirt, wooden_pickaxe) - 0.75F) < 1e-4F);       // wrong tool: no bonus
        CHECK(break_time_with(Block::Bedrock, diamond_pickaxe) < 0.0F);
        CHECK(std::fabs(break_time_with(Block::Leaves, find_item_by_key("shears")) - 0.02F) < 1e-4F);
        CHECK(drops_block(Block::Dirt, nullptr) && !drops_block(Block::Stone, nullptr));
        CHECK(!drops_block(Block::Stone, iron_shovel) && drops_block(Block::Stone, wooden_pickaxe));

        // Wear.
        CHECK(!is_broken(*wooden_pickaxe, 58) && is_broken(*wooden_pickaxe, 59));
        CHECK(worn_damage(10, 2) == 12);

        // Armor formula: defence = clamp(armor - damage / (2 + toughness / 4), armor / 5, 20); damage * (1 - defence / 25).
        CHECK(std::fabs(damage_after_armor(10.0F, 0.0F, 0.0F) - 10.0F) < 1e-4F);
        CHECK(std::fabs(damage_after_armor(10.0F, 20.0F, 0.0F) - 4.0F) < 1e-4F);      // 20 - 5 = 15 -> 60% off
        CHECK(std::fabs(damage_after_armor(1.0F, 20.0F, 0.0F) - 0.22F) < 1e-4F);      // 19.5 -> 78% off
        CHECK(std::fabs(damage_after_armor(10.0F, 8.0F, 0.0F) - 8.8F) < 1e-4F);       // 8 - 5 = 3 -> 12% off
        CHECK(std::fabs(damage_after_armor(10.0F, 20.0F, 8.0F) - 3.0F) < 1e-4F);      // toughness 8: 20 - 2.5 = 17.5 -> 70% off
        CHECK(std::fabs(damage_after_armor(100.0F, 20.0F, 0.0F) - 84.0F) < 1e-3F);    // armor / 5 floor: 4 -> 16% off
        CHECK(damage_after_armor(0.0F, 10.0F, 0.0F) == 0.0F);

        // Tooltips.
        const auto tip = item_tooltip(*sword, 61);
        CHECK(tip[0] == "Diamond Sword");
        CHECK(tip[1] == "Attack damage: 7  speed 1.6");
        CHECK(tip[2] == "Durability: 1500/1561");
        const auto food_tip = item_tooltip(*steak, 0);
        CHECK(food_tip[1] == "Food: 8  saturation 12.8");
        const auto armor_tip = item_tooltip(*chest, 0);
        CHECK(armor_tip[1] == "Armor: 8  toughness 2");
        CHECK(format_stat(2.5F) == "2.5" && format_stat(3.0F) == "3" && format_stat(0.8F) == "0.8");
    }

    // Items in the inventory.
    {
        const int pickaxe = find_item_by_key("iron_pickaxe")->id;
        const int pearl = find_item_by_key("ender_pearl")->id;
        const int bread = find_item_by_key("bread")->id;
        BlockInventory inv;
        CHECK(inv.add_item(pickaxe, 1) == 0 && inv.add_item(pickaxe, 1) == 0);
        CHECK(inv.at(0).item == pickaxe && inv.at(1).item == pickaxe);       // tools never stack
        CHECK(inv.at(0).count == 1 && inv.at(0).is_item() && inv.at(0).info()->key == "iron_pickaxe");
        CHECK(inv.add_item(pearl, 20) == 0);
        CHECK(inv.at(2).count == 16 && inv.at(3).count == 4);                // stack of 16
        CHECK(inv.add_item(bread, 70) == 0 && inv.at(4).count == 64 && inv.at(5).count == 6);
        CHECK(inv.count_of_item(bread) == 70 && inv.count_of(Block::Stone) == 0);
        CHECK(inv.find_in_hotbar(Block::Stone) == -1);

        // Blocks and items of different kinds do not merge.
        CHECK(inv.add(Block::Stone, 5) == 0 && inv.at(6).block == Block::Stone && inv.at(6).item == 0);
        CHECK(!inv.at(6).same_kind(inv.at(4)) && inv.at(4).same_kind(inv.at(5)));

        // Wear: a worn tool is not merged with a new one and breaks after its durability.
        BlockInventory wear;
        wear.set_slot(0, make_item_slot(find_item_by_key("wooden_pickaxe")->id, 1));
        for (int i = 0; i < 58; ++i) CHECK(!wear.wear(0));
        CHECK(wear.at(0).damage == 58 && !wear.at(0).empty());
        CHECK(wear.wear(0) && wear.at(0).empty());                           // the 59th use breaks it
        CHECK(!wear.wear(0));                                                // nothing to wear
        wear.set(1, Block::Stone, 10);
        CHECK(!wear.wear(1) && wear.at(1).count == 10);                      // blocks do not wear

        // Dropping keeps the item and its wear.
        BlockInventory drops;
        drops.set_slot(0, make_item_slot(pickaxe, 1, 17));
        const BlockSlot dropped = drops.drop(0, false);
        CHECK(dropped.item == pickaxe && dropped.damage == 17 && dropped.count == 1 && drops.at(0).empty());

        // Count clamps to the item's stack size.
        BlockInventory clamped;
        clamped.set_slot(0, make_item_slot(pickaxe, 5));
        CHECK(clamped.at(0).count == 1);
        clamped.set_slot(1, make_item_slot(bread, 500));
        CHECK(clamped.at(1).count == 64);
        BlockSlot nothing;
        nothing.item = bread;       // count 0
        clamped.set_slot(2, nothing);
        CHECK(clamped.at(2).empty());

        // Overflow of items is reported.
        BlockInventory full;
        for (int i = 0; i < BlockInventory::kSlots; ++i) full.set_slot(i, make_item_slot(pickaxe, 1));
        CHECK(full.add_item(pickaxe, 1) == 1 && full.add(Block::Dirt, 3) == 3);
    }


    // Hunger and regeneration.
    {
        Hunger h;
        Vitals v;
        CHECK(h.food == 20.0F && h.saturation == 5.0F && !h.can_eat(false) && h.can_eat(true));
        // 4 exhaustion uses 1 saturation first.
        h.add_exhaustion(4.0F);
        CHECK(h.tick(v, 0.0F) == 0.0F && h.saturation == 4.0F && h.food == 20.0F && h.exhaustion == 0.0F);
        h.add_exhaustion(-5.0F);
        CHECK(h.exhaustion == 0.0F);                       // negative amounts are ignored
        h.saturation = 0.0F;
        h.add_exhaustion(9.0F);                             // two food points and 1 left over
        (void)h.tick(v, 0.0F);
        CHECK(h.food == 18.0F && std::fabs(h.exhaustion - 1.0F) < 1e-5F);
        CHECK(h.can_eat(false));

        // Eating: food caps at 20, saturation never exceeds food.
        h.eat(8, 12.8F);
        CHECK(h.food == 20.0F && h.saturation == 12.8F);
        h.eat(4, 100.0F);
        CHECK(h.food == 20.0F && h.saturation == 20.0F);
        h.eat(-3, -1.0F);
        CHECK(h.food == 20.0F && h.saturation == 20.0F);

        // Natural healing: one point per 4 seconds at 18+ food, costing exhaustion.
        Hunger healing;
        healing.saturation = 0.0F;
        Vitals hurt;
        hurt.health = 10.0F;
        for (int i = 0; i < 15; ++i) (void)healing.tick(hurt, 0.25F);   // 3.75 s
        CHECK(hurt.health == 10.0F);
        (void)healing.tick(hurt, 0.25F);                                // 4 s
        CHECK(hurt.health == 11.0F && std::fabs(healing.exhaustion - 6.0F) < 1e-5F);
        // At 17 food there is no healing.
        Hunger low;
        low.food = 17.0F;
        low.saturation = 0.0F;
        Vitals low_vitals;
        low_vitals.health = 10.0F;
        for (int i = 0; i < 40; ++i) (void)low.tick(low_vitals, 0.25F);
        CHECK(low_vitals.health == 10.0F);

        // Starvation: one point every 4 seconds, stops at one point.
        Hunger starving;
        starving.food = 0.0F;
        starving.saturation = 0.0F;
        Vitals weak;
        weak.health = 3.0F;
        float damage = 0.0F;
        for (int i = 0; i < 16; ++i) damage += starving.tick(weak, 0.25F);   // 4 s
        CHECK(damage == 1.0F && weak.health == 2.0F);
        for (int i = 0; i < 80; ++i) damage += starving.tick(weak, 0.25F);   // 20 s more
        CHECK(weak.health == 1.0F && damage == 2.0F);

        // Regeneration II heals one point per 1.25 s for its duration.
        Vitals regen;
        regen.health = 5.0F;
        regen.add_regeneration(5.0F);
        for (int i = 0; i < 20; ++i) regen.tick_regeneration(0.25F);        // 5 s
        CHECK(regen.health == 9.0F && regen.regen_remaining == 0.0F);
        regen.tick_regeneration(1.0F);
        CHECK(regen.health == 9.0F);
        regen.add_regeneration(2.0F);
        regen.add_regeneration(1.0F);                                       // the longer one stays
        CHECK(regen.regen_remaining == 2.0F);
        regen.reset();
        CHECK(regen.regen_remaining == 0.0F && regen.health == kMaxHealth);

        CHECK(food_regeneration_seconds(*find_item_by_key("golden_apple")) == 5.0F);
        CHECK(food_regeneration_seconds(*find_item_by_key("enchanted_golden_apple")) == 20.0F);
        CHECK(food_regeneration_seconds(*find_item_by_key("apple")) == 0.0F);
        CHECK(eating_seconds(*find_item_by_key("dried_kelp")) == 0.8F && eating_seconds(*find_item_by_key("bread")) == 1.6F);
    }

    // Worn armor.
    {
        auto piece = [](const char* key, int damage = 0) { return make_item_slot(find_item_by_key(key)->id, 1, damage); };
        ArmorSet armor;
        CHECK(armor.points() == 0 && armor.toughness() == 0.0F && armor.reduce(10.0F) == 10.0F);
        CHECK(ArmorSet::slot_for(piece("diamond_helmet")) == 0 && ArmorSet::slot_for(piece("diamond_chestplate")) == 1);
        CHECK(ArmorSet::slot_for(piece("diamond_leggings")) == 2 && ArmorSet::slot_for(piece("diamond_boots")) == 3);
        CHECK(ArmorSet::slot_for(piece("diamond_pickaxe")) == -1 && ArmorSet::slot_for(BlockSlot{}) == -1);
        BlockSlot stone;
        stone.block = Block::Stone;
        stone.count = 1;
        CHECK(ArmorSet::slot_for(stone) == -1);

        // A pickaxe does not fit; it comes back unchanged.
        const BlockSlot rejected = armor.equip(piece("diamond_pickaxe"));
        CHECK(rejected.item == piece("diamond_pickaxe").item && armor.points() == 0);

        CHECK(armor.equip(piece("diamond_helmet", 5)).empty());
        CHECK(armor.points() == 3 && armor.toughness() == 2.0F && armor.at(0).damage == 5);
        CHECK(armor.equip(piece("diamond_chestplate")).empty());
        CHECK(armor.equip(piece("diamond_leggings")).empty());
        CHECK(armor.equip(piece("diamond_boots")).empty());
        CHECK(armor.points() == 20 && armor.toughness() == 8.0F);
        CHECK(std::fabs(armor.reduce(10.0F) - 3.0F) < 1e-4F);        // 70% off

        // Swapping returns the old piece (with its wear).
        const BlockSlot old = armor.equip(piece("iron_helmet"));
        CHECK(old.item == piece("diamond_helmet").item && old.damage == 5);
        CHECK(armor.points() == 19 && armor.toughness() == 6.0F);
        const BlockSlot taken = armor.take(0);
        CHECK(taken.item == piece("iron_helmet").item && armor.at(0).empty() && armor.points() == 17);
        CHECK(armor.take(0).empty());
        armor.clear();
        CHECK(armor.points() == 0);

        // The count is always one piece.
        BlockSlot many = piece("leather_boots");
        many.count = 3;
        (void)armor.equip(many);
        CHECK(armor.at(3).count == 1 && armor.points() == 1);
    }

    // Font.
    {
        for (char c = 'A'; c <= 'Z'; ++c) CHECK(!glyph_for(c).blank());
        for (char c = '0'; c <= '9'; ++c) CHECK(!glyph_for(c).blank());
        CHECK(glyph_for(' ').blank());
        CHECK(glyph_for('a').on == glyph_for('A').on);
        CHECK(glyph_for('\x01').on == glyph_for('?').on);
        CHECK(glyph_for(static_cast<char>(0xC3)).on == glyph_for('?').on);   // non-ASCII byte
        for (const char c : std::string(".,:;-+=/()[]!?%_*'<>#|")) CHECK(!glyph_for(c).blank());
        // Every letter and digit looks different from the others.
        const std::string shown = "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789";
        for (std::size_t i = 0; i < shown.size(); ++i) {
            for (std::size_t j = i + 1; j < shown.size(); ++j) {
                CHECK(glyph_for(shown[i]).on != glyph_for(shown[j]).on);
            }
        }
        CHECK(glyph_for('1').pixel(1, 0) && !glyph_for('1').pixel(0, 0));
        CHECK(!glyph_for('A').pixel(-1, 0) && !glyph_for('A').pixel(0, 5));
        CHECK(text_width("") == 0 && text_width("A") == 3 && text_width("AB") == 7 && text_width("ABC") == 11);
    }

    // PNG writer round trip through the decoder.
    {
        const int w = 3;
        const int h = 2;
        std::vector<std::uint8_t> rgba;
        for (int y = 0; y < h; ++y) {
            for (int x = 0; x < w; ++x) {
                rgba.push_back(static_cast<std::uint8_t>(x * 40 + 10));
                rgba.push_back(static_cast<std::uint8_t>(y * 100 + 5));
                rgba.push_back(static_cast<std::uint8_t>(200 - x));
                rgba.push_back(static_cast<std::uint8_t>(y == 0 ? 255 : 128));
            }
        }
        const Image back = decode_png(encode_png_rgba(w, h, rgba));
        CHECK(back.width == w && back.height == h && back.rgba == rgba);

        // flip_vertical turns bottom-up data (OpenGL) into top-down.
        const Image flipped = decode_png(encode_png_rgba(w, h, rgba, true));
        CHECK(flipped.pixel(0, 0)[1] == 105 && flipped.pixel(0, 1)[1] == 5);

        bool threw = false;
        try { (void)encode_png_rgba(w, h, std::vector<std::uint8_t>(5)); } catch (const std::exception&) { threw = true; }
        CHECK(threw);
        threw = false;
        try { (void)encode_png_rgba(0, 2, {}); } catch (const std::exception&) { threw = true; }
        CHECK(threw);

        // A larger image so the compressor really has work to do.
        std::vector<std::uint8_t> big(64 * 48 * 4);
        for (std::size_t i = 0; i < big.size(); ++i) big[i] = static_cast<std::uint8_t>((i * 7U) ^ (i >> 3U));
        const Image big_back = decode_png(encode_png_rgba(64, 48, big));
        CHECK(big_back.rgba == big);
    }

    // Crafting.
    {
        const CraftingBook book = CraftingBook::vanilla();
        CHECK(book.size() > 10);
        const BlockSlot plank = make_block_slot(Block::Planks, 1);
        const int stick = find_item_by_key("stick")->id;
        CraftGrid grid{};
        CHECK(book.match(grid).empty());
        grid[4].block = Block::Wood;
        grid[4].count = 1;
        BlockSlot out = book.match(grid);
        CHECK(!out.empty() && out.block == Block::Planks && out.item == 0 && out.count == 4);   // log -> 4 planks anywhere in the grid
        CraftingBook::consume(grid);
        CHECK(grid[4].empty());

        grid = CraftGrid{};
        grid[0] = plank;
        grid[3] = plank;
        out = book.match(grid);
        CHECK(out.item == stick && out.count == 4);
        grid[3] = BlockSlot{};
        grid[7] = plank;       // two planks apart: no recipe
        CHECK(book.match(grid).empty());

        // Wooden pickaxe.
        grid = CraftGrid{};
        grid[0] = plank;
        grid[1] = plank;
        grid[2] = plank;
        grid[4] = make_item_slot(stick, 1);
        grid[7] = make_item_slot(stick, 1);
        out = book.match(grid);
        CHECK(!out.empty() && out.item == find_item_by_key("wooden_pickaxe")->id && out.count == 1);

        // Mirrored axe.
        grid = CraftGrid{};
        grid[1] = plank;
        grid[2] = plank;
        grid[4] = plank;
        grid[5] = make_item_slot(stick, 1);
        grid[8] = make_item_slot(stick, 1);
        CHECK(book.match(grid).item == find_item_by_key("wooden_axe")->id);
        grid[1] = plank;
        grid[0] = plank;       // an extra ingredient breaks the match
        grid[2] = BlockSlot{};
        grid[4] = BlockSlot{};
        CHECK(book.match(grid).empty());
    }

    // Dropped item entities.
    {
        const auto floor_at_zero = [](int, int y, int) { return y < 0; };   // solid below y = 0
        ItemEntities entities;
        BlockSlot dirt;
        dirt.block = Block::Dirt;
        dirt.count = 3;
        entities.spawn(dirt, {0.5F, 3.0F, 0.5F}, {0.0F, 0.0F, 0.0F}, 0.0F);
        CHECK(entities.size() == 1);
        for (int i = 0; i < 100; ++i) entities.update(0.05F, floor_at_zero);
        CHECK(entities.size() == 1);
        CHECK(entities.items()[0].on_ground);
        CHECK(std::fabs(entities.items()[0].position.y) < 0.01F);   // rests on the floor

        // Out of reach: nothing is picked up.
        BlockInventory inv;
        CHECK(entities.collect({10.0F, 0.0F, 10.0F}, 1.8F, inv) == 0);
        CHECK(inv.count_of(Block::Dirt) == 0);
        // In reach: picked up and removed.
        CHECK(entities.collect({0.5F, 0.0F, 0.5F}, 1.8F, inv) == 3);
        CHECK(inv.count_of(Block::Dirt) == 3 && entities.size() == 0);

        // Two nearby equal stacks merge.
        entities.spawn(dirt, {0.5F, 0.0F, 0.5F}, {}, 5.0F);
        entities.spawn(dirt, {0.6F, 0.0F, 0.5F}, {}, 5.0F);
        entities.update(0.05F, floor_at_zero);
        CHECK(entities.size() == 1 && entities.items()[0].stack.count == 6);

        // The pickup delay holds items back, and old items despawn.
        entities.clear();
        entities.spawn(dirt, {0.5F, 0.0F, 0.5F}, {}, 2.0F);
        BlockInventory inv2;
        CHECK(entities.collect({0.5F, 0.0F, 0.5F}, 1.8F, inv2) == 0);
        for (int i = 0; i < 400; ++i) entities.update(0.1F, floor_at_zero);   // 40 s
        CHECK(entities.size() == 1);
        for (int i = 0; i < 3000; ++i) entities.update(0.1F, floor_at_zero);  // past 5 minutes
        CHECK(entities.size() == 0);

        // A full inventory keeps the rest on the floor.
        BlockInventory full;
        for (int i = 0; i < BlockInventory::kSlots; ++i) full.set(i, Block::Stone, 64);
        entities.spawn(dirt, {0.5F, 0.0F, 0.5F}, {}, 0.0F);
        CHECK(entities.collect({0.5F, 0.0F, 0.5F}, 1.8F, full) == 0 && entities.size() == 1);
    }

    // Mobs.
    {
        const auto flat = [](int, int y, int) { return y < 0 ? MobCell::Solid : MobCell::Open; };

        // A pig falls, lands and stays on the floor while wandering.
        Mobs mobs(7U);
        CHECK(mobs.spawn(MobKind::Pig, {0.5F, 3.0F, 0.5F}));
        for (int i = 0; i < 60; ++i) (void)mobs.update(0.05F, {100.0F, 0.0F, 100.0F}, true, flat);
        CHECK(mobs.mobs()[0].on_ground);
        CHECK(mobs.mobs()[0].position.y > -0.01F && mobs.mobs()[0].position.y < 0.01F);
        CHECK(mobs.count(MobKind::Pig) == 1 && mobs.count(MobKind::Zombie) == 0);

        // A zombie next to the player bites once a second, three damage a bite.
        Mobs zombies(11U);
        CHECK(zombies.spawn(MobKind::Zombie, {0.5F, 0.0F, 0.5F}));
        float total = 0.0F;
        for (int i = 0; i < 20; ++i) total += zombies.update(0.05F, {1.2F, 0.0F, 0.5F}, true, flat);
        CHECK(total == 3.0F);
        for (int i = 0; i < 20; ++i) total += zombies.update(0.05F, {1.2F, 0.0F, 0.5F}, true, flat);
        CHECK(total == 6.0F);

        // When the player cannot be hurt the zombie does not bite.
        Mobs peaceful(11U);
        CHECK(peaceful.spawn(MobKind::Zombie, {0.5F, 0.0F, 0.5F}));
        float none = 0.0F;
        for (int i = 0; i < 40; ++i) none += peaceful.update(0.05F, {1.2F, 0.0F, 0.5F}, false, flat);
        CHECK(none == 0.0F);

        // Hits: damage, knockback, immunity and death.
        Mobs fight(3U);
        CHECK(fight.spawn(MobKind::Pig, {0.5F, 0.0F, 0.5F}));
        (void)fight.update(0.05F, {100.0F, 0.0F, 100.0F}, true, flat);   // settle on the floor
        CHECK(!fight.hit(0, 4.0F, {0.0F, 0.0F, 0.5F}));
        CHECK(fight.mobs()[0].health == 6.0F);
        CHECK(!fight.hit(0, 3.0F, {0.0F, 0.0F, 0.5F}));                   // weaker hit inside immunity: ignored
        CHECK(fight.mobs()[0].health == 6.0F);
        CHECK(!fight.hit(0, 6.0F, {0.0F, 0.0F, 0.5F}));                   // stronger: only the difference counts
        CHECK(fight.mobs()[0].health == 4.0F);
        for (int i = 0; i < 5; ++i) (void)fight.update(0.05F, {100.0F, 0.0F, 100.0F}, true, flat);
        CHECK(fight.mobs()[0].position.x > 0.6F);                         // pushed away from the attacker
        for (int i = 0; i < 20; ++i) (void)fight.update(0.05F, {100.0F, 0.0F, 100.0F}, true, flat);   // immunity over
        CHECK(fight.hit(0, 10.0F, {0.0F, 0.0F, 0.5F}));
        const std::vector<MobDeath> deaths = fight.take_dead();
        CHECK(deaths.size() == 1 && deaths[0].kind == MobKind::Pig);
        CHECK(fight.size() == 0);

        // Ray against mobs: nearest wins, range and direction respected.
        Mobs rays(5U);
        CHECK(rays.spawn(MobKind::Pig, {5.5F, 0.0F, 0.5F}));
        CHECK(rays.spawn(MobKind::Pig, {3.5F, 0.0F, 0.5F}));
        const Vec3 eye{0.5F, 0.5F, 0.5F};
        CHECK(!rays.raycast(eye, {1.0F, 0.0F, 0.0F}, 1.0F).hit);
        const MobHit near_hit = rays.raycast(eye, {1.0F, 0.0F, 0.0F}, 6.0F);
        CHECK(near_hit.hit && near_hit.index == 1 && std::fabs(near_hit.distance - 2.5F) < 1e-4F);
        CHECK(!rays.raycast(eye, {-1.0F, 0.0F, 0.0F}, 6.0F).hit);
        CHECK(!rays.raycast(eye, {0.0F, 0.0F, 1.0F}, 6.0F).hit);

        // Far mobs go away, the cap holds.
        rays.despawn_far({0.0F, 0.0F, 0.0F}, 4.0F);
        CHECK(rays.size() == 1 && rays.mobs()[0].position.x < 4.0F);
        Mobs crowd(9U);
        for (std::size_t i = 0; i < Mobs::kMaxMobs; ++i) CHECK(crowd.spawn(MobKind::Pig, {0.0F, 0.0F, 0.0F}));
        CHECK(!crowd.spawn(MobKind::Pig, {0.0F, 0.0F, 0.0F}));
        crowd.remove_kind(MobKind::Pig);
        CHECK(crowd.size() == 0);

        // A pig dropped into water floats up and stays near the surface.
        const auto pool = [](int, int y, int) {
            if (y < -2) return MobCell::Solid;
            return y < 0 ? MobCell::Liquid : MobCell::Open;
        };
        Mobs swimmers(13U);
        CHECK(swimmers.spawn(MobKind::Pig, {0.5F, -1.5F, 0.5F}));
        for (int i = 0; i < 100; ++i) (void)swimmers.update(0.05F, {100.0F, 0.0F, 100.0F}, true, pool);
        CHECK(swimmers.mobs()[0].position.y > -0.6F && swimmers.mobs()[0].position.y < 0.1F);

        // A zombie walks up a one block step by jumping.
        const auto step = [](int x, int y, int) {
            if (y < 0) return MobCell::Solid;
            return (x >= 2 && y == 0) ? MobCell::Solid : MobCell::Open;
        };
        Mobs climbers(17U);
        CHECK(climbers.spawn(MobKind::Zombie, {0.5F, 0.0F, 0.5F}));
        for (int i = 0; i < 80; ++i) (void)climbers.update(0.05F, {5.5F, 1.0F, 0.5F}, true, step);
        CHECK(climbers.mobs()[0].position.x > 4.0F);
        CHECK(climbers.mobs()[0].position.y > 0.9F);
    }

    // Projectiles.
    {
        const auto wall = [](int x, int, int) { return x >= 10; };
        const auto nobody = [](const Vec3&, const Vec3&, float) { return MobHit{}; };
        const int arrow_id = find_item_by_key("arrow")->id;

        CHECK(bow_power(0.0F) == 0.0F && bow_power(1.0F) == 1.0F && bow_power(3.0F) == 1.0F);
        CHECK(std::fabs(bow_power(0.5F) - 0.416667F) < 1e-4F);

        // An arrow flies, drops a little and sticks in the wall; it stays there.
        Projectiles shots;
        Projectile arrow;
        arrow.kind = ProjectileKind::Arrow;
        arrow.position = {0.5F, 1.5F, 0.5F};
        arrow.velocity = {60.0F, 0.0F, 0.0F};
        arrow.damage = 6.0F;
        arrow.payload = make_item_slot(arrow_id, 1);
        shots.launch(arrow);
        std::vector<ProjectileEvent> events;
        for (int i = 0; i < 20 && events.empty(); ++i) events = shots.update(0.05F, wall, nobody);
        CHECK(events.size() == 1 && !events[0].hit_mob && events[0].kind == ProjectileKind::Arrow);
        CHECK(events[0].position.x > 9.5F && events[0].position.x < 10.0F);
        CHECK(events[0].position.y < 1.5F);                    // gravity pulled it down
        CHECK(shots.size() == 1 && shots.items()[0].stuck);
        const Vec3 where = shots.items()[0].position;
        (void)shots.update(0.05F, wall, nobody);
        CHECK(shots.items()[0].position.x == where.x && shots.items()[0].position.y == where.y);

        // Picking it up: not from far away, yes from close by.
        BlockInventory pack;
        CHECK(shots.collect({0.0F, 0.0F, 0.0F}, 1.8F, pack) == 0 && shots.size() == 1);
        CHECK(shots.collect({where.x, where.y - 0.9F, where.z}, 1.8F, pack) == 1);
        CHECK(shots.size() == 0 && pack.count_of_item(arrow_id) == 1);

        // A mob in the way takes the hit and the arrow is gone.
        const auto plane = [](const Vec3& from, const Vec3& dir, float len) {
            if (dir.x > 0.0F && from.x <= 5.5F && from.x + dir.x * len >= 5.5F) return MobHit{true, 0, (5.5F - from.x) / dir.x};
            return MobHit{};
        };
        Projectiles at_mob;
        Projectile bolt = arrow;
        bolt.position = {0.5F, 1.5F, 0.5F};
        at_mob.launch(bolt);
        events.clear();
        for (int i = 0; i < 20 && events.empty(); ++i) events = at_mob.update(0.05F, wall, plane);
        CHECK(events.size() == 1 && events[0].hit_mob && events[0].mob_index == 0 && events[0].damage == 6.0F);
        CHECK(std::fabs(events[0].position.x - 5.5F) < 1e-3F);
        CHECK(at_mob.size() == 0);

        // Thrown items vanish where they land.
        Projectiles balls;
        Projectile ball;
        ball.kind = ProjectileKind::Snowball;
        ball.position = {0.5F, 1.5F, 0.5F};
        ball.velocity = {30.0F, 0.0F, 0.0F};
        balls.launch(ball);
        events.clear();
        for (int i = 0; i < 20 && events.empty(); ++i) events = balls.update(0.05F, wall, nobody);
        CHECK(events.size() == 1 && !events[0].hit_mob && events[0].kind == ProjectileKind::Snowball);
        CHECK(balls.size() == 0);

        // The cap holds, and a stuck arrow disappears after a minute.
        Projectiles many;
        for (std::size_t i = 0; i < Projectiles::kMaxProjectiles + 10; ++i) many.launch(arrow);
        CHECK(many.size() == Projectiles::kMaxProjectiles);
        Projectiles old;
        old.launch(arrow);
        for (int i = 0; i < 20; ++i) (void)old.update(0.05F, wall, nobody);
        CHECK(old.size() == 1 && old.items()[0].stuck);
        for (int i = 0; i < 650; ++i) (void)old.update(0.1F, wall, nobody);
        CHECK(old.size() == 0);

        // Snowballs shove mobs without hurting them.
        const auto flat = [](int, int y, int) { return y < 0 ? MobCell::Solid : MobCell::Open; };
        Mobs shoved(2U);
        CHECK(shoved.spawn(MobKind::Pig, {0.5F, 0.0F, 0.5F}));
        (void)shoved.update(0.05F, {100.0F, 0.0F, 100.0F}, true, flat);
        shoved.push(0, {0.0F, 0.0F, 0.5F}, 1.0F);
        for (int i = 0; i < 3; ++i) (void)shoved.update(0.05F, {100.0F, 0.0F, 100.0F}, true, flat);
        CHECK(shoved.mobs()[0].position.x > 0.6F && shoved.mobs()[0].health == 10.0F);
    }

    // Elytra flight and armor wear.
    {
        const Vec3 ahead{1.0F, 0.0F, 0.0F};
        Vec3 v = elytra_tick({0.5F, 0.0F, 0.0F}, ahead);
        CHECK(v.y < 0.0F && v.x > 0.0F);                       // level flight sinks slowly and keeps moving
        const Vec3 up{0.70710678F, 0.70710678F, 0.0F};
        v = elytra_tick({1.0F, 0.0F, 0.0F}, up);
        CHECK(v.y > 0.0F);                                      // pulling up trades speed for height
        const Vec3 down{0.0F, -1.0F, 0.0F};
        v = Vec3{};
        for (int i = 0; i < 500; ++i) v = elytra_tick(v, down);
        CHECK(v.y < -3.8F && v.y > -4.0F);                      // terminal speed of a dive
        ElytraFlight flight;
        flight.velocity = {0.5F, 0.0F, 0.0F};
        const Vec3 moved = flight.advance(0.05F, ahead);        // exactly one tick
        CHECK(std::fabs(moved.x - flight.velocity.x) < 1e-5F);
        CHECK(elytra_crash_damage(0.2F) == 0.0F && std::fabs(elytra_crash_damage(1.0F) - 7.0F) < 1e-5F);

        ArmorSet armor;
        const ItemInfo* iron_chest = find_item_by_key("iron_chestplate");
        const ItemInfo* elytra = find_item_by_key("elytra");
        CHECK(iron_chest != nullptr && elytra != nullptr && iron_chest->durability > 0);
        (void)armor.equip(make_item_slot(iron_chest->id, 1));
        CHECK(armor.wear_protective(5) == 0 && armor.at(1).damage == 5);
        CHECK(armor.wear_protective(iron_chest->durability) == 1 && armor.at(1).empty());   // broke
        CHECK(ArmorSet::slot_for(make_item_slot(elytra->id, 1)) == 1);                      // the elytra goes on the chest
        (void)armor.equip(make_item_slot(elytra->id, 1));
        CHECK(armor.wear_protective(100) == 0 && armor.at(1).damage == 0);                  // hits do not wear it
        CHECK(!armor.wear_piece(1, 3) && armor.at(1).damage == 3);
        CHECK(armor.wear_piece(1, 1000) && armor.at(1).empty());
    }

    // New blocks: drops, harvest levels, recipes.
    {
        const ItemInfo* wooden_pickaxe = find_item_by_key("wooden_pickaxe");
        const ItemInfo* stone_pickaxe = find_item_by_key("stone_pickaxe");
        const ItemInfo* shears = find_item_by_key("shears");
        CHECK(kLastBlock == Block::StrippedLog);
        CHECK(block_drop(Block::Stone, wooden_pickaxe, 0.5F).block == Block::Cobblestone);
        CHECK(block_drop(Block::Stone, nullptr, 0.5F).empty());
        CHECK(block_drop(Block::Grass, nullptr, 0.5F).block == Block::Dirt);
        CHECK(block_drop(Block::CoalOre, wooden_pickaxe, 0.5F).item == find_item_by_key("coal")->id);
        CHECK(block_drop(Block::IronOre, wooden_pickaxe, 0.5F).empty());       // iron ore needs a stone pickaxe
        CHECK(block_drop(Block::IronOre, stone_pickaxe, 0.5F).item == find_item_by_key("raw_iron")->id);
        CHECK(block_drop(Block::Bedrock, stone_pickaxe, 0.5F).empty());
        CHECK(block_drop(Block::Gravel, nullptr, 0.05F).item == find_item_by_key("flint")->id);
        CHECK(block_drop(Block::Gravel, nullptr, 0.5F).block == Block::Gravel);
        CHECK(block_drop(Block::Leaves, shears, 0.5F).block == Block::Leaves);
        CHECK(block_drop(Block::Leaves, nullptr, 0.5F).empty());
        CHECK(block_drop(Block::Leaves, nullptr, 0.05F).item == find_item_by_key("stick")->id);
        CHECK(block_drop(Block::Wood, nullptr, 0.5F).block == Block::Wood);
        CHECK(block_drop(Block::Furnace, nullptr, 0.5F).empty() && block_drop(Block::Furnace, wooden_pickaxe, 0.5F).block == Block::Furnace);
        CHECK(preferred_tool(Block::CraftingTable) == ToolKind::Axe && preferred_tool(Block::Gravel) == ToolKind::Shovel);
        CHECK(preferred_tool(Block::IronOre) == ToolKind::Pickaxe);
        CHECK(mining_level_of(Tier::Stone) == 2 && mining_level_of(Tier::Gold) == 1 && mining_level_of(Tier::Diamond) == 4);
        CHECK(is_solid(Block::Planks) && is_opaque(Block::Furnace) && !is_liquid(Block::Gravel));

        const CraftingBook book = CraftingBook::vanilla();
        const BlockSlot plank = make_block_slot(Block::Planks, 1);
        const BlockSlot cobble = make_block_slot(Block::Cobblestone, 1);
        const BlockSlot stick = make_item_slot(find_item_by_key("stick")->id, 1);
        const BlockSlot iron = make_item_slot(find_item_by_key("iron_ingot")->id, 1);

        CraftGrid grid{};
        grid[0] = plank; grid[1] = plank; grid[3] = plank; grid[4] = plank;
        BlockSlot out = book.match(grid);
        CHECK(out.block == Block::CraftingTable && out.count == 1);            // 2x2 planks

        grid = CraftGrid{};
        for (int i = 0; i < 9; ++i) {
            if (i != 4) grid[static_cast<std::size_t>(i)] = cobble;
        }
        CHECK(book.match(grid).block == Block::Furnace);                       // ring of 8 cobblestone
        grid[4] = cobble;
        CHECK(book.match(grid).empty());                                       // a full square is not a furnace

        grid = CraftGrid{};
        grid[0] = cobble; grid[1] = cobble; grid[2] = cobble; grid[4] = stick; grid[7] = stick;
        CHECK(book.match(grid).item == find_item_by_key("stone_pickaxe")->id);

        grid = CraftGrid{};
        for (int i : {0, 2, 3, 4, 5, 6, 7, 8}) grid[static_cast<std::size_t>(i)] = iron;
        CHECK(book.match(grid).item == find_item_by_key("iron_chestplate")->id);

        grid = CraftGrid{};
        grid[0] = iron; grid[2] = iron; grid[4] = iron;
        CHECK(book.match(grid).item == find_item_by_key("bucket")->id);

        grid = CraftGrid{};
        grid[8] = make_item_slot(find_item_by_key("flint")->id, 1);
        grid[2] = iron;
        CHECK(book.match(grid).item == find_item_by_key("flint_and_steel")->id);   // shapeless: any positions

        grid = CraftGrid{};
        grid[0] = plank; grid[1] = iron; grid[2] = plank;
        grid[3] = plank; grid[4] = plank; grid[5] = plank;
        grid[7] = plank;
        CHECK(book.match(grid).item == find_item_by_key("shield")->id);
    }

    // Furnace: fuel, recipes, cooking state.
    {
        auto slot_of = [](const char* key, int count = 1) {
            const ItemInfo* info = find_item_by_key(key);
            CHECK(info != nullptr);
            return make_item_slot(info->id, count);
        };
        auto near = [](float a, float b) { return std::fabs(a - b) < 1e-3F; };

        CHECK(near(fuel_seconds(slot_of("coal")), 80.0F));
        CHECK(near(fuel_seconds(slot_of("charcoal")), 80.0F));
        CHECK(near(fuel_seconds(slot_of("stick")), 5.0F));
        CHECK(near(fuel_seconds(slot_of("wooden_pickaxe")), 10.0F));
        CHECK(fuel_seconds(slot_of("iron_pickaxe")) == 0.0F);
        CHECK(near(fuel_seconds(make_block_slot(Block::Planks, 1)), 15.0F));
        CHECK(near(fuel_seconds(make_block_slot(Block::Wood, 1)), 15.0F));
        CHECK(fuel_seconds(make_block_slot(Block::Stone, 1)) == 0.0F);
        CHECK(fuel_seconds(BlockSlot{}) == 0.0F);

        CHECK(smelting_result(slot_of("raw_iron")).item == find_item_by_key("iron_ingot")->id);
        CHECK(smelting_result(make_block_slot(Block::IronOre, 1)).item == find_item_by_key("iron_ingot")->id);
        CHECK(smelting_result(make_block_slot(Block::Cobblestone, 1)).block == Block::Stone);
        CHECK(smelting_result(make_block_slot(Block::Wood, 1)).item == find_item_by_key("charcoal")->id);
        CHECK(smelting_result(slot_of("potato")).item == find_item_by_key("baked_potato")->id);
        for (const char* raw : {"beef", "porkchop", "chicken", "mutton", "rabbit", "cod", "salmon"}) {
            const BlockSlot cooked = smelting_result(slot_of(raw));
            CHECK(!cooked.empty());
            CHECK(cooked.item == find_item_by_key(std::string("cooked_") + raw)->id);
        }
        CHECK(smelting_result(make_block_slot(Block::Dirt, 1)).empty());
        CHECK(smelting_result(slot_of("stick")).empty());
        CHECK(smelting_result(BlockSlot{}).empty());

        // Three raw iron on one coal: one item per 10 seconds, the coal keeps burning.
        FurnaceState f;
        f.input = slot_of("raw_iron", 3);
        f.fuel = slot_of("coal", 1);
        CHECK(f.can_smelt() && !f.burning());
        f.update(5.0F);
        CHECK(f.burning() && f.fuel.empty());
        CHECK(near(f.burn_left, 75.0F) && near(f.burn_total, 80.0F) && near(f.progress, 5.0F));
        CHECK(f.output.empty() && f.input.count == 3);
        CHECK(near(f.cook_fraction(), 0.5F) && near(f.burn_fraction(), 75.0F / 80.0F));
        f.update(5.0F);
        CHECK(f.output.count == 1 && f.input.count == 2 && near(f.burn_left, 70.0F) && f.progress == 0.0F);
        f.update(20.0F);
        CHECK(f.output.count == 3 && f.input.empty() && near(f.burn_left, 50.0F));
        CHECK(f.output.item == find_item_by_key("iron_ingot")->id);
        f.update(100.0F);
        CHECK(!f.burning() && f.burn_left == 0.0F);

        // One long step equals many short ones.
        FurnaceState a;
        FurnaceState b;
        a.input = b.input = slot_of("beef", 4);
        a.fuel = b.fuel = slot_of("coal", 1);
        a.update(25.0F);
        for (int i = 0; i < 250; ++i) b.update(0.1F);
        CHECK(a.output.count == 2 && b.output.count == 2);
        CHECK(a.input.count == b.input.count && near(a.progress, b.progress) && near(a.burn_left, b.burn_left));

        // No fuel: nothing cooks, progress runs back at double speed.
        FurnaceState c;
        c.input = slot_of("raw_iron", 1);
        c.update(5.0F);
        CHECK(!c.burning() && c.progress == 0.0F && c.output.empty());
        c.fuel = slot_of("stick", 1);
        c.update(5.0F);
        CHECK(near(c.progress, 5.0F) && !c.burning() && c.fuel.empty());
        c.update(2.0F);
        CHECK(near(c.progress, 1.0F));
        c.update(10.0F);
        CHECK(c.progress == 0.0F && c.output.empty() && c.input.count == 1);

        // A different or full output blocks smelting and spares the fuel.
        FurnaceState d;
        d.input = slot_of("raw_iron", 1);
        d.fuel = slot_of("coal", 1);
        d.output = slot_of("cooked_beef", 1);
        CHECK(!d.can_smelt());
        d.update(20.0F);
        CHECK(d.fuel.count == 1 && d.input.count == 1 && !d.burning());
        d.output = slot_of("iron_ingot", 64);
        CHECK(!d.can_smelt());
        d.update(20.0F);
        CHECK(d.fuel.count == 1 && d.input.count == 1 && d.output.count == 64);

        // Output with room for exactly one more: the second item waits.
        FurnaceState e;
        e.input = slot_of("raw_iron", 2);
        e.fuel = slot_of("coal", 1);
        e.output = slot_of("iron_ingot", 63);
        e.update(30.0F);
        CHECK(e.output.count == 64 && e.input.count == 1 && !e.can_smelt());

        // Blocks burn too: a log smelts to charcoal on planks.
        FurnaceState g;
        g.input = make_block_slot(Block::Wood, 1);
        g.fuel = make_block_slot(Block::Planks, 2);
        g.update(10.0F);
        CHECK(g.output.item == find_item_by_key("charcoal")->id && g.output.count == 1);
        CHECK(g.input.empty() && g.fuel.count == 1 && near(g.burn_left, 5.0F));

        // The world's furnaces: found by position, idle ones vanish, breaking returns the contents.
        Furnaces all;
        CHECK(all.find(1, 2, 3) == nullptr);
        all.at(1, 2, 3).input = slot_of("raw_iron", 2);
        all.at(1, 2, 3).output = slot_of("iron_ingot", 5);
        all.at(9, 9, 9);
        CHECK(all.size() == 2);
        all.update(0.05F);
        CHECK(all.size() == 1 && all.find(9, 9, 9) == nullptr && all.find(1, 2, 3) != nullptr);
        all.at(1, 2, 3).fuel = slot_of("coal", 1);
        all.update(0.1F);
        CHECK(all.find(1, 2, 3)->burning());
        const std::vector<BlockSlot> back = all.remove(1, 2, 3);
        CHECK(back.size() == 2 && all.size() == 0);
        CHECK(back[0].count == 2 && back[1].count == 5);
        CHECK(all.remove(1, 2, 3).empty());
    }

    // Tools and buckets on blocks.
    {
        CHECK(tool_use_result(ToolKind::Axe, Block::Wood, Block::Air) == Block::StrippedLog);
        CHECK(tool_use_result(ToolKind::Axe, Block::Wood, Block::Stone) == Block::StrippedLog);   // logs do not need air above
        CHECK(!tool_use_result(ToolKind::Axe, Block::Stone, Block::Air).has_value());
        CHECK(!tool_use_result(ToolKind::Axe, Block::Planks, Block::Air).has_value());
        CHECK(!tool_use_result(ToolKind::Axe, Block::StrippedLog, Block::Air).has_value());

        for (const Block ground : {Block::Grass, Block::Dirt, Block::DirtPath}) {
            CHECK(tool_use_result(ToolKind::Hoe, ground, Block::Air) == Block::Farmland);
            CHECK(!tool_use_result(ToolKind::Hoe, ground, Block::Stone).has_value());
            CHECK(!tool_use_result(ToolKind::Hoe, ground, Block::Leaves).has_value());
        }
        CHECK(!tool_use_result(ToolKind::Hoe, Block::Sand, Block::Air).has_value());
        CHECK(!tool_use_result(ToolKind::Hoe, Block::Farmland, Block::Air).has_value());

        CHECK(tool_use_result(ToolKind::Shovel, Block::Grass, Block::Air) == Block::DirtPath);
        CHECK(!tool_use_result(ToolKind::Shovel, Block::Grass, Block::Wood).has_value());
        CHECK(!tool_use_result(ToolKind::Shovel, Block::Dirt, Block::Air).has_value());

        for (const ToolKind other : {ToolKind::None, ToolKind::Sword, ToolKind::Pickaxe, ToolKind::Shears}) {
            CHECK(!tool_use_result(other, Block::Wood, Block::Air).has_value());
            CHECK(!tool_use_result(other, Block::Grass, Block::Air).has_value());
        }

        const ItemInfo* bucket = find_item_by_key("bucket");
        const ItemInfo* water_bucket = find_item_by_key("water_bucket");
        const ItemInfo* stick = find_item_by_key("stick");
        CHECK(bucket != nullptr && water_bucket != nullptr && stick != nullptr);
        CHECK(bucket_action(*bucket, Block::Water, Block::Air) == BucketAction::Fill);
        CHECK(bucket_action(*bucket, Block::Stone, Block::Air) == BucketAction::None);
        CHECK(bucket_action(*bucket, Block::Air, Block::Air) == BucketAction::None);
        CHECK(bucket_action(*water_bucket, Block::Stone, Block::Air) == BucketAction::Empty);
        CHECK(bucket_action(*water_bucket, Block::Stone, Block::Water) == BucketAction::None);   // already wet
        CHECK(bucket_action(*water_bucket, Block::Water, Block::Water) == BucketAction::None);
        CHECK(bucket_action(*stick, Block::Water, Block::Air) == BucketAction::None);
    }

    // Day and night.
    {
        auto near = [](float a, float b, float eps = 1e-3F) { return std::fabs(a - b) < eps; };
        WorldClock noon(6000.0F);
        CHECK(near(noon.daylight(), 1.0F) && !noon.is_night() && near(noon.night_tint(), 0.0F));
        WorldClock midnight(18000.0F);
        CHECK(near(midnight.daylight(), 0.0F) && midnight.is_night() && near(midnight.night_tint(), 0.5F));
        CHECK(WorldClock().text() == "07:00");   // a new world starts at tick 1000
        CHECK(WorldClock(0.0F).text() == "06:00");
        CHECK(WorldClock(6000.0F).text() == "12:00");
        CHECK(WorldClock(12000.0F).text() == "18:00");
        CHECK(WorldClock(18000.0F).text() == "00:00");
        CHECK(WorldClock(1500.0F).text() == "07:30");

        // Wraps around the day, also backwards.
        WorldClock c(23990.0F);
        c.advance(1.0F);   // 20 ticks
        CHECK(near(c.ticks(), 10.0F));
        c.set_ticks(-100.0F);
        CHECK(near(c.ticks(), 23900.0F));
        c.set_ticks(48000.0F + 5.0F);
        CHECK(near(c.ticks(), 5.0F));
        WorldClock full(0.0F);
        full.advance(kDaySeconds);
        CHECK(near(full.ticks(), 0.0F, 0.5F) || near(full.ticks(), kTicksPerDay, 0.5F));

        // Daylight rises across the morning, falls across the evening and stays in 0..1.
        float previous = -1.0F;
        bool rose = false;
        bool fell = false;
        for (int tick = 0; tick < 24000; tick += 100) {
            const WorldClock w(static_cast<float>(tick));
            const float d = w.daylight();
            CHECK(d >= 0.0F && d <= 1.0F);
            if (previous >= 0.0F) {
                if (d > previous + 1e-4F) rose = true;
                if (d < previous - 1e-4F) fell = true;
            }
            previous = d;
        }
        CHECK(rose && fell);
        CHECK(WorldClock(6000.0F).daylight() > WorldClock(13000.0F).daylight());
        CHECK(WorldClock(13000.0F).daylight() > WorldClock(17000.0F).daylight());

        // Sky: bright blue at noon, dark at midnight, in between at dusk.
        const Color3 day = noon.sky_color();
        const Color3 night = midnight.sky_color();
        CHECK(near(day.b, 0.94F, 0.01F) && day.b > day.r);
        CHECK(night.r < 0.05F && night.g < 0.05F && night.b < 0.12F);
        const Color3 dusk = WorldClock(12500.0F).sky_color();
        CHECK(dusk.r > night.r && dusk.r < 1.0F);
    }

    // Player save: slots, whole file round trip, forgiving loading.
    {
        auto item = [](const char* key, int count, int damage = 0) {
            const ItemInfo* info = find_item_by_key(key);
            CHECK(info != nullptr);
            return make_item_slot(info->id, count, damage);
        };
        BlockSlot slot;
        CHECK(encode_slot(BlockSlot{}) == "-");
        CHECK(decode_slot("-", slot) && slot.empty());
        CHECK(encode_slot(make_block_slot(Block::Cobblestone, 12)) == "b:" + std::to_string(static_cast<int>(Block::Cobblestone)) + ":12");
        const BlockSlot pick = item("iron_pickaxe", 1, 37);
        CHECK(decode_slot(encode_slot(pick), slot) && slot.item == pick.item && slot.damage == 37 && slot.count == 1 && !slot.charged);
        BlockSlot loaded = item("crossbow", 1);
        loaded.charged = true;
        CHECK(decode_slot(encode_slot(loaded), slot) && slot.charged);
        CHECK(!decode_slot("i:no_such_item:1:0:0", slot));
        CHECK(!decode_slot("b:9999:1", slot) && !decode_slot("b:0:1", slot) && !decode_slot("b:3:0", slot));
        CHECK(!decode_slot("garbage", slot) && !decode_slot("", slot) && !decode_slot("i:stick:x:0:0", slot));
        CHECK(decode_slot("i:stick:9999:0:0", slot) && slot.count == 64);   // clamped to the stack limit

        PlayerSave save;
        save.position = {12.5F, 70.02F, -33.25F};
        save.yaw = 135.5F;
        save.pitch = -20.0F;
        save.health = 14.0F;
        save.food = 17.0F;
        save.saturation = 3.5F;
        save.clock_ticks = 15000.0F;
        save.selected = 4;
        save.inventory[0] = item("iron_sword", 1, 5);
        save.inventory[3] = make_block_slot(Block::Planks, 33);
        save.inventory[35] = item("arrow", 64);
        save.armor[1] = item("iron_chestplate", 1, 9);
        SavedFurnace furnace;
        furnace.x = -4;
        furnace.y = 65;
        furnace.z = 8;
        furnace.state.input = item("raw_iron", 3);
        furnace.state.fuel = item("coal", 2);
        furnace.state.output = item("iron_ingot", 1);
        furnace.state.burn_left = 55.5F;
        furnace.state.burn_total = 80.0F;
        furnace.state.progress = 4.25F;
        save.furnaces.push_back(furnace);
        save.flows.push_back({3, 64, -2, 5});
        save.effects.push_back({EffectKind::Speed, 1, 42.5F});
        save.absorption = 6.0F;

        const std::string text = serialize_player(save);
        PlayerSave back;
        CHECK(parse_player(text, back));
        CHECK(back.position.x == 12.5F && back.position.y == 70.02F && back.position.z == -33.25F);
        CHECK(back.yaw == 135.5F && back.pitch == -20.0F && back.health == 14.0F && back.food == 17.0F && back.saturation == 3.5F);
        CHECK(back.clock_ticks == 15000.0F && back.selected == 4);
        CHECK(back.inventory[0].item == save.inventory[0].item && back.inventory[0].damage == 5);
        CHECK(back.inventory[3].block == Block::Planks && back.inventory[3].count == 33);
        CHECK(back.inventory[35].count == 64 && back.inventory[1].empty());
        CHECK(back.armor[1].damage == 9 && back.armor[0].empty());
        CHECK(back.furnaces.size() == 1 && back.furnaces[0].x == -4 && back.furnaces[0].y == 65 && back.furnaces[0].z == 8);
        CHECK(back.furnaces[0].state.input.count == 3 && back.furnaces[0].state.fuel.count == 2 && back.furnaces[0].state.output.count == 1);
        CHECK(back.furnaces[0].state.burn_left == 55.5F && back.furnaces[0].state.burn_total == 80.0F && back.furnaces[0].state.progress == 4.25F);
        CHECK(back.flows.size() == 1 && back.flows[0][0] == 3 && back.flows[0][1] == 64 && back.flows[0][2] == -2 && back.flows[0][3] == 5);
        CHECK(back.effects.size() == 1 && back.effects[0].kind == EffectKind::Speed && back.effects[0].amplifier == 1 && back.effects[0].seconds == 42.5F);
        CHECK(back.absorption == 6.0F);
        CHECK(serialize_player(back) == text);   // stable

        // Forgiving: bad lines are skipped, values are clamped, the header is required.
        PlayerSave rough;
        CHECK(!parse_player("", rough));
        CHECK(!parse_player("something else\npos 1 2 3\n", rough));
        const std::string messy =
            "minecpp-player 1\r\n"
            "pos 1 2 three\n"
            "pos 5 6 7\n"
            "vitals -5 99 -1\n"
            "selected 40\n"
            "slot 99 b:3:1\n"
            "slot 2 i:ghost:1:0:0\n"
            "slot 1 b:3:5\n"
            "look 10 123\n"
            "effect 99 0 5\n"
            "effect 3 0 5\n"
            "effect 3 0 -5\n"
            "flow 1 2 3 9\n"
            "flow 1 2 3 4\n"
            "flow 1 2\n"
            "unknown line here\n";
        CHECK(parse_player(messy, rough));
        CHECK(rough.position.x == 5.0F && rough.position.y == 6.0F && rough.position.z == 7.0F);
        CHECK(rough.health == 1.0F && rough.food == 20.0F && rough.saturation == 0.0F);   // never saved dead
        CHECK(rough.selected == 8 && rough.pitch == 90.0F && rough.yaw == 10.0F);
        CHECK(rough.inventory[1].count == 5 && rough.inventory[2].empty());
        CHECK(rough.effects.size() == 1 && rough.effects[0].kind == EffectKind::Speed);   // unknown kinds and negative times are skipped
        CHECK(rough.flows.size() == 1 && rough.flows[0][3] == 4);   // a level above 7 and a short line are skipped
    }

    // Chat commands.
    {
        auto near = [](float a, float b) { return std::fabs(a - b) < 1e-4F; };
        Command c = parse_command("hello world");
        CHECK(c.kind == CommandKind::Say && c.text == "hello world");
        CHECK(parse_command("").kind == CommandKind::Say && parse_command("   ").text.empty());
        CHECK(parse_command("/help").kind == CommandKind::Help && !command_help_lines().empty());
        CHECK(parse_command("/nope").kind == CommandKind::Error && parse_command("/nope").text.find("/help") != std::string::npos);

        c = parse_command("/gamemode creative");
        CHECK(c.kind == CommandKind::GameMode && c.mode == GameMode::Creative);
        CHECK(parse_command("/gm 3").mode == GameMode::Spectator && parse_command("/GAMEMODE S").kind == CommandKind::GameMode);
        CHECK(parse_command("/gamemode").kind == CommandKind::Error && parse_command("/gamemode fly").kind == CommandKind::Error);
        CHECK(parse_command("/gamemode c extra").kind == CommandKind::Error);

        c = parse_command("/time set day");
        CHECK(c.kind == CommandKind::TimeSet && near(c.ticks, 1000.0F));
        CHECK(near(parse_command("/time set noon").ticks, 6000.0F) && near(parse_command("/time set night").ticks, 13000.0F));
        CHECK(near(parse_command("/time set midnight").ticks, 18000.0F) && near(parse_command("/time set 500").ticks, 500.0F));
        c = parse_command("/time add 1000");
        CHECK(c.kind == CommandKind::TimeAdd && near(c.ticks, 1000.0F));
        CHECK(parse_command("/time add -50").kind == CommandKind::TimeAdd && near(parse_command("/time add -50").ticks, -50.0F));
        CHECK(parse_command("/time query").kind == CommandKind::TimeQuery);
        CHECK(parse_command("/time set later").kind == CommandKind::Error && parse_command("/time add day").kind == CommandKind::Error);
        CHECK(parse_command("/time").kind == CommandKind::Error && parse_command("/time set nan").kind == CommandKind::Error);

        c = parse_command("/give iron_sword");
        CHECK(c.kind == CommandKind::Give && c.stack.item == find_item_by_key("iron_sword")->id && c.stack.count == 1);
        c = parse_command("/give minecraft:cobblestone 32");
        CHECK(c.kind == CommandKind::Give && c.stack.block == Block::Cobblestone && c.stack.count == 32);
        CHECK(parse_command("/give cobblestone 500").stack.count == 64);   // clamped to a stack
        CHECK(parse_command("/give iron_sword 5").stack.count == 1);       // tools do not stack
        CHECK(parse_command("/give oak_planks 2").stack.block == Block::Planks && parse_command("/give crafting_table").stack.block == Block::CraftingTable);
        CHECK(parse_command("/give log").stack.block == Block::Wood && parse_command("/give grass_block").stack.block == Block::Grass);
        CHECK(parse_command("/give").kind == CommandKind::Error && parse_command("/give nothing_like_this").kind == CommandKind::Error);
        CHECK(parse_command("/give stone 0").kind == CommandKind::Error && parse_command("/give stone x").kind == CommandKind::Error);
        CHECK(parse_command("/give air").kind == CommandKind::Error);

        c = parse_command("/tp 10 64.5 -3");
        CHECK(c.kind == CommandKind::Teleport && near(c.coords[0], 10.0F) && near(c.coords[1], 64.5F) && near(c.coords[2], -3.0F));
        CHECK(!c.relative[0] && !c.relative[1] && !c.relative[2]);
        c = parse_command("/tp ~ ~5 ~-2");
        CHECK(c.kind == CommandKind::Teleport && c.relative[0] && c.relative[1] && c.relative[2]);
        CHECK(near(c.coords[0], 0.0F) && near(c.coords[1], 5.0F) && near(c.coords[2], -2.0F));
        CHECK(parse_command("/tp 1 2").kind == CommandKind::Error && parse_command("/tp a b c").kind == CommandKind::Error);
        CHECK(parse_command("/tp 1e30 0 0").kind == CommandKind::Error);

        CHECK(parse_command("/kill").kind == CommandKind::Kill && parse_command("/clear").kind == CommandKind::Clear);
        CHECK(parse_command("/seed").kind == CommandKind::Seed);
        c = parse_command("/summon Zombie");
        CHECK(c.kind == CommandKind::Summon && c.target == "zombie" && parse_command("/summon pig").target == "pig");
        CHECK(parse_command("/summon creeper").kind == CommandKind::Error && parse_command("/summon").kind == CommandKind::Error);

        BlockSlot slot;
        CHECK(resolve_stack("Dirt Path", 3, slot) && slot.block == Block::DirtPath && slot.count == 3);
        CHECK(!resolve_stack("", 1, slot) && !resolve_stack("water_that_is_not", 1, slot));
    }

    // Flowing water on a small grid world.
    {
        struct Grid {
            std::map<std::array<int, 3>, FluidCell> cells;   // default Air
            FluidCell get(int x, int y, int z) const {
                if (y < -1 || y > 20 || x < -12 || x > 12 || z < -12 || z > 12) return FluidCell::Solid;   // walls of the box
                const auto it = cells.find({x, y, z});
                return it == cells.end() ? FluidCell::Air : it->second;
            }
        };
        auto run = [](Fluid& fluid, Grid& grid) {
            int rounds = 0;
            while (fluid.pending() > 0 && rounds < 5000) {
                fluid.update([&](int x, int y, int z) { return grid.get(x, y, z); },
                             [&](int x, int y, int z, bool water) { grid.cells[{x, y, z}] = water ? FluidCell::Water : FluidCell::Air; }, 16);
                ++rounds;
            }
            return rounds < 5000;
        };
        auto floor_at = [](Grid& grid, int y) {
            for (int x = -12; x <= 12; ++x) {
                for (int z = -12; z <= 12; ++z) grid.cells[{x, y, z}] = FluidCell::Solid;
            }
        };

        // A source on a floor spreads 7 blocks, one level lower per block.
        {
            Grid grid;
            Fluid fluid;
            floor_at(grid, 0);
            grid.cells[{0, 1, 0}] = FluidCell::Water;
            fluid.poke(0, 1, 0);
            CHECK(run(fluid, grid));
            CHECK(fluid.level(0, 1, 0) == 0);   // the source itself is not a flow
            CHECK(fluid.level(1, 1, 0) == 7 && fluid.level(0, 1, -1) == 7);
            CHECK(fluid.level(3, 1, 2) == 3);   // 5 blocks away
            CHECK(fluid.level(7, 1, 0) == 1 && grid.get(7, 1, 0) == FluidCell::Water);
            CHECK(grid.get(8, 1, 0) == FluidCell::Air && fluid.level(8, 1, 0) == 0);
            CHECK(grid.get(0, 2, 0) == FluidCell::Air);   // water does not climb
            CHECK(fluid.update([](int, int, int) { return FluidCell::Air; }, [](int, int, int, bool) {}) == 0);   // nothing queued

            // Take the source away: everything dries up again.
            grid.cells[{0, 1, 0}] = FluidCell::Air;
            fluid.poke(0, 1, 0);
            CHECK(run(fluid, grid));
            CHECK(fluid.flows().empty());
            for (int x = -9; x <= 9; ++x) {
                for (int z = -9; z <= 9; ++z) CHECK(grid.get(x, 1, z) == FluidCell::Air);
            }
        }

        // A waterfall: falls straight down at full level, then spreads along the floor.
        {
            Grid grid;
            Fluid fluid;
            floor_at(grid, 0);
            grid.cells[{0, 5, 0}] = FluidCell::Water;
            fluid.poke(0, 5, 0);
            CHECK(run(fluid, grid));
            for (int y = 1; y <= 4; ++y) CHECK(grid.get(0, y, 0) == FluidCell::Water && fluid.level(0, y, 0) == 7);
            CHECK(fluid.level(1, 1, 0) == 6 && fluid.level(2, 1, 0) == 5);   // spreads at the bottom
            CHECK(grid.get(1, 3, 0) == FluidCell::Air);                       // and not on the way down
            CHECK(grid.get(1, 5, 0) == FluidCell::Air);   // a source over a falling column does not spread
        }

        // Walls stop it; a gap lets it through.
        {
            Grid grid;
            Fluid fluid;
            floor_at(grid, 0);
            for (int z = -12; z <= 12; ++z) {
                grid.cells[{3, 1, z}] = FluidCell::Solid;
                grid.cells[{3, 2, z}] = FluidCell::Solid;
            }
            grid.cells[{0, 1, 0}] = FluidCell::Water;
            fluid.poke(0, 1, 0);
            CHECK(run(fluid, grid));
            CHECK(grid.get(2, 1, 0) == FluidCell::Water && grid.get(4, 1, 0) == FluidCell::Air);
            grid.cells[{3, 1, 0}] = FluidCell::Air;   // knock out one block
            fluid.poke(3, 1, 0);
            CHECK(run(fluid, grid));
            CHECK(grid.get(3, 1, 0) == FluidCell::Water && grid.get(4, 1, 0) == FluidCell::Water &&
                  fluid.level(3, 1, 0) == 5 && fluid.level(4, 1, 0) == 4);
        }

        // Water over a hole in the floor falls through; a solid block placed into a flow drops its entry.
        {
            Grid grid;
            Fluid fluid;
            floor_at(grid, 0);
            floor_at(grid, -1);
            grid.cells[{2, 0, 0}] = FluidCell::Air;   // a one block hole
            grid.cells[{0, 1, 0}] = FluidCell::Water;
            fluid.poke(0, 1, 0);
            CHECK(run(fluid, grid));
            CHECK(grid.get(2, 0, 0) == FluidCell::Water && fluid.level(2, 0, 0) == 7);
            CHECK(fluid.level(1, 1, 0) == 7 && fluid.level(2, 1, 0) == 6);
            grid.cells[{1, 1, 0}] = FluidCell::Solid;
            fluid.poke(1, 1, 0);
            CHECK(run(fluid, grid));
            CHECK(fluid.level(1, 1, 0) == 0);
        }

        // Restoring a saved flow, and out of range levels are ignored.
        {
            Fluid fluid;
            fluid.restore(1, 2, 3, 4);
            fluid.restore(1, 2, 4, 0);
            fluid.restore(1, 2, 5, 9);
            CHECK(fluid.level(1, 2, 3) == 4 && fluid.level(1, 2, 4) == 0 && fluid.level(1, 2, 5) == 0 && fluid.flows().size() == 1);
            fluid.clear();
            CHECK(fluid.flows().empty() && fluid.pending() == 0);
        }
    }

    // Status effects.
    {
        auto near = [](float a, float b) { return std::fabs(a - b) < 1e-4F; };
        StatusEffects fx;
        CHECK(near(fx.speed_multiplier(), 1.0F) && near(fx.strength_bonus(), 0.0F) && near(fx.damage_scale(), 1.0F) && fx.active().empty());
        CHECK(fx.amplifier(EffectKind::Speed) == -1 && !fx.has(EffectKind::Speed) && near(fx.absorption_points(), 0.0F));

        // Adding: stronger replaces, equal keeps the longer time, weaker is ignored.
        fx.add(EffectKind::Speed, 0, 30.0F);
        fx.add(EffectKind::Speed, 0, 10.0F);
        CHECK(near(fx.seconds_left(EffectKind::Speed), 30.0F));
        fx.add(EffectKind::Speed, 0, 60.0F);
        CHECK(near(fx.seconds_left(EffectKind::Speed), 60.0F));
        fx.add(EffectKind::Speed, 1, 5.0F);
        CHECK(fx.amplifier(EffectKind::Speed) == 1 && near(fx.seconds_left(EffectKind::Speed), 5.0F));
        fx.add(EffectKind::Speed, 0, 100.0F);
        CHECK(fx.amplifier(EffectKind::Speed) == 1 && near(fx.seconds_left(EffectKind::Speed), 5.0F) && fx.active().size() == 1);
        fx.add(EffectKind::Strength, 0, 0.0F);
        fx.add(EffectKind::Strength, -1, 10.0F);
        CHECK(!fx.has(EffectKind::Strength));
        CHECK(near(fx.speed_multiplier(), 1.4F));   // Speed II = +40 %
        fx.add(EffectKind::Strength, 1, 20.0F);
        CHECK(near(fx.strength_bonus(), 6.0F));

        // Resistance and absorption levels.
        StatusEffects r;
        r.add(EffectKind::Resistance, 0, 10.0F);
        CHECK(near(r.damage_scale(), 0.8F));
        r.add(EffectKind::Resistance, 4, 10.0F);
        CHECK(near(r.damage_scale(), 0.0F));
        r.add(EffectKind::Resistance, 6, 10.0F);
        CHECK(near(r.damage_scale(), 0.0F));   // never negative
        r.add(EffectKind::Absorption, 0, 10.0F);
        CHECK(near(r.absorption_points(), 4.0F));
        r.add(EffectKind::Absorption, 3, 10.0F);
        CHECK(near(r.absorption_points(), 16.0F));
        r.add(EffectKind::FireResistance, 0, 10.0F);
        CHECK(r.fire_immune());

        // Poison: one hit every 1.25 s at level I, twice as fast at level II; ends with the effect.
        StatusEffects poison;
        poison.add(EffectKind::Poison, 0, 5.0F);
        StatusEffects::Tick t = poison.tick(5.0F);
        CHECK(near(t.poison_damage, 4.0F) && t.expired.size() == 1 && t.expired[0] == EffectKind::Poison && !poison.has(EffectKind::Poison));
        StatusEffects poison2;
        poison2.add(EffectKind::Poison, 1, 5.0F);
        CHECK(near(poison2.tick(5.0F).poison_damage, 8.0F));
        StatusEffects poison3;
        poison3.add(EffectKind::Poison, 0, 10.0F);
        CHECK(near(poison3.tick(1.0F).poison_damage, 0.0F));   // not yet
        CHECK(near(poison3.tick(0.25F).poison_damage, 1.0F));  // 1.25 s in
        CHECK(poison3.has(EffectKind::Poison) && near(poison3.seconds_left(EffectKind::Poison), 8.75F));
        poison3.remove(EffectKind::Poison);
        CHECK(!poison3.has(EffectKind::Poison) && near(poison3.tick(5.0F).poison_damage, 0.0F));

        // Hunger exhaustion, and expiry in steps.
        StatusEffects hunger;
        hunger.add(EffectKind::Hunger, 0, 10.0F);
        CHECK(near(hunger.tick(2.0F).exhaustion, 1.0F));
        hunger.add(EffectKind::Hunger, 2, 10.0F);
        CHECK(near(hunger.tick(2.0F).exhaustion, 3.0F));
        StatusEffects brief;
        brief.add(EffectKind::Speed, 0, 1.0F);
        CHECK(brief.tick(0.5F).expired.empty() && brief.has(EffectKind::Speed));
        t = brief.tick(0.6F);
        CHECK(t.expired.size() == 1 && t.expired[0] == EffectKind::Speed && !brief.has(EffectKind::Speed));
        brief.add(EffectKind::Speed, 0, 5.0F);
        brief.clear();
        CHECK(brief.active().empty() && brief.tick(0.0F).expired.empty());

        // Vitals: absorption soaks first, resistance scales.
        Vitals v;
        v.absorption = 4.0F;
        CHECK(near(v.damage(3.0F), 3.0F) && near(v.health, kMaxHealth) && near(v.absorption, 1.0F));
        CHECK(near(v.damage(3.0F), 3.0F) && near(v.health, kMaxHealth - 2.0F) && near(v.absorption, 0.0F));
        Vitals scaled;
        scaled.damage_scale = 0.5F;
        scaled.absorption = 4.0F;
        CHECK(near(scaled.damage(10.0F), 5.0F) && near(scaled.health, kMaxHealth - 1.0F) && near(scaled.absorption, 0.0F));
        Vitals plain;
        CHECK(near(plain.damage(100.0F), kMaxHealth) && plain.dead());

        // Food effects.
        auto food = [](const char* key, float roll) {
            const ItemInfo* info = find_item_by_key(key);
            CHECK(info != nullptr);
            return food_effects(*info, roll);
        };
        auto key_item = [](const char* key) {
            const ItemInfo* info = find_item_by_key(key);
            CHECK(info != nullptr);
            return info;
        };
        std::vector<EffectInstance> e = food("golden_apple", 0.5F);
        CHECK(e.size() == 1 && e[0].kind == EffectKind::Absorption && e[0].amplifier == 0 && near(e[0].seconds, 120.0F));
        e = food("enchanted_golden_apple", 0.5F);
        CHECK(e.size() == 3 && e[0].amplifier == 3 && e[1].kind == EffectKind::Resistance && near(e[2].seconds, 300.0F));
        CHECK(food("rotten_flesh", 0.5F).size() == 1 && food("rotten_flesh", 0.9F).empty());
        CHECK(food("chicken", 0.2F).size() == 1 && food("chicken", 0.5F).empty());
        e = food("spider_eye", 0.99F);
        CHECK(e.size() == 1 && e[0].kind == EffectKind::Poison && near(e[0].seconds, 5.0F));
        CHECK(food("poisonous_potato", 0.5F).size() == 1 && food("poisonous_potato", 0.7F).empty());
        CHECK(food("pufferfish", 0.5F).size() == 2);
        CHECK(food("beef", 0.0F).empty() && food("bread", 0.0F).empty());
        CHECK(cures_poison(*key_item("honey_bottle")) && !cures_poison(*key_item("bread")));
        CHECK(teleports_player(*key_item("chorus_fruit")) && !teleports_player(*key_item("bread")));

        CHECK(effect_name(EffectKind::FireResistance) == "Fire Resistance" && effect_name(EffectKind::Speed) == "Speed");
        CHECK(roman_level(0) == "I" && roman_level(4) == "V" && roman_level(9) == "X" && roman_level(10) == "11");
        CHECK(format_effect_time(30.0F) == "0:30" && format_effect_time(125.1F) == "2:06" && format_effect_time(0.0F) == "0:00" &&
              format_effect_time(59.2F) == "1:00");
    }

    std::cout << "gameplay tests passed\n";
    return 0;
}
