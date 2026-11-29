#pragma once

// Screen layout for menus and the inventory, in "GUI units". One GUI unit is
// `gui_scale` screen pixels, so the same numbers work at any resolution. Pure
// geometry, no OpenGL.

#include <algorithm>
#include <array>
#include <cstddef>
#include <vector>

namespace minecpp {

struct GuiRect {
    float x = 0.0F;
    float y = 0.0F;
    float w = 0.0F;
    float h = 0.0F;

    [[nodiscard]] bool contains(float px, float py) const {
        return px >= x && px < x + w && py >= y && py < y + h;
    }
};

// Largest whole-number scale (1..6) that keeps the screen at least 320x240 units.
inline int gui_scale(int framebuffer_width, int framebuffer_height) {
    int scale = 1;
    while (scale < 6 && framebuffer_width / (scale + 1) >= 320 && framebuffer_height / (scale + 1) >= 240) ++scale;
    return scale;
}

// A vertical list of buttons, centred.
struct ListLayout {
    std::vector<GuiRect> items;
    float title_y = 0.0F;
};

inline constexpr float kButtonWidth = 180.0F;
inline constexpr float kButtonHeight = 14.0F;
inline constexpr float kButtonGap = 2.0F;

inline ListLayout layout_list(std::size_t count, float view_width, float view_height) {
    ListLayout layout;
    const float n = static_cast<float>(count);
    const float total = n * kButtonHeight + (n > 0.0F ? (n - 1.0F) * kButtonGap : 0.0F);
    const float top = std::max(16.0F, (view_height - total) * 0.5F + 6.0F);
    layout.title_y = std::max(4.0F, top - 14.0F);
    for (std::size_t i = 0; i < count; ++i) {
        layout.items.push_back({(view_width - kButtonWidth) * 0.5F,
                                top + static_cast<float>(i) * (kButtonHeight + kButtonGap),
                                kButtonWidth, kButtonHeight});
    }
    return layout;
}

// Index of the button under (x, y), or -1.
inline int item_at(const ListLayout& layout, float x, float y) {
    for (std::size_t i = 0; i < layout.items.size(); ++i) {
        if (layout.items[i].contains(x, y)) return static_cast<int>(i);
    }
    return -1;
}

// Moves a selection up or down, wrapping around.
inline int step_selection(int index, int delta, int count) {
    if (count <= 0) return 0;
    const int next = (index + delta) % count;
    return next < 0 ? next + count : next;
}

inline constexpr int kInventorySlots = 36;
inline constexpr int kHotbarSlotCount = 9;
inline constexpr int kPaletteSlots = 18;
inline constexpr float kSlotPitch = 18.0F;
inline constexpr float kSlotSize = 16.0F;

// The inventory screen: panel 176x166 with the hotbar at the bottom, three rows
// of main slots above it, and (creative) a palette of blocks at the top.
struct InventoryLayout {
    GuiRect panel;
    std::array<GuiRect, kInventorySlots> slots{};   // 0-8 hotbar, 9-35 main
    std::array<GuiRect, kPaletteSlots> palette{};
    GuiRect page_prev;   // creative palette page buttons
    GuiRect page_next;
    std::array<GuiRect, 4> armor{};   // helmet, chestplate, leggings, boots (right of the panel)
    std::array<GuiRect, 9> craft{};   // 3x3 crafting grid (survival), row by row
    GuiRect craft_out;                // crafting result
};

inline InventoryLayout layout_inventory(float view_width, float view_height) {
    InventoryLayout layout;
    layout.panel = {(view_width - 176.0F) * 0.5F, (view_height - 166.0F) * 0.5F, 176.0F, 166.0F};
    const float px = layout.panel.x;
    const float py = layout.panel.y;
    for (int i = 0; i < kHotbarSlotCount; ++i) {
        layout.slots[static_cast<std::size_t>(i)] = {px + 8.0F + static_cast<float>(i) * kSlotPitch, py + 142.0F, kSlotSize, kSlotSize};
    }
    for (int row = 0; row < 3; ++row) {
        for (int col = 0; col < 9; ++col) {
            layout.slots[static_cast<std::size_t>(9 + row * 9 + col)] =
                {px + 8.0F + static_cast<float>(col) * kSlotPitch, py + 84.0F + static_cast<float>(row) * kSlotPitch, kSlotSize, kSlotSize};
        }
    }
    for (int i = 0; i < kPaletteSlots; ++i) {
        layout.palette[static_cast<std::size_t>(i)] =
            {px + 8.0F + static_cast<float>(i % 9) * kSlotPitch, py + 18.0F + static_cast<float>(i / 9) * kSlotPitch, kSlotSize, kSlotSize};
    }
    layout.page_prev = {px + 112.0F, py + 4.0F, 11.0F, 11.0F};
    layout.page_next = {px + 157.0F, py + 4.0F, 11.0F, 11.0F};
    for (int i = 0; i < 4; ++i) {
        layout.armor[static_cast<std::size_t>(i)] = {px + 176.0F + 8.0F, py + 18.0F + static_cast<float>(i) * kSlotPitch, kSlotSize, kSlotSize};
    }
    for (int i = 0; i < 9; ++i) {
        layout.craft[static_cast<std::size_t>(i)] =
            {px + 20.0F + static_cast<float>(i % 3) * kSlotPitch, py + 18.0F + static_cast<float>(i / 3) * kSlotPitch, kSlotSize, kSlotSize};
    }
    layout.craft_out = {px + 112.0F, py + 36.0F, kSlotSize, kSlotSize};
    return layout;
}

// -1 = none, else 0..8 in the crafting grid.
inline int craft_at(const InventoryLayout& layout, float x, float y) {
    for (std::size_t i = 0; i < layout.craft.size(); ++i) {
        if (layout.craft[i].contains(x, y)) return static_cast<int>(i);
    }
    return -1;
}

// Number of palette pages needed for `entries` entries.
inline int palette_page_count(int entries) {
    return std::max(1, (entries + kPaletteSlots - 1) / kPaletteSlots);
}

// -1 = none, 0 = previous page, 1 = next page.
inline int page_button_at(const InventoryLayout& layout, float x, float y) {
    if (layout.page_prev.contains(x, y)) return 0;
    if (layout.page_next.contains(x, y)) return 1;
    return -1;
}

// -1 = none, else 0..3.
inline int armor_at(const InventoryLayout& layout, float x, float y) {
    for (std::size_t i = 0; i < layout.armor.size(); ++i) {
        if (layout.armor[i].contains(x, y)) return static_cast<int>(i);
    }
    return -1;
}

inline int slot_at(const InventoryLayout& layout, float x, float y) {
    for (std::size_t i = 0; i < layout.slots.size(); ++i) {
        if (layout.slots[i].contains(x, y)) return static_cast<int>(i);
    }
    return -1;
}

// `used` = how many palette entries exist.
inline int palette_at(const InventoryLayout& layout, int used, float x, float y) {
    for (int i = 0; i < std::min(used, kPaletteSlots); ++i) {
        if (layout.palette[static_cast<std::size_t>(i)].contains(x, y)) return i;
    }
    return -1;
}

// The on-screen hotbar (182x22 like the game's), bottom centre.
struct HotbarLayout {
    GuiRect bar;
    std::array<GuiRect, kHotbarSlotCount> slots{};   // icon areas, 16x16
};

inline HotbarLayout layout_hotbar(float view_width, float view_height) {
    HotbarLayout layout;
    layout.bar = {(view_width - 182.0F) * 0.5F, view_height - 22.0F, 182.0F, 22.0F};
    for (int i = 0; i < kHotbarSlotCount; ++i) {
        layout.slots[static_cast<std::size_t>(i)] = {layout.bar.x + 3.0F + static_cast<float>(i) * 20.0F, layout.bar.y + 3.0F, kSlotSize, kSlotSize};
    }
    return layout;
}

}  // namespace minecpp
