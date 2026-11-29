#include "block_inventory.hpp"
#include "font.hpp"
#include "gamemode.hpp"
#include "png.hpp"
#include "png_write.hpp"
#include "survival.hpp"

#include <cmath>
#include <iostream>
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

    std::cout << "gameplay tests passed\n";
    return 0;
}
