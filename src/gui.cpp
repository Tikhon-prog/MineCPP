#define GLFW_INCLUDE_NONE
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif
#ifdef __APPLE__
#define GL_SILENCE_DEPRECATION
#include <OpenGL/gl.h>
#else
#include <GL/gl.h>
#endif

#include "gui.hpp"

#include "font.hpp"
#include "png.hpp"

#include <algorithm>
#include <array>
#include <exception>
#include <vector>

#ifndef GL_CLAMP_TO_EDGE
#define GL_CLAMP_TO_EDGE 0x812F
#endif

namespace minecpp {

Sprite Gui::load_sprite(const std::filesystem::path& file) {
    Sprite sprite;
    try {
        const Image image = load_png_file(file);
        if (image.width <= 0 || image.height <= 0) return sprite;
        GLuint id = 0;
        glGenTextures(1, &id);
        if (id == 0) return sprite;
        glBindTexture(GL_TEXTURE_2D, id);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, image.width, image.height, 0, GL_RGBA, GL_UNSIGNED_BYTE,
                     image.rgba.data());
        sprite.id = id;
        sprite.width = image.width;
        sprite.height = image.height;
    } catch (const std::exception&) {
        // Missing or unreadable sprite: the caller draws a flat fallback.
    }
    return sprite;
}

void Gui::free_sprite(Sprite& sprite) {
    if (sprite.id != 0) {
        const GLuint id = sprite.id;
        glDeleteTextures(1, &id);
    }
    sprite = Sprite{};
}

void Gui::begin(int framebuffer_width, int framebuffer_height) {
    scale_ = gui_scale(framebuffer_width, framebuffer_height);
    width_ = static_cast<float>(framebuffer_width) / static_cast<float>(scale_);
    height_ = static_cast<float>(framebuffer_height) / static_cast<float>(scale_);

    glDisable(GL_DEPTH_TEST);
    glDisable(GL_TEXTURE_2D);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glMatrixMode(GL_PROJECTION);
    glPushMatrix();
    glLoadIdentity();
    glOrtho(0.0, static_cast<double>(width_), static_cast<double>(height_), 0.0, -1.0, 1.0);
    glMatrixMode(GL_MODELVIEW);
    glPushMatrix();
    glLoadIdentity();
}

void Gui::end() {
    glMatrixMode(GL_PROJECTION);
    glPopMatrix();
    glMatrixMode(GL_MODELVIEW);
    glPopMatrix();
    glDisable(GL_TEXTURE_2D);
    glDisable(GL_ALPHA_TEST);
    glDisable(GL_BLEND);
    glEnable(GL_DEPTH_TEST);
    glColor4f(1.0F, 1.0F, 1.0F, 1.0F);
}

float Gui::to_gui_x(double cursor_x, int window_width) const {
    if (window_width <= 0) return 0.0F;
    return static_cast<float>(cursor_x / static_cast<double>(window_width)) * width_;
}

float Gui::to_gui_y(double cursor_y, int window_height) const {
    if (window_height <= 0) return 0.0F;
    return static_cast<float>(cursor_y / static_cast<double>(window_height)) * height_;
}

void Gui::rect(const GuiRect& r, float red, float green, float blue, float alpha) const {
    rect(r.x, r.y, r.w, r.h, red, green, blue, alpha);
}

void Gui::rect(float x, float y, float w, float h, float red, float green, float blue, float alpha) const {
    glColor4f(red, green, blue, alpha);
    glBegin(GL_QUADS);
    glVertex2f(x, y);
    glVertex2f(x + w, y);
    glVertex2f(x + w, y + h);
    glVertex2f(x, y + h);
    glEnd();
}

void Gui::outline(const GuiRect& r, float border, float red, float green, float blue, float alpha) const {
    rect(r.x, r.y, r.w, border, red, green, blue, alpha);
    rect(r.x, r.y + r.h - border, r.w, border, red, green, blue, alpha);
    rect(r.x, r.y + border, border, r.h - 2.0F * border, red, green, blue, alpha);
    rect(r.x + r.w - border, r.y + border, border, r.h - 2.0F * border, red, green, blue, alpha);
}

void Gui::text(float x, float y, std::string_view text, float red, float green, float blue, float size,
               bool shadow) const {
    auto draw = [&](float ox, float oy, float r, float g, float b) {
        glColor4f(r, g, b, 1.0F);
        glBegin(GL_QUADS);
        float pen = x + ox;
        for (const char c : text) {
            const Glyph& glyph = glyph_for(c);
            for (int row = 0; row < kGlyphHeight; ++row) {
                for (int col = 0; col < kGlyphWidth; ++col) {
                    if (!glyph.pixel(col, row)) continue;
                    const float px = pen + static_cast<float>(col) * size;
                    const float py = y + oy + static_cast<float>(row) * size;
                    glVertex2f(px, py);
                    glVertex2f(px + size, py);
                    glVertex2f(px + size, py + size);
                    glVertex2f(px, py + size);
                }
            }
            pen += static_cast<float>(kGlyphWidth + 1) * size;
        }
        glEnd();
    };
    if (shadow) draw(size, size, red * 0.25F, green * 0.25F, blue * 0.25F);
    draw(0.0F, 0.0F, red, green, blue);
}

