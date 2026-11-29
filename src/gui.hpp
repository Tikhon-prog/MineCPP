#pragma once

// 2D drawing for the HUD and menus (OpenGL 2.1 immediate mode). Coordinates
// are GUI units: one unit = `scale()` screen pixels, origin top-left.

#include "block.hpp"
#include "menu_layout.hpp"
#include "tiles.hpp"

#include <filesystem>
#include <string_view>

namespace minecpp {

struct Sprite {
    unsigned int id = 0;   // OpenGL texture, 0 = not loaded
    int width = 0;
    int height = 0;
    [[nodiscard]] bool ok() const { return id != 0; }
};

class Gui {
public:
    // Loads a PNG as a texture. Returns an empty sprite when the file is
    // missing or unreadable. Needs a current OpenGL context.
    [[nodiscard]] static Sprite load_sprite(const std::filesystem::path& file);
    static void free_sprite(Sprite& sprite);

    // The block atlas used for block icons. `uv` must outlive the Gui.
    void set_atlas(unsigned int texture, const TileUvTable* uv, bool textured) {
        atlas_texture_ = texture;
        uv_ = uv;
        textured_ = textured;
    }

    void begin(int framebuffer_width, int framebuffer_height);
    void end();

    [[nodiscard]] float width() const { return width_; }
    [[nodiscard]] float height() const { return height_; }
    [[nodiscard]] int scale() const { return scale_; }

    // Cursor position in window coordinates -> GUI units.
    [[nodiscard]] float to_gui_x(double cursor_x, int window_width) const;
    [[nodiscard]] float to_gui_y(double cursor_y, int window_height) const;

    void rect(const GuiRect& r, float red, float green, float blue, float alpha = 1.0F) const;
    void rect(float x, float y, float w, float h, float red, float green, float blue, float alpha = 1.0F) const;
    // Frame of `border` units around the inside of `r`.
    void outline(const GuiRect& r, float border, float red, float green, float blue, float alpha = 1.0F) const;

    void text(float x, float y, std::string_view text, float red, float green, float blue, float size = 1.0F,
              bool shadow = true) const;
    void text_centered(float centre_x, float y, std::string_view text, float red, float green, float blue,
                       float size = 1.0F, bool shadow = true) const;

    void sprite(const Sprite& sprite, const GuiRect& r, float alpha = 1.0F) const;
    // A Minecraft-style isometric cube of `block` inside `area`.
    void block_icon(Block block, const GuiRect& area) const;

    // A beveled button in the style of the game's menus.
    void button(const GuiRect& r, std::string_view label, bool hovered) const;

private:
    int scale_ = 1;
    float width_ = 320.0F;
    float height_ = 240.0F;
    unsigned int atlas_texture_ = 0;
    const TileUvTable* uv_ = nullptr;
    bool textured_ = false;
};

}  // namespace minecpp
