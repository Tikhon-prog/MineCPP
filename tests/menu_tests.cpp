#include "menu_layout.hpp"
#include "pause_menu.hpp"
#include "settings.hpp"

#include <cmath>
#include <iostream>
#include <stdexcept>

using namespace minecpp;

#define CHECK(expression) do { if (!(expression)) throw std::runtime_error("Test failed: " #expression); } while (false)

int main() {
    // GUI scale.
    {
        CHECK(gui_scale(320, 240) == 1);
        CHECK(gui_scale(640, 480) == 2);
        CHECK(gui_scale(1280, 720) == 3);          // 720/3 = 240 fits, 720/4 = 180 does not
        CHECK(gui_scale(1920, 1080) == 4);         // 1080/4 = 270, 1080/5 = 216 does not fit
        CHECK(gui_scale(3840, 2160) == 6);         // capped
        CHECK(gui_scale(100, 100) == 1);
    }

    // Button list: centred, in order, no overlap, hit testing.
    {
        const ListLayout layout = layout_list(10, 427.0F, 240.0F);
        CHECK(layout.items.size() == 10);
        for (std::size_t i = 0; i < layout.items.size(); ++i) {
            const GuiRect& r = layout.items[i];
            CHECK(r.w == kButtonWidth && r.h == kButtonHeight);
            CHECK(std::abs((r.x + r.w * 0.5F) - 213.5F) < 0.001F);          // horizontally centred
            if (i > 0) CHECK(r.y >= layout.items[i - 1].y + layout.items[i - 1].h);  // no overlap
        }
        CHECK(layout.items.front().y > layout.title_y);                     // title sits above the first button
        CHECK(layout.title_y >= 0.0F);
        const GuiRect& third = layout.items[2];
        CHECK(item_at(layout, third.x + 5.0F, third.y + 5.0F) == 2);
        CHECK(item_at(layout, third.x + 5.0F, third.y + third.h + 0.5F) == -1 || item_at(layout, third.x + 5.0F, third.y + third.h + 0.5F) == 3);
        CHECK(item_at(layout, -5.0F, -5.0F) == -1);
        CHECK(item_at(layout, 1000.0F, 100.0F) == -1);
        CHECK(layout_list(0, 320.0F, 240.0F).items.empty());

        CHECK(step_selection(0, 1, 10) == 1 && step_selection(9, 1, 10) == 0 && step_selection(0, -1, 10) == 9);
        CHECK(step_selection(3, 0, 10) == 3 && step_selection(0, 1, 0) == 0);
    }

    // Inventory screen.
    {
        const InventoryLayout inv = layout_inventory(320.0F, 240.0F);
        CHECK(inv.panel.w == 176.0F && inv.panel.h == 166.0F);
        CHECK(inv.panel.x == 72.0F && inv.panel.y == 37.0F);
        // Hotbar is the bottom row, main rows above it, indices 9..35 in reading order.
        CHECK(inv.slots[0].y > inv.slots[9].y && inv.slots[8].y == inv.slots[0].y);
        CHECK(inv.slots[9].y < inv.slots[18].y && inv.slots[18].y < inv.slots[27].y);
        CHECK(inv.slots[9].x == inv.slots[0].x && inv.slots[10].x == inv.slots[0].x + kSlotPitch);
        for (std::size_t i = 0; i < inv.slots.size(); ++i) {
            CHECK(inv.slots[i].x >= inv.panel.x && inv.slots[i].x + inv.slots[i].w <= inv.panel.x + inv.panel.w);
            CHECK(inv.slots[i].y >= inv.panel.y && inv.slots[i].y + inv.slots[i].h <= inv.panel.y + inv.panel.h);
            for (std::size_t j = i + 1; j < inv.slots.size(); ++j) {
                const GuiRect& a = inv.slots[i];
                const GuiRect& b = inv.slots[j];
                const bool apart = a.x + a.w <= b.x || b.x + b.w <= a.x || a.y + a.h <= b.y || b.y + b.h <= a.y;
                CHECK(apart);
            }
        }
        for (int i = 0; i < kInventorySlots; ++i) {
            const GuiRect& r = inv.slots[static_cast<std::size_t>(i)];
            CHECK(slot_at(inv, r.x + 8.0F, r.y + 8.0F) == i);
        }
        CHECK(slot_at(inv, 0.0F, 0.0F) == -1);
        // The palette lies above the main slots and does not overlap them.
        CHECK(inv.palette[17].y + kSlotSize <= inv.slots[9].y);
        CHECK(palette_at(inv, 7, inv.palette[3].x + 1.0F, inv.palette[3].y + 1.0F) == 3);
        CHECK(palette_at(inv, 3, inv.palette[3].x + 1.0F, inv.palette[3].y + 1.0F) == -1);   // not in use
        CHECK(palette_at(inv, 7, 0.0F, 0.0F) == -1);
        CHECK(palette_at(inv, 100, inv.palette[17].x + 1.0F, inv.palette[17].y + 1.0F) == 17);   // clamped to 18
    }

    // Palette pages.
    {
        const InventoryLayout inv = layout_inventory(320.0F, 240.0F);
        for (int i = 0; i < 4; ++i) {
            const GuiRect& r = inv.armor[static_cast<std::size_t>(i)];
            CHECK(armor_at(inv, r.x + 1.0F, r.y + 1.0F) == i);
            CHECK(slot_at(inv, r.x + 1.0F, r.y + 1.0F) == -1);          // no overlap with the grid
            CHECK(r.x > inv.panel.x + inv.panel.w);                       // right of the panel
            CHECK(r.x + r.w <= 320.0F);                                   // still on a 320 wide screen
            if (i > 0) CHECK(r.y > inv.armor[static_cast<std::size_t>(i - 1)].y + r.h);
        }
        CHECK(armor_at(inv, 0.0F, 0.0F) == -1);
    }
    {
        CHECK(palette_page_count(0) == 1 && palette_page_count(18) == 1 && palette_page_count(19) == 2);
        CHECK(palette_page_count(138) == 8 && palette_page_count(144) == 8 && palette_page_count(145) == 9);
        const InventoryLayout inv = layout_inventory(320.0F, 240.0F);
        CHECK(page_button_at(inv, inv.page_prev.x + 1.0F, inv.page_prev.y + 1.0F) == 0);
        CHECK(page_button_at(inv, inv.page_next.x + 1.0F, inv.page_next.y + 1.0F) == 1);
        CHECK(page_button_at(inv, 0.0F, 0.0F) == -1);
        CHECK(inv.page_prev.x + inv.page_prev.w < inv.page_next.x);
        CHECK(inv.page_next.x + inv.page_next.w <= inv.panel.x + inv.panel.w);
        CHECK(inv.page_prev.y + inv.page_prev.h < inv.palette[0].y);      // buttons sit above the palette
    }

    // Hotbar placement, 182x22 like the game's.
    {
        const HotbarLayout hb = layout_hotbar(427.0F, 240.0F);
        CHECK(hb.bar.w == 182.0F && hb.bar.h == 22.0F && hb.bar.y == 218.0F);
        CHECK(hb.slots[0].x == hb.bar.x + 3.0F && hb.slots[8].x == hb.bar.x + 163.0F);
        CHECK(hb.slots[8].x + hb.slots[8].w <= hb.bar.x + hb.bar.w);
    }

    // Pause menu.
    {
        Settings s;
        GameMode mode = GameMode::Survival;
        CHECK(pause_label(PauseItem::Resume, s, mode) == "Back to game");
        CHECK(pause_label(PauseItem::GameModeChoice, s, mode) == "Game mode: Survival");
        CHECK(pause_label(PauseItem::RenderDistance, s, mode) == "Render distance: 4 chunks");
        CHECK(pause_label(PauseItem::Fov, s, mode) == "FOV: 70");
        CHECK(pause_label(PauseItem::Sensitivity, s, mode) == "Mouse sensitivity: 11%");
        CHECK(pause_label(PauseItem::Vsync, s, mode) == "VSync: ON");
        CHECK(pause_label(PauseItem::Fullscreen, s, mode) == "Fullscreen: OFF");
        CHECK(pause_label(PauseItem::Textures, s, mode) == "Block textures: ON (restart)");
        CHECK(pause_label(PauseItem::Controls, s, mode) == "Controls...");
        CHECK(pause_label(PauseItem::SaveAndQuit, s, mode) == "Save and quit");
        for (int i = 0; i < kPauseItemCount; ++i) CHECK(!pause_label(static_cast<PauseItem>(i), s, mode).empty());

        CHECK(pause_activate(PauseItem::Resume, 0, s, mode).resume);
        CHECK(pause_activate(PauseItem::SaveAndQuit, 0, s, mode).quit);
        CHECK(pause_activate(PauseItem::Controls, 0, s, mode).show_controls);

        // Game mode cycles both ways.
        PauseResult r = pause_activate(PauseItem::GameModeChoice, 1, s, mode);
        CHECK(r.mode_changed && r.settings_changed && mode == GameMode::Creative);
        (void)pause_activate(PauseItem::GameModeChoice, -1, s, mode);
        CHECK(mode == GameMode::Survival);
        (void)pause_activate(PauseItem::GameModeChoice, -1, s, mode);
        CHECK(mode == GameMode::Spectator);
        (void)pause_activate(PauseItem::GameModeChoice, 0, s, mode);
        CHECK(mode == GameMode::Survival);

        // Render distance: steps, clamps on arrows, wraps on Enter.
        r = pause_activate(PauseItem::RenderDistance, 1, s, mode);
        CHECK(s.render_distance == 5 && r.render_distance_changed);
        s.render_distance = 8;
        r = pause_activate(PauseItem::RenderDistance, 1, s, mode);
        CHECK(s.render_distance == 8 && !r.render_distance_changed);
        r = pause_activate(PauseItem::RenderDistance, 0, s, mode);
        CHECK(s.render_distance == 2 && r.render_distance_changed);
        r = pause_activate(PauseItem::RenderDistance, -1, s, mode);
        CHECK(s.render_distance == 2 && !r.render_distance_changed);

        // FOV.
        s.fov = 70.0F;
        (void)pause_activate(PauseItem::Fov, 1, s, mode);
        CHECK(s.fov == 75.0F);
        (void)pause_activate(PauseItem::Fov, -1, s, mode);
        (void)pause_activate(PauseItem::Fov, -1, s, mode);
        CHECK(s.fov == 65.0F);
        s.fov = 110.0F;
        (void)pause_activate(PauseItem::Fov, 1, s, mode);
        CHECK(s.fov == 110.0F);
        (void)pause_activate(PauseItem::Fov, 0, s, mode);
        CHECK(s.fov == 30.0F);
        (void)pause_activate(PauseItem::Fov, -1, s, mode);
        CHECK(s.fov == 30.0F);

        // Sensitivity stays within 1..100 percent.
        s.mouse_sensitivity = 0.11F;
        (void)pause_activate(PauseItem::Sensitivity, 1, s, mode);
        CHECK(pause_label(PauseItem::Sensitivity, s, mode) == "Mouse sensitivity: 12%");
        s.mouse_sensitivity = 0.01F;
        (void)pause_activate(PauseItem::Sensitivity, -1, s, mode);
        CHECK(s.mouse_sensitivity >= 0.0099F && s.mouse_sensitivity <= 0.0101F);
        s.mouse_sensitivity = 1.0F;
        (void)pause_activate(PauseItem::Sensitivity, 1, s, mode);
        CHECK(s.mouse_sensitivity == 1.0F);
        (void)pause_activate(PauseItem::Sensitivity, 0, s, mode);
        CHECK(s.mouse_sensitivity >= 0.0099F && s.mouse_sensitivity <= 0.0101F);

        // Toggles.
        r = pause_activate(PauseItem::Vsync, 0, s, mode);
        CHECK(!s.vsync && r.vsync_changed && r.settings_changed);
        r = pause_activate(PauseItem::Fullscreen, 0, s, mode);
        CHECK(r.fullscreen_changed && r.settings_changed && !s.fullscreen);   // the renderer flips the setting itself
        r = pause_activate(PauseItem::Textures, 0, s, mode);
        CHECK(!s.textures && r.settings_changed);

        CHECK(kControlHelp.size() == 28);
        for (const ControlHelp& line : kControlHelp) CHECK(!line.keys.empty() && !line.action.empty());
    }

    // game_mode in the settings file.
    {
        CHECK(Settings{}.game_mode == "creative");
        SettingsLoad load = parse_settings("game_mode = Creative\n");
        CHECK(load.warnings.empty() && load.settings.game_mode == "creative");
        load = parse_settings("game_mode = SURVIVAL\n");
        CHECK(load.settings.game_mode == "survival");
        load = parse_settings("game_mode = 3\n");
        CHECK(load.settings.game_mode == "spectator");
        load = parse_settings("game_mode = hardcore\n");
        CHECK(load.warnings.size() == 1 && load.settings.game_mode == "creative");   // bad value keeps the default
        Settings s;
        s.game_mode = "adventure";
        CHECK(parse_settings(format_settings(s)).settings.game_mode == "adventure");
    }

    std::cout << "menu tests passed\n";
    return 0;
}