void Gui::text_centered(float centre_x, float y, std::string_view text, float red, float green, float blue,
                        float size, bool shadow) const {
    const float w = static_cast<float>(text_width(text)) * size;
    this->text(centre_x - w * 0.5F, y, text, red, green, blue, size, shadow);
}

void Gui::sprite(const Sprite& sprite, const GuiRect& r, float alpha) const {
    if (!sprite.ok()) return;
    glEnable(GL_TEXTURE_2D);
    glBindTexture(GL_TEXTURE_2D, sprite.id);
    glColor4f(1.0F, 1.0F, 1.0F, alpha);
    glBegin(GL_QUADS);
    glTexCoord2f(0.0F, 0.0F); glVertex2f(r.x, r.y);
    glTexCoord2f(1.0F, 0.0F); glVertex2f(r.x + r.w, r.y);
    glTexCoord2f(1.0F, 1.0F); glVertex2f(r.x + r.w, r.y + r.h);
    glTexCoord2f(0.0F, 1.0F); glVertex2f(r.x, r.y + r.h);
    glEnd();
    glDisable(GL_TEXTURE_2D);
}

void Gui::block_icon(Block block, const GuiRect& area) const {
    if (block == Block::Air) return;
    const float cx = area.x + area.w * 0.5F;
    const float cy = area.y + area.h * 0.5F;
    const float h = area.h * 0.5F;       // half height of the cube
    const float a = h * 0.866F;          // half width

    struct Corner { float x, y, u, v; };
    struct Face { Corner c[4]; float shade; FaceKind kind; };
    const std::array<Face, 3> faces{{
        {{{cx, cy - h, 0.0F, 0.0F}, {cx + a, cy - h * 0.5F, 1.0F, 0.0F}, {cx, cy, 1.0F, 1.0F}, {cx - a, cy - h * 0.5F, 0.0F, 1.0F}},
         1.00F, FaceKind::Top},
        {{{cx - a, cy - h * 0.5F, 0.0F, 0.0F}, {cx, cy, 1.0F, 0.0F}, {cx, cy + h, 1.0F, 1.0F}, {cx - a, cy + h * 0.5F, 0.0F, 1.0F}},
         0.78F, FaceKind::Side},
        {{{cx, cy, 0.0F, 0.0F}, {cx + a, cy - h * 0.5F, 1.0F, 0.0F}, {cx + a, cy + h * 0.5F, 1.0F, 1.0F}, {cx, cy + h, 0.0F, 1.0F}},
         0.58F, FaceKind::Side},
    }};

    const bool use_atlas = textured_ && uv_ != nullptr && atlas_texture_ != 0;
    if (use_atlas) {
        glEnable(GL_TEXTURE_2D);
        glBindTexture(GL_TEXTURE_2D, atlas_texture_);
        glEnable(GL_ALPHA_TEST);
        glAlphaFunc(GL_GREATER, 0.5F);
    }
    for (const Face& face : faces) {
        if (use_atlas) {
            const UvRect uv = uv_->uv[static_cast<std::size_t>(tile_for(block, face.kind))];
            glColor4f(face.shade, face.shade, face.shade, 1.0F);
            glBegin(GL_QUADS);
            for (const Corner& corner : face.c) {
                glTexCoord2f(uv.u0 + corner.u * (uv.u1 - uv.u0), uv.v0 + corner.v * (uv.v1 - uv.v0));
                glVertex2f(corner.x, corner.y);
            }
            glEnd();
        } else {
            const Color3 colour = block_color(block, face.shade);
            glColor4f(colour.r, colour.g, colour.b, 1.0F);
            glBegin(GL_QUADS);
            for (const Corner& corner : face.c) glVertex2f(corner.x, corner.y);
            glEnd();
        }
    }
    if (use_atlas) {
        glDisable(GL_ALPHA_TEST);
        glDisable(GL_TEXTURE_2D);
    }
}

void Gui::button(const GuiRect& r, std::string_view label, bool hovered) const {
    rect(r, 0.0F, 0.0F, 0.0F, 1.0F);
    rect(r.x + 1.0F, r.y + 1.0F, r.w - 2.0F, r.h - 2.0F, hovered ? 0.43F : 0.38F, hovered ? 0.45F : 0.38F, hovered ? 0.65F : 0.38F);
    rect(r.x + 1.0F, r.y + 1.0F, r.w - 2.0F, 1.0F, 0.65F, 0.65F, 0.65F);                    // light top edge
    rect(r.x + 1.0F, r.y + r.h - 2.0F, r.w - 2.0F, 1.0F, 0.22F, 0.22F, 0.22F);               // dark bottom edge
    const float size = 1.0F;
    const float label_height = static_cast<float>(kGlyphHeight) * size;
    text_centered(r.x + r.w * 0.5F, r.y + (r.h - label_height) * 0.5F, label, hovered ? 1.0F : 0.9F,
                  hovered ? 1.0F : 0.9F, hovered ? 0.65F : 0.9F, size);
}

}  // namespace minecpp
