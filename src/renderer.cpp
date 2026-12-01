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
#include <GLFW/glfw3.h>

#include "renderer.hpp"

#include "math.hpp"
#include "font.hpp"
#include "png_write.hpp"
#include "texture_atlas.hpp"
#include "tiles.hpp"
#include "tool_use.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <ctime>
#include <iomanip>
#include <iostream>
#include <map>
#include <fstream>
#include <sstream>
#include <system_error>
#include <stdexcept>
#include <thread>
#include <utility>
#include <vector>

#ifndef GL_CLAMP_TO_EDGE
#define GL_CLAMP_TO_EDGE 0x812F
#endif

namespace minecpp {
namespace {

constexpr float kPlayerHeight = 1.8F;
constexpr float kPlayerRadius = 0.30F;
constexpr float kEyeHeight = 1.62F;
constexpr float kSneakEyeHeight = 1.27F;
constexpr float kReach = 5.0F;
constexpr float kPi = 3.14159265358979323846F;
constexpr const char* kVersion = "0.9.0";
constexpr float kAttackReach = 3.0F;

// Blocks offered first by the creative inventory (items follow).
constexpr std::array<Block, 18> kBlockPalette{
    Block::Grass,        Block::Dirt,   Block::Stone,       Block::Sand,    Block::Wood,        Block::Leaves,
    Block::Bedrock,      Block::Water,  Block::Planks,      Block::Cobblestone, Block::CraftingTable, Block::Furnace,
    Block::CoalOre,      Block::IronOre, Block::Gravel,     Block::Farmland, Block::DirtPath,   Block::StrippedLog,
};

// Emits the six faces of a box (call between glBegin(GL_QUADS) and glEnd).
void emit_box(float cx, float cy, float cz, float hx, float hy, float hz, const Color3& c) {
    static constexpr float kShade[6] = {1.0F, 0.5F, 0.8F, 0.8F, 0.65F, 0.65F};
    static constexpr float kFaces[6][4][3] = {
        {{-1, 1, -1}, {-1, 1, 1}, {1, 1, 1}, {1, 1, -1}},      // top
        {{-1, -1, -1}, {1, -1, -1}, {1, -1, 1}, {-1, -1, 1}},  // bottom
        {{-1, -1, 1}, {1, -1, 1}, {1, 1, 1}, {-1, 1, 1}},      // +z
        {{-1, -1, -1}, {-1, 1, -1}, {1, 1, -1}, {1, -1, -1}},  // -z
        {{-1, -1, -1}, {-1, -1, 1}, {-1, 1, 1}, {-1, 1, -1}},  // -x
        {{1, -1, -1}, {1, 1, -1}, {1, 1, 1}, {1, -1, 1}},      // +x
    };
    for (int f = 0; f < 6; ++f) {
        glColor3f(c.r * kShade[f], c.g * kShade[f], c.b * kShade[f]);
        for (int v = 0; v < 4; ++v) {
            glVertex3f(cx + kFaces[f][v][0] * hx, cy + kFaces[f][v][1] * hy, cz + kFaces[f][v][2] * hz);
        }
    }
}

std::string slot_name(const BlockSlot& slot) {
    if (slot.is_item()) {
        const ItemInfo* info = slot.info();
        return info != nullptr ? info->name : std::string("Item");
    }
    return std::string(block_name(slot.block));
}

const char* tool_name(ToolKind kind) {
    switch (kind) {
        case ToolKind::Sword: return "Sword";
        case ToolKind::Pickaxe: return "Pickaxe";
        case ToolKind::Axe: return "Axe";
        case ToolKind::Shovel: return "Shovel";
        case ToolKind::Hoe: return "Hoe";
        case ToolKind::Shears: return "Shears";
        case ToolKind::None: break;
    }
    return "";
}

float radians(float degrees) { return degrees * (kPi / 180.0F); }

bool inside_player_aabb(const Vec3& feet, BlockPos block) {
    const float min_x = feet.x - kPlayerRadius;
    const float max_x = feet.x + kPlayerRadius;
    const float min_y = feet.y;
    const float max_y = feet.y + kPlayerHeight;
    const float min_z = feet.z - kPlayerRadius;
    const float max_z = feet.z + kPlayerRadius;
    return static_cast<float>(block.x + 1) > min_x && static_cast<float>(block.x) < max_x &&
           static_cast<float>(block.y + 1) > min_y && static_cast<float>(block.y) < max_y &&
           static_cast<float>(block.z + 1) > min_z && static_cast<float>(block.z) < max_z;
}

// An axis-aligned box in the current model space, flat colour with face shading.
void draw_box(const Vec3& lo, const Vec3& hi, float r, float g, float b) {
    const float x0 = lo.x, y0 = lo.y, z0 = lo.z, x1 = hi.x, y1 = hi.y, z1 = hi.z;
    auto face = [&](float shade, float ax, float ay, float az, float bx, float by, float bz,
                    float cx, float cy, float cz, float dx, float dy, float dz) {
        glColor3f(r * shade, g * shade, b * shade);
        glVertex3f(ax, ay, az); glVertex3f(bx, by, bz); glVertex3f(cx, cy, cz); glVertex3f(dx, dy, dz);
    };
    glBegin(GL_QUADS);
    face(1.00F, x0, y1, z0, x0, y1, z1, x1, y1, z1, x1, y1, z0);   // top
    face(0.52F, x0, y0, z0, x1, y0, z0, x1, y0, z1, x0, y0, z1);   // bottom
    face(0.78F, x1, y0, z0, x1, y1, z0, x1, y1, z1, x1, y0, z1);   // +x (front)
    face(0.66F, x0, y0, z0, x0, y0, z1, x0, y1, z1, x0, y1, z0);   // -x
    face(0.72F, x0, y0, z1, x1, y0, z1, x1, y1, z1, x0, y1, z1);   // +z
    face(0.86F, x0, y0, z0, x0, y1, z0, x1, y1, z0, x1, y0, z0);   // -z
    glEnd();
}

std::string facing_name(float yaw) {
    float y = std::fmod(yaw, 360.0F);
    if (y < 0.0F) y += 360.0F;
    static const char* names[4] = {"east (+X)", "south (+Z)", "west (-X)", "north (-Z)"};
    return names[static_cast<int>(std::floor((y + 45.0F) / 90.0F)) % 4];
}

std::string format_fixed(float value, int digits) {
    std::ostringstream out;
    out << std::fixed << std::setprecision(digits) << value;
    return out.str();
}

} // namespace

Game::Game(std::filesystem::path world_path, std::uint32_t seed, bool seed_explicit,
           Settings settings, std::filesystem::path settings_path, std::filesystem::path texture_dir)
    : world_path_(std::move(world_path)),
      settings_(std::move(settings)),
      settings_path_(std::move(settings_path)),
      texture_dir_(std::move(texture_dir)),
      world_(seed, settings_.render_distance) {
    settings_.clamp();
    windowed_width_ = settings_.window_width;
    windowed_height_ = settings_.window_height;
    if (!parse_game_mode(settings_.game_mode, mode_)) mode_ = GameMode::Creative;
    build_palette();
    world_.load(world_path_, seed_explicit);
}

Game::~Game() {
    Gui::free_sprite(hotbar_sprite_);
    Gui::free_sprite(selection_sprite_);
    Gui::free_sprite(heart_container_);
    Gui::free_sprite(heart_full_);
    Gui::free_sprite(heart_half_);
    Gui::free_sprite(air_sprite_);
    for (auto& entry : item_sprites_) Gui::free_sprite(entry.second);
    if (atlas_texture_ != 0) {
        glDeleteTextures(1, &atlas_texture_);
    }
    if (window_) {
        glfwDestroyWindow(window_);
        glfwTerminate();
    }
}

void Game::show_notice(const std::string& text) {
    notice_ = text;
    notice_until_ = glfwGetTime() + 2.5;
}

bool Game::key_pressed_once(int key) {
    const bool down = glfwGetKey(window_, key) == GLFW_PRESS;
    bool& previous = hotkey_state_[key];
    const bool fired = down && !previous;
    previous = down;
    return fired;
}

void Game::toggle_fullscreen() {
    if (glfwGetWindowMonitor(window_) == nullptr) {
        GLFWmonitor* monitor = glfwGetPrimaryMonitor();
        const GLFWvidmode* mode = monitor != nullptr ? glfwGetVideoMode(monitor) : nullptr;
        if (mode == nullptr) return;
        glfwGetWindowPos(window_, &windowed_x_, &windowed_y_);
        glfwGetWindowSize(window_, &windowed_width_, &windowed_height_);
        glfwSetWindowMonitor(window_, monitor, 0, 0, mode->width, mode->height, mode->refreshRate);
        settings_.fullscreen = true;
    } else {
        glfwSetWindowMonitor(window_, nullptr, windowed_x_, windowed_y_, windowed_width_, windowed_height_, 0);
        settings_.fullscreen = false;
    }
    glfwSwapInterval(settings_.vsync ? 1 : 0);
    first_mouse_ = true;
    settings_dirty_ = true;
}

void Game::set_screen(Screen screen) {
    if (screen_ == Screen::Inventory && screen != Screen::Inventory) close_inventory();
    screen_ = screen;
    if (screen == Screen::Pause) pause_index_ = 0;
    glfwSetInputMode(window_, GLFW_CURSOR, screen_ == Screen::None ? GLFW_CURSOR_DISABLED : GLFW_CURSOR_NORMAL);
    first_mouse_ = true;
}

void Game::apply_game_mode(GameMode mode, bool announce) {
    mode_ = mode;
    const GameModeRules rules = rules_for(mode_);
    settings_.game_mode = std::string(game_mode_name(mode_));
    settings_dirty_ = true;
    flying_ = mode_ == GameMode::Spectator ? true : (rules.can_fly ? flying_ : false);
    mining_active_ = false;
    mining_progress_ = 0.0F;
    if (mode_ == GameMode::Creative) fill_creative_hotbar();
    if (mode_ == GameMode::Survival) give_survival_kit();
    if (announce) show_notice("Game mode: " + std::string(game_mode_title(mode_)));
}

void Game::build_palette() {
    palette_.clear();
    for (const Block block : kBlockPalette) palette_.push_back({block, 0});
    for (const ItemInfo& item : all_items()) palette_.push_back({Block::Air, item.id});
}

BlockSlot Game::palette_stack(const PaletteEntry& entry) const {
    if (entry.item != 0) {
        const ItemInfo* info = find_item(entry.item);
        return make_item_slot(entry.item, info != nullptr ? info->max_stack : 1);
    }
    BlockSlot stack;
    stack.block = entry.block;
    stack.count = 64;
    return stack;
}

static bool hotbar_is_empty(const BlockInventory& inventory) {
    for (int i = 0; i < BlockInventory::kHotbarSlots; ++i) {
        if (!inventory.at(i).empty()) return false;
    }
    return true;
}

void Game::fill_creative_hotbar() {
    if (!hotbar_is_empty(inventory_)) return;   // keep whatever the player already has
    for (int i = 0; i < 6; ++i) inventory_.set(i, kBlockPalette[static_cast<std::size_t>(i)], 64);
    inventory_.set(6, Block::Water, 64);
    inventory_.set_slot(7, make_item_slot(find_item_by_key("diamond_pickaxe")->id, 1));
    inventory_.set_slot(8, make_item_slot(find_item_by_key("diamond_sword")->id, 1));
}

// Survival has no crafting yet, so it starts with wooden tools (stone drops
// nothing without a pickaxe) instead of an empty hotbar.
void Game::give_survival_kit() {
    if (!hotbar_is_empty(inventory_)) return;
    for (const char* key : {"wooden_pickaxe", "wooden_axe", "wooden_shovel", "wooden_sword"}) {
        (void)inventory_.add_item(find_item_by_key(key)->id, 1);
    }
    (void)inventory_.add_item(find_item_by_key("bread")->id, 8);
}

void Game::handle_hotkeys() {
    if (key_pressed_once(GLFW_KEY_F11)) {
        toggle_fullscreen();
        show_notice(settings_.fullscreen ? "Fullscreen" : "Windowed");
    }
    if (key_pressed_once(GLFW_KEY_V)) {
        settings_.vsync = !settings_.vsync;
        glfwSwapInterval(settings_.vsync ? 1 : 0);
        settings_dirty_ = true;
        show_notice(settings_.vsync ? "VSync on" : "VSync off");
    }
    if (key_pressed_once(GLFW_KEY_LEFT_BRACKET)) {
        settings_.fov -= 5.0F;
        settings_.clamp();
        settings_dirty_ = true;
        show_notice("FOV " + std::to_string(static_cast<int>(settings_.fov)));
    }
    if (key_pressed_once(GLFW_KEY_RIGHT_BRACKET)) {
        settings_.fov += 5.0F;
        settings_.clamp();
        settings_dirty_ = true;
        show_notice("FOV " + std::to_string(static_cast<int>(settings_.fov)));
    }
    if (key_pressed_once(GLFW_KEY_MINUS)) {
        settings_.mouse_sensitivity -= 0.01F;
        settings_.clamp();
        settings_dirty_ = true;
        show_notice("Mouse sensitivity " + std::to_string(static_cast<int>(settings_.mouse_sensitivity * 100.0F + 0.5F)) + "%");
    }
    if (key_pressed_once(GLFW_KEY_EQUAL)) {
        settings_.mouse_sensitivity += 0.01F;
        settings_.clamp();
        settings_dirty_ = true;
        show_notice("Mouse sensitivity " + std::to_string(static_cast<int>(settings_.mouse_sensitivity * 100.0F + 0.5F)) + "%");
    }
}

void Game::setup_textures() {
    textured_ = false;
    uv_table_ = TileUvTable{};
    if (settings_.textures && !texture_dir_.empty()) {
        const Atlas atlas = build_atlas(texture_dir_);
        if (atlas.loaded_count() > 0) {
            glGenTextures(1, &atlas_texture_);
            glBindTexture(GL_TEXTURE_2D, atlas_texture_);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
            glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
            glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, atlas.width(), atlas.height(), 0, GL_RGBA,
                         GL_UNSIGNED_BYTE, atlas.rgba.data());
            uv_table_ = atlas.uv_table();
            textured_ = true;
            std::cout << "Loaded " << atlas.loaded_count() << "/" << kTileCount
                      << " block textures from " << texture_dir_.string() << '\n';
        } else {
            std::cout << "No block textures found in " << texture_dir_.string() << "; using flat colours.\n";
        }
    }
    // Must be set before the first chunk is meshed.
    set_mesh_uv_table(uv_table_);
    gui_.set_atlas(atlas_texture_, &uv_table_, textured_);
    load_hud_sprites();
}

// The hotbar, hearts and air bubbles come from the jar when it has them
// (Minecraft 1.20.2 and newer keep them under textures/gui/sprites/hud).
void Game::load_hud_sprites() {
    if (!textured_ || texture_dir_.empty()) return;
    const std::filesystem::path hud = texture_dir_.parent_path() / "gui" / "sprites" / "hud";
    hotbar_sprite_ = Gui::load_sprite(hud / "hotbar.png");
    selection_sprite_ = Gui::load_sprite(hud / "hotbar_selection.png");
    heart_container_ = Gui::load_sprite(hud / "heart" / "container.png");
    heart_full_ = Gui::load_sprite(hud / "heart" / "full.png");
    heart_half_ = Gui::load_sprite(hud / "heart" / "half.png");
    air_sprite_ = Gui::load_sprite(hud / "air.png");
    armor_empty_ = Gui::load_sprite(hud / "armor_empty.png");
    armor_full_ = Gui::load_sprite(hud / "armor_full.png");
    armor_half_ = Gui::load_sprite(hud / "armor_half.png");
    food_empty_ = Gui::load_sprite(hud / "food_empty.png");
    food_full_ = Gui::load_sprite(hud / "food_full.png");
    food_half_ = Gui::load_sprite(hud / "food_half.png");
    const int loaded = (hotbar_sprite_.ok() ? 1 : 0) + (selection_sprite_.ok() ? 1 : 0) + (heart_container_.ok() ? 1 : 0) +
                       (heart_full_.ok() ? 1 : 0) + (heart_half_.ok() ? 1 : 0) + (air_sprite_.ok() ? 1 : 0) +
                       (food_empty_.ok() ? 1 : 0) + (food_full_.ok() ? 1 : 0) + (food_half_.ok() ? 1 : 0) +
                       (armor_empty_.ok() ? 1 : 0) + (armor_full_.ok() ? 1 : 0) + (armor_half_.ok() ? 1 : 0);
    std::cout << "HUD sprites from the jar: " << loaded << "/12" << (loaded == 0 ? " (drawing flat HUD)" : "") << '\n';
}

void Game::choose_spawn() {
    // The nearest dry column to (8, 8) that is not under a tree.
    int best_x = 8;
    int best_z = 8;
    bool found = false;
    long best_distance = 0;
    for (int z = -40; z <= 56; ++z) {
        for (int x = -40; x <= 56; ++x) {
            if (!world_.is_chunk_loaded(x, z)) continue;
            const int height = World::terrain_height(world_.seed(), x, z);
            if (height <= kSeaLevel) continue;
            if (world_.get_block(x, height + 1, z) != Block::Air || world_.get_block(x, height + 2, z) != Block::Air) continue;
            const long dx = x - 8;
            const long dz = z - 8;
            const long distance = dx * dx + dz * dz;
            if (!found || distance < best_distance) {
                found = true;
                best_distance = distance;
                best_x = x;
                best_z = z;
            }
        }
    }
    const int ground = std::max(World::terrain_height(world_.seed(), best_x, best_z), kSeaLevel);
    spawn_ = {static_cast<float>(best_x) + 0.5F, static_cast<float>(ground) + 1.02F, static_cast<float>(best_z) + 0.5F};
}

// Player state lives next to the world: "<world file>.player" (text, see player_save.hpp).
void Game::save_player() const {
    PlayerSave save;
    save.position = player_.position;
    save.yaw = player_.yaw;
    save.pitch = player_.pitch;
    save.health = vitals_.health;
    save.food = hunger_.food;
    save.saturation = hunger_.saturation;
    save.clock_ticks = clock_.ticks();
    save.selected = selected_slot_;
    for (int i = 0; i < kInventorySlots; ++i) save.inventory[static_cast<std::size_t>(i)] = inventory_.at(i);
    for (int i = 0; i < ArmorSet::kPieces; ++i) save.armor[static_cast<std::size_t>(i)] = armor_.at(i);
    for (const auto& [key, state] : furnaces_.all()) {
        SavedFurnace furnace;
        furnace.x = key[0];
        furnace.y = key[1];
        furnace.z = key[2];
        furnace.state = state;
        save.furnaces.push_back(furnace);
    }
    save.effects = effects_.active();
    save.absorption = vitals_.absorption;
    for (const auto& [key, level] : fluid_.flows()) save.flows.push_back({key[0], key[1], key[2], level});
    const std::filesystem::path path = world_path_.string() + ".player";
    const std::filesystem::path temporary = path.string() + ".tmp";
    {
        std::ofstream out(temporary, std::ios::binary | std::ios::trunc);
        if (!out) return;
        out << serialize_player(save);
        if (!out) return;
    }
    std::error_code error;
    std::filesystem::rename(temporary, path, error);
}

void Game::load_player() {
    const std::filesystem::path path = world_path_.string() + ".player";
    std::ifstream in(path, std::ios::binary);
    if (!in) return;
    std::ostringstream text;
    text << in.rdbuf();
    PlayerSave save;
    if (!parse_player(text.str(), save)) return;
    player_.position = save.position;
    player_.yaw = save.yaw;
    player_.pitch = save.pitch;
    player_.vertical_velocity = 0.0F;
    player_.grounded = false;
    last_position_ = player_.position;
    fall_ = FallTracker{};
    vitals_.reset();
    vitals_.health = save.health;
    vitals_.absorption = save.absorption;
    effects_.clear();
    for (const EffectInstance& effect : save.effects) effects_.add(effect.kind, effect.amplifier, effect.seconds);
    hunger_ = Hunger{};
    hunger_.food = save.food;
    hunger_.saturation = save.saturation;
    clock_.set_ticks(save.clock_ticks);
    selected_slot_ = save.selected;
    for (int i = 0; i < kInventorySlots; ++i) inventory_.set_slot(i, save.inventory[static_cast<std::size_t>(i)]);
    armor_ = ArmorSet{};
    for (const BlockSlot& piece : save.armor) {
        if (!piece.empty()) (void)armor_.equip(piece);   // keeps the wear
    }
    furnaces_.clear();
    for (const SavedFurnace& furnace : save.furnaces) furnaces_.at(furnace.x, furnace.y, furnace.z) = furnace.state;
    fluid_.clear();
    for (const std::array<int, 4>& flow : save.flows) fluid_.restore(flow[0], flow[1], flow[2], flow[3]);
    std::cout << "Loaded the player from " << path.string() << '\n';
}

void Game::respawn() {
    player_.position = spawn_;
    player_.vertical_velocity = 0.0F;
    player_.grounded = false;
    vitals_.reset();
    effects_.clear();
    hunger_ = Hunger{};
    eating_progress_ = 0.0F;
    last_position_ = player_.position;
    fall_ = FallTracker{};
    flying_ = mode_ == GameMode::Spectator;
    mobs_.remove_kind(MobKind::Zombie);   // no spawn camping
    attack_charge_ = 1.0F;
}

int Game::run() {
    if (!glfwInit()) throw std::runtime_error("GLFW could not initialise. Check that a display session is available.");
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 2);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 1);
    glfwWindowHint(GLFW_DOUBLEBUFFER, GLFW_TRUE);
    glfwWindowHint(GLFW_DEPTH_BITS, 24);
    GLFWmonitor* start_monitor = nullptr;
    int start_width = settings_.window_width;
    int start_height = settings_.window_height;
    if (settings_.fullscreen) {
        start_monitor = glfwGetPrimaryMonitor();
        const GLFWvidmode* mode = start_monitor != nullptr ? glfwGetVideoMode(start_monitor) : nullptr;
        if (mode != nullptr) {
            start_width = mode->width;
            start_height = mode->height;
        } else {
            start_monitor = nullptr;
        }
    }
    window_ = glfwCreateWindow(start_width, start_height, "MineCPP — preparing voxel world", start_monitor, nullptr);
    if (!window_) {
        glfwTerminate();
        throw std::runtime_error("Could not create an OpenGL window. Update your graphics driver.");
    }

    glfwMakeContextCurrent(window_);
    glfwSwapInterval(settings_.vsync ? 1 : 0);
    glfwSetWindowUserPointer(window_, this);
    glfwSetCursorPosCallback(window_, &Game::mouse_callback);
    glfwSetScrollCallback(window_, &Game::scroll_callback);
    glfwSetCharCallback(window_, &Game::char_callback);
    glfwSetKeyCallback(window_, &Game::key_callback);
    glfwSetInputMode(window_, GLFW_CURSOR, GLFW_CURSOR_DISABLED);
    glfwGetCursorPos(window_, &last_mouse_x_, &last_mouse_y_);

    glEnable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);
    glDisable(GL_TEXTURE_2D);
    glClearColor(0.53F, 0.76F, 0.94F, 1.0F);
    setup_textures();

    std::cout << "Generating the spawn area using background worker threads...\n";
    while (!glfwWindowShouldClose(window_) && !world_.has_spawn_chunk()) {
        world_.update_streaming(8, 8);
        world_.pump_jobs();
        glfwPollEvents();
        glfwSetWindowTitle(window_, ("MineCPP — generating chunks (" +
            std::to_string(world_.loaded_chunk_count()) + " ready)").c_str());
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    if (glfwWindowShouldClose(window_)) return 0;
    // Let the chunks around the spawn point arrive so the spawn search sees them.
    for (int i = 0; i < 400 && !glfwWindowShouldClose(window_); ++i) {
        world_.update_streaming(8, 8);
        world_.pump_jobs();
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }

    choose_spawn();
    respawn();
    apply_game_mode(mode_, false);
    load_player();

    double previous_time = glfwGetTime();
    last_save_ = previous_time;
    fps_window_start_ = previous_time;
    while (!glfwWindowShouldClose(window_)) {
        const double now = glfwGetTime();
        const float delta_time = static_cast<float>(std::clamp(now - previous_time, 0.0, 0.05));
        previous_time = now;

        glfwPollEvents();
        update(delta_time);
        render();
        update_window_title(now);
        glfwSwapBuffers(window_);

        ++fps_frames_;
        if (now - fps_window_start_ >= 1.0) {
            fps_ = fps_frames_;
            fps_frames_ = 0;
            fps_window_start_ = now;
        }
        if (now - last_save_ >= 20.0) {
            world_.save(world_path_);
            save_player();
            last_save_ = now;
        }
    }

    world_.save(world_path_);
    save_player();
    std::cout << "Saved world to " << world_path_.string() << '\n';
    if (settings_dirty_ && !settings_path_.empty()) {
        if (save_settings(settings_path_, settings_)) {
            std::cout << "Saved settings to " << settings_path_.string() << '\n';
        } else {
            std::cerr << "Could not write " << settings_path_.string() << '\n';
        }
    }
    return 0;
}

void Game::mouse_callback(GLFWwindow* window, double x, double y) {
    auto* game = static_cast<Game*>(glfwGetWindowUserPointer(window));
    if (game) game->on_mouse_move(x, y);
}

void Game::scroll_callback(GLFWwindow* window, double /*x*/, double y) {
    auto* game = static_cast<Game*>(glfwGetWindowUserPointer(window));
    if (game) game->scroll_accum_ += y;
}

void Game::char_callback(GLFWwindow* window, unsigned int codepoint) {
    auto* game = static_cast<Game*>(glfwGetWindowUserPointer(window));
    if (game == nullptr || game->screen_ != Screen::Chat) return;
    if (codepoint >= 32 && codepoint <= 126) game->pending_chars_.push_back(static_cast<char>(codepoint));
}

void Game::key_callback(GLFWwindow* window, int key, int /*scancode*/, int action, int /*mods*/) {
    auto* game = static_cast<Game*>(glfwGetWindowUserPointer(window));
    if (game == nullptr || game->screen_ != Screen::Chat || action == GLFW_RELEASE) return;
    if (key == GLFW_KEY_ENTER || key == GLFW_KEY_KP_ENTER || key == GLFW_KEY_BACKSPACE || key == GLFW_KEY_UP || key == GLFW_KEY_DOWN) {
        game->pending_keys_.push_back(key);
    }
}

void Game::on_mouse_move(double x, double y) {
    if (screen_ != Screen::None) return;
    if (first_mouse_) {
        last_mouse_x_ = x;
        last_mouse_y_ = y;
        first_mouse_ = false;
        return;
    }
    const double dx = x - last_mouse_x_;
    const double dy = last_mouse_y_ - y;
    last_mouse_x_ = x;
    last_mouse_y_ = y;
    player_.yaw += static_cast<float>(dx) * settings_.mouse_sensitivity;
    player_.pitch = std::clamp(player_.pitch + static_cast<float>(dy) * settings_.mouse_sensitivity, -89.0F, 89.0F);
}

Vec3 Game::look_direction() const {
    const float yaw = radians(player_.yaw);
    const float pitch = radians(player_.pitch);
    const float horizontal = std::cos(pitch);
    return normalized({horizontal * std::cos(yaw), std::sin(pitch), horizontal * std::sin(yaw)});
}

float Game::eye_height() const { return sneaking_ ? kSneakEyeHeight : kEyeHeight; }

Vec3 Game::eye_position() const { return player_.position + Vec3{0.0F, eye_height(), 0.0F}; }

bool Game::collides(const Vec3& feet) const {
    const int min_x = floor_to_int(feet.x - kPlayerRadius);
    const int max_x = floor_to_int(feet.x + kPlayerRadius);
    const int min_y = floor_to_int(feet.y + 0.001F);
    const int max_y = floor_to_int(feet.y + kPlayerHeight - 0.001F);
    const int min_z = floor_to_int(feet.z - kPlayerRadius);
    const int max_z = floor_to_int(feet.z + kPlayerRadius);

    for (int y = min_y; y <= max_y; ++y) {
        for (int z = min_z; z <= max_z; ++z) {
            for (int x = min_x; x <= max_x; ++x) {
                if (!world_.is_chunk_loaded(x, z)) return true;
                if (is_solid(world_.get_block(x, y, z))) return true;
            }
        }
    }
    return false;
}

bool Game::water_at(float x, float y, float z) const {
    return world_.get_block(floor_to_int(x), floor_to_int(y), floor_to_int(z)) == Block::Water;
}

bool Game::body_in_water() const {
    const Vec3& p = player_.position;
    return water_at(p.x, p.y + 0.1F, p.z) || water_at(p.x, p.y + 0.9F, p.z);
}

bool Game::head_in_water() const {
    const Vec3 eye = eye_position();
    return water_at(eye.x, eye.y, eye.z);
}

// Moves along one axis (0 = x, 1 = y, 2 = z) in small steps so fast movement
// cannot jump through a thin wall. Returns true when something blocked it.
bool Game::move_axis(int axis, float delta, bool no_clip, bool edge_guard) {
    if (delta == 0.0F) return false;
    const int steps = std::max(1, static_cast<int>(std::ceil(std::fabs(delta) / 0.25F)));
    const float step = delta / static_cast<float>(steps);
    for (int i = 0; i < steps; ++i) {
        Vec3 candidate = player_.position;
        if (axis == 0) candidate.x += step;
        else if (axis == 1) candidate.y += step;
        else candidate.z += step;
        if (!no_clip) {
            bool blocked = collides(candidate);
            // Sneaking on the ground stops at the edge of a block.
            if (!blocked && edge_guard && axis != 1 && !collides({candidate.x, candidate.y - 0.5F, candidate.z})) blocked = true;
            if (blocked) {
                if (axis == 1) {
                    if (step < 0.0F) player_.position.y = std::floor(candidate.y) + 1.0F;
                    else player_.position.y = std::floor(candidate.y + kPlayerHeight) - kPlayerHeight;
                }
                return true;
            }
        }
        player_.position = candidate;
    }
    return false;
}

// Elytra: Space in the air starts gliding; landing, water or taking the elytra
// off ends it. Returns true while gliding (normal movement is skipped then).
bool Game::update_glide(float delta_time, bool space_pressed) {
    const GameModeRules rules = rules_for(mode_);
    const BlockSlot& chest = armor_.at(1);
    const ItemInfo* chest_info = chest.info();
    const bool wearing = !chest.empty() && chest_info != nullptr && chest_info->key == "elytra";
    const bool in_water = body_in_water();
    if (gliding_ && (!wearing || player_.grounded || in_water || flying_ || mode_ == GameMode::Spectator)) gliding_ = false;
    if (!gliding_) {
        const bool can_start = space_pressed && wearing && !player_.grounded && !flying_ && !in_water &&
                               mode_ != GameMode::Spectator && player_.vertical_velocity < 0.0F;
        if (!can_start) return false;
        gliding_ = true;
        glide_ = ElytraFlight{};
        glide_.velocity = Vec3{0.0F, player_.vertical_velocity / 20.0F, 0.0F};
        glide_wear_ = 0.0F;
    }
    sneaking_ = false;
    sprinting_ = false;
    const Vec3 step = glide_.advance(delta_time, look_direction());
    const float speed = glide_.horizontal_speed();
    const bool blocked_x = move_axis(0, step.x, false, false);
    const bool blocked_z = move_axis(2, step.z, false, false);
    const bool blocked_y = move_axis(1, step.y, false, false);
    if (blocked_y) {
        if (step.y < 0.0F) {
            player_.grounded = true;
            gliding_ = false;
        }
        glide_.velocity.y = 0.0F;
    }
    if (blocked_x || blocked_z) {
        // Flying into a wall hurts: speed (blocks per tick) * 10 - 3.
        const float crash = elytra_crash_damage(speed);
        if (crash > 0.0F && rules.uses_health && !rules.invulnerable && vitals_.damage(crash) > 0.0F) damage_flash_ = 0.6F;
        if (blocked_x) glide_.velocity.x = 0.0F;
        if (blocked_z) glide_.velocity.z = 0.0F;
    }
    player_.vertical_velocity = glide_.velocity.y * 20.0F;
    // The elytra loses one use per second of flight.
    glide_wear_ += delta_time;
    if (glide_wear_ >= 1.0F) {
        glide_wear_ -= 1.0F;
        if (rules.uses_health && armor_.wear_piece(1, 1)) show_notice("Your Elytra broke");
    }
    if (player_.position.y < -16.0F && rules.uses_health) (void)vitals_.damage(kMaxHealth);
    return true;
}

void Game::update_player(float delta_time, bool input) {
    const GameModeRules rules = rules_for(mode_);
    auto key = [&](int k) { return input && glfwGetKey(window_, k) == GLFW_PRESS; };
    const double now = glfwGetTime();

    // Double-tap space toggles flying where allowed; spectators always fly.
    const bool space = key(GLFW_KEY_SPACE);
    const bool space_pressed = space && !space_down_;
    if (space && !space_down_) {
        if (rules.can_fly && mode_ != GameMode::Spectator && now - last_space_press_ < 0.3) {
            flying_ = !flying_;
            player_.vertical_velocity = 0.0F;
            show_notice(flying_ ? "Flying" : "Not flying");
        }
        last_space_press_ = now;
    }
    space_down_ = space;
    if (mode_ == GameMode::Spectator) flying_ = true;
    else if (!rules.can_fly) flying_ = false;
    if (update_glide(delta_time, space_pressed)) return;

    // Sprint with Ctrl, or by double-tapping W.
    const bool forward_key = key(GLFW_KEY_W);
    if (forward_key && !w_down_) {
        if (now - last_w_press_ < 0.3) sprint_latched_ = true;
        last_w_press_ = now;
    }
    if (!forward_key) sprint_latched_ = false;
    w_down_ = forward_key;
    const bool ctrl = key(GLFW_KEY_LEFT_CONTROL);
    const bool shift = key(GLFW_KEY_LEFT_SHIFT);
    sneaking_ = shift && !flying_;
    sprinting_ = !sneaking_ && forward_key && (ctrl || sprint_latched_);

    const float yaw = radians(player_.yaw);
    const Vec3 forward{std::cos(yaw), 0.0F, std::sin(yaw)};
    const Vec3 right{-std::sin(yaw), 0.0F, std::cos(yaw)};
    Vec3 movement{};
    if (forward_key) movement += forward;
    if (key(GLFW_KEY_S)) movement += forward * -1.0F;
    if (key(GLFW_KEY_D)) movement += right;
    if (key(GLFW_KEY_A)) movement += right * -1.0F;
    movement = normalized(movement);

    const bool in_water = body_in_water();
    float speed = 4.317F;                       // walking, blocks per second
    if (sneaking_) speed = 1.31F;
    else if (sprinting_) speed = 5.612F;
    if (!flying_) speed *= effects_.speed_multiplier();
    if (flying_) speed = ctrl ? 21.6F : 10.9F;
    else if (in_water) speed *= 0.55F;

    const bool no_clip = rules.no_clip;
    const bool edge_guard = sneaking_ && player_.grounded && !flying_ && !no_clip;
    (void)move_axis(0, movement.x * speed * delta_time, no_clip, edge_guard);
    (void)move_axis(2, movement.z * speed * delta_time, no_clip, edge_guard);

    if (flying_) {
        float vertical = 0.0F;
        if (space) vertical += 1.0F;
        if (shift) vertical -= 1.0F;
        player_.vertical_velocity = vertical * (ctrl ? 14.0F : 7.0F);
        const bool blocked = move_axis(1, player_.vertical_velocity * delta_time, no_clip, false);
        if (blocked && vertical < 0.0F && mode_ != GameMode::Spectator) {
            flying_ = false;                    // landed
            player_.grounded = true;
        }
    } else if (in_water) {
        float& v = player_.vertical_velocity;
        v -= 8.0F * delta_time;
        v *= 1.0F - std::min(1.0F, 3.0F * delta_time);
        if (space) v = std::min(v + 24.0F * delta_time, 3.4F);
        const bool blocked = move_axis(1, v * delta_time, false, false);
        player_.grounded = blocked && v < 0.0F;
        if (blocked) v = 0.0F;
    } else {
        if (space && player_.grounded) {
            player_.vertical_velocity = 9.0F;   // peak a little over one block
            player_.grounded = false;
            if (rules.uses_health) hunger_.add_exhaustion(sprinting_ ? 0.2F : 0.05F);
        }
        player_.vertical_velocity = std::max(-55.0F, player_.vertical_velocity - 32.0F * delta_time);
        const bool blocked = move_axis(1, player_.vertical_velocity * delta_time, false, false);
        if (blocked) {
            player_.grounded = player_.vertical_velocity < 0.0F;
            player_.vertical_velocity = 0.0F;
        } else {
            player_.grounded = false;
        }
    }

    if (player_.position.y < -16.0F) {
        if (rules.uses_health) {
            (void)vitals_.damage(kMaxHealth);
        } else {
            player_.position = spawn_;
            player_.vertical_velocity = 0.0F;
        }
    }
}

void Game::update_vitals(float delta_time) {
    const GameModeRules rules = rules_for(mode_);
    const bool in_water = body_in_water();
    const float landed_from = fall_.update(player_.position.y, player_.grounded, in_water, flying_ || gliding_ || rules.no_clip);
    if (!rules.uses_health || rules.invulnerable) {
        last_position_ = player_.position;
        vitals_.air = kMaxAirSeconds;
        damage_flash_ = std::max(0.0F, damage_flash_ - delta_time * 2.0F);
        return;
    }
    // Walking costs nothing; sprinting and swimming use up food.
    const float dx = player_.position.x - last_position_.x;
    const float dz = player_.position.z - last_position_.z;
    const float moved = std::sqrt(dx * dx + dz * dz);
    last_position_ = player_.position;
    if (moved < 2.0F) {                         // ignore teleports
        if (in_water) hunger_.add_exhaustion(moved * 0.01F);
        else if (sprinting_ && player_.grounded) hunger_.add_exhaustion(moved * 0.1F);
    }
    float taken = 0.0F;
    vitals_.damage_scale = effects_.damage_scale();
    if (landed_from > 0.0F) taken += vitals_.damage(fall_damage(landed_from));
    taken += vitals_.tick_air(head_in_water(), delta_time);
    taken += hunger_.tick(vitals_, delta_time);
    vitals_.tick_regeneration(delta_time);
    const StatusEffects::Tick effects = effects_.tick(delta_time);
    if (effects.exhaustion > 0.0F) hunger_.add_exhaustion(effects.exhaustion);
    if (effects.poison_damage > 0.0F) {
        const float spare = std::max(0.0F, vitals_.health - 1.0F);   // poison never kills
        taken += vitals_.damage(std::min(effects.poison_damage, spare));
    }
    for (const EffectKind kind : effects.expired) {
        if (kind == EffectKind::Absorption) vitals_.absorption = 0.0F;
    }
    if (taken > 0.0F) damage_flash_ = 0.6F;
    damage_flash_ = std::max(0.0F, damage_flash_ - delta_time * 2.0F);
    if (vitals_.dead() && !use_totem()) {
        respawn();
        show_notice("You died! Respawned at the start");
    }
}

bool Game::raycast(BlockPos& hit, BlockPos& previous) const {
    const Vec3 origin = eye_position();
    const Vec3 direction = look_direction();
    BlockPos last{floor_to_int(origin.x), floor_to_int(origin.y), floor_to_int(origin.z)};
    for (float distance = 0.05F; distance <= kReach; distance += 0.05F) {
        const Vec3 point = origin + direction * distance;
        const BlockPos cell{floor_to_int(point.x), floor_to_int(point.y), floor_to_int(point.z)};
        if (cell == last) continue;
        const Block block = world_.get_block(cell.x, cell.y, cell.z);
        if (is_solid(block)) {          // water and air are looked through
            hit = cell;
            previous = last;
            return true;
        }
        last = cell;
    }
    return false;
}

bool Game::raycast_liquid(BlockPos& hit) const {
    const Vec3 origin = eye_position();
    const Vec3 direction = look_direction();
    for (float distance = 0.05F; distance <= kReach; distance += 0.05F) {
        const Vec3 point = origin + direction * distance;
        const BlockPos cell{floor_to_int(point.x), floor_to_int(point.y), floor_to_int(point.z)};
        if (world_.get_block(cell.x, cell.y, cell.z) != Block::Air) {
            hit = cell;
            return true;
        }
    }
    return false;
}

// One held item turns into another (an empty bucket into a full one and back); the rest of the
// stack stays. What does not fit in the hand goes to the inventory, then onto the ground.
void Game::exchange_held(const char* item_key) {
    const ItemInfo* next = find_item_by_key(item_key);
    if (next == nullptr) return;
    (void)inventory_.take_one(selected_slot_);
    const BlockSlot made = make_item_slot(next->id, 1);
    if (inventory_.at(selected_slot_).empty()) inventory_.set_slot(selected_slot_, made);
    else if (inventory_.add_slot(made) > 0) item_entities_.spawn_thrown(made, eye_position(), look_direction());
}

// Right click with a tool or bucket: strip a log, till or flatten ground, pick up or pour water.
void Game::use_held_on_block(const GameModeRules& rules) {
    const ItemInfo* item = held_item();
    if (item == nullptr) return;
    auto wear = [&]() {
        if (rules.infinite_blocks || item->durability <= 0) return;
        const std::string name = item->name;
        if (inventory_.wear(selected_slot_, 1)) show_notice("Your " + name + " broke");
    };
    if (item->tool == ToolKind::Axe || item->tool == ToolKind::Hoe || item->tool == ToolKind::Shovel) {
        if (!has_target_) return;
        const Block target = world_.get_block(target_.x, target_.y, target_.z);
        const Block above = world_.get_block(target_.x, target_.y + 1, target_.z);
        const std::optional<Block> result = tool_use_result(item->tool, target, above);
        if (result.has_value() && world_.set_block(target_.x, target_.y, target_.z, *result)) wear();
        return;
    }
    BlockPos seen;
    const Block looked_at = raycast_liquid(seen) ? world_.get_block(seen.x, seen.y, seen.z) : Block::Air;
    const Block in_front = has_target_ ? world_.get_block(target_previous_.x, target_previous_.y, target_previous_.z) : Block::Stone;
    switch (bucket_action(*item, looked_at, in_front)) {
        case BucketAction::Fill:
            if (fluid_.level(seen.x, seen.y, seen.z) > 0) break;   // flowing water cannot be scooped up
            if (world_.set_block(seen.x, seen.y, seen.z, Block::Air)) {
                exchange_held("water_bucket");
                fluid_.poke(seen.x, seen.y, seen.z);
            }
            break;
        case BucketAction::Empty:
            if (world_.set_block(target_previous_.x, target_previous_.y, target_previous_.z, Block::Water)) {
                fluid_.poke(target_previous_.x, target_previous_.y, target_previous_.z);
                if (!rules.infinite_blocks) exchange_held("bucket");
            }
            break;
        case BucketAction::None: break;
    }
}

bool Game::block_overlaps_player(BlockPos position) const {
    return inside_player_aabb(player_.position, position);
}

void Game::update_target() {
    const GameModeRules rules = rules_for(mode_);
    has_target_ = (rules.can_break || rules.can_place) && screen_ == Screen::None && raycast(target_, target_previous_);
}

const ItemInfo* Game::held_item() const {
    const BlockSlot& slot = inventory_.at(selected_slot_);
    return slot.empty() ? nullptr : slot.info();
}

void Game::break_block(BlockPos position) {
    const GameModeRules rules = rules_for(mode_);
    const Block block = world_.get_block(position.x, position.y, position.z);
    const ItemInfo* tool = held_item();
    if (!world_.set_block(position.x, position.y, position.z, Block::Air)) return;
    fluid_.poke(position.x, position.y, position.z);
    if (block == Block::Furnace) {
        for (const BlockSlot& stack : furnaces_.remove(position.x, position.y, position.z)) {
            item_entities_.spawn_block_drop(stack, position.x, position.y, position.z, ++drop_counter_ * 2654435761U);
        }
    }
    if (rules.infinite_blocks) return;
    hunger_.add_exhaustion(0.005F);
    const BlockSlot drop = block_drop(block, tool, mobs_.next_float());
    if (!drop.empty()) {
        item_entities_.spawn_block_drop(drop, position.x, position.y, position.z, ++drop_counter_ * 2654435761U);
    }
    if (tool != nullptr && tool->durability > 0) {
        const std::string name = tool->name;
        // Swords wear twice as fast on blocks, like the game.
        if (inventory_.wear(selected_slot_, tool->tool == ToolKind::Sword ? 2 : 1)) show_notice("Your " + name + " broke");
    }
}

// Holding right click on food eats it after 1.6 seconds (dried kelp 0.8).
void Game::update_eating(float delta_time, bool right_held) {
    const GameModeRules rules = rules_for(mode_);
    const ItemInfo* item = held_item();
    const bool edible = rules.uses_health && !rules.invulnerable && item != nullptr && item->category == ItemCategory::Food &&
                        hunger_.can_eat(item->always_edible);
    if (!right_held || !edible) {
        eating_progress_ = 0.0F;
        return;
    }
    eating_progress_ += delta_time;
    if (eating_progress_ < eating_seconds(*item)) return;
    eating_progress_ = 0.0F;
    hunger_.eat(item->food, item->saturation);
    const float regeneration = food_regeneration_seconds(*item);
    if (regeneration > 0.0F) vitals_.add_regeneration(regeneration);
    for (const EffectInstance& effect : food_effects(*item, mobs_.next_float())) {
        effects_.add(effect.kind, effect.amplifier, effect.seconds);
        if (effect.kind == EffectKind::Absorption) vitals_.absorption = std::max(vitals_.absorption, effects_.absorption_points());
    }
    if (cures_poison(*item)) effects_.remove(EffectKind::Poison);
    if (teleports_player(*item)) {
        // Chorus fruit: a random spot within 8 blocks, standing on the ground if there is any.
        const float angle = mobs_.next_float() * 6.2831853F;
        const float distance = 3.0F + mobs_.next_float() * 5.0F;
        const Vec3 aim{player_.position.x + std::cos(angle) * distance, player_.position.y, player_.position.z + std::sin(angle) * distance};
        teleport_player(aim);
    }
    (void)inventory_.take_one(selected_slot_);
}

void Game::handle_block_interaction(float delta_time) {
    const GameModeRules rules = rules_for(mode_);
    const double now = glfwGetTime();
    const bool left = glfwGetMouseButton(window_, GLFW_MOUSE_BUTTON_LEFT) == GLFW_PRESS;
    const bool right = glfwGetMouseButton(window_, GLFW_MOUSE_BUTTON_RIGHT) == GLFW_PRESS;
    const bool middle = glfwGetMouseButton(window_, GLFW_MOUSE_BUTTON_MIDDLE) == GLFW_PRESS;

    // Left click on a mob attacks it; holding the button over it does not dig the block behind it.
    if (left && !previous_left_ && screen_ == Screen::None && attack_mob()) mob_attack_latched_ = true;
    if (!left || !mob_target_.hit) mob_attack_latched_ = false;

    // Breaking: instant in creative (repeats while held), timed in survival.
    const Block target_block = has_target_ ? world_.get_block(target_.x, target_.y, target_.z) : Block::Air;
    const bool breakable = has_target_ && rules.can_break && target_.y > 0 &&
                           (block_hardness(target_block) >= 0.0F || rules.instant_break);
    if (left && breakable && !mob_attack_latched_) {
        if (!mining_active_ || !(mining_position_ == target_)) {
            mining_active_ = true;
            mining_position_ = target_;
            mining_progress_ = 0.0F;
        }
        if (rules.instant_break) {
            if (!previous_left_ || now - last_break_time_ > 0.25) {
                break_block(target_);
                last_break_time_ = now;
            }
        } else {
            mining_progress_ += delta_time / std::max(0.05F, break_time_with(target_block, held_item()));
            if (mining_progress_ >= 1.0F) {
                break_block(target_);
                mining_active_ = false;
                mining_progress_ = 0.0F;
            }
        }
    } else {
        mining_active_ = false;
        mining_progress_ = 0.0F;
    }

    // Right click on a crafting table or furnace opens it; sneak to put a block against it instead.
    if (right && !previous_right_ && has_target_ && !sneaking_ && mode_ != GameMode::Creative && mode_ != GameMode::Spectator &&
        (target_block == Block::CraftingTable || target_block == Block::Furnace)) {
        previous_left_ = left;
        previous_right_ = right;
        previous_middle_ = middle;
        open_station(target_block == Block::Furnace ? Station::Furnace : Station::Crafting, target_);
        return;
    }

    update_eating(delta_time, right);
    update_item_use(delta_time, right, right && !previous_right_);

    // Right click with armor in hand puts it on (swapping what is worn).
    if (right && !previous_right_ && rules.uses_health && ArmorSet::slot_for(inventory_.at(selected_slot_)) >= 0) {
        BlockSlot piece = inventory_.at(selected_slot_);
        piece.count = 1;
        (void)inventory_.take_one(selected_slot_);
        const BlockSlot old = armor_.equip(piece);
        if (!old.empty()) {
            if (inventory_.at(selected_slot_).empty()) inventory_.set_slot(selected_slot_, old);
            else if (inventory_.add_slot(old) > 0) show_notice("Inventory full");
        }
    }

    // Tools and buckets work on blocks instead of placing one.
    if (right && !previous_right_ && rules.can_place) use_held_on_block(rules);

    // Placing the block in the selected slot.
    if (right && !previous_right_ && has_target_ && rules.can_place) {
        const BlockSlot& slot = inventory_.at(selected_slot_);
        if (!slot.empty() && !slot.is_item() &&
            !is_solid(world_.get_block(target_previous_.x, target_previous_.y, target_previous_.z)) &&
            !block_overlaps_player(target_previous_)) {
            if (world_.set_block(target_previous_.x, target_previous_.y, target_previous_.z, slot.block)) {
                fluid_.poke(target_previous_.x, target_previous_.y, target_previous_.z);
                if (!rules.infinite_blocks) (void)inventory_.take_one(selected_slot_);
            }
        }
    }

    // Pick block.
    if (middle && !previous_middle_ && has_target_ && target_block != Block::Air) {
        const int existing = inventory_.find_in_hotbar(target_block);
        if (existing >= 0) {
            selected_slot_ = existing;
            item_name_until_ = now + 1.5;
        } else if (mode_ == GameMode::Creative) {
            inventory_.set(selected_slot_, target_block, 64);
            item_name_until_ = now + 1.5;
        }
    }

    previous_left_ = left;
    previous_right_ = right;
    previous_middle_ = middle;
}

void Game::update_cursor() {
    double x = 0.0;
    double y = 0.0;
    glfwGetCursorPos(window_, &x, &y);
    int window_width = 0;
    int window_height = 0;
    glfwGetWindowSize(window_, &window_width, &window_height);
    cursor_x_ = gui_.to_gui_x(x, window_width);
    cursor_y_ = gui_.to_gui_y(y, window_height);
}

void Game::handle_gameplay_keys(bool escape, bool open_inventory, bool drop_item) {
    const GameModeRules rules = rules_for(mode_);
    const double now = glfwGetTime();

    // Poll every key each frame so edge detection never goes stale.
    const bool f1 = key_pressed_once(GLFW_KEY_F1);
    const bool f2 = key_pressed_once(GLFW_KEY_F2);
    const bool f3 = key_pressed_once(GLFW_KEY_F3);
    const bool f4 = key_pressed_once(GLFW_KEY_F4);
    const bool f5 = key_pressed_once(GLFW_KEY_F5);
    const bool page_up = key_pressed_once(GLFW_KEY_PAGE_UP);
    const bool page_down = key_pressed_once(GLFW_KEY_PAGE_DOWN);
    std::array<bool, 9> number_pressed{};
    for (int i = 0; i < 9; ++i) number_pressed[static_cast<std::size_t>(i)] = key_pressed_once(GLFW_KEY_1 + i);

    if (escape) {
        switch (screen_) {
            case Screen::None: set_screen(Screen::Pause); break;
            case Screen::Pause: set_screen(Screen::None); break;
            case Screen::Controls: set_screen(Screen::Pause); break;
            case Screen::Inventory: set_screen(Screen::None); break;
            case Screen::Chat: set_screen(Screen::None); break;
        }
    }
    if (open_inventory && mode_ != GameMode::Spectator) {
        if (screen_ == Screen::None) set_screen(Screen::Inventory);
        else if (screen_ == Screen::Inventory) set_screen(Screen::None);
    }

    const bool chat_key = key_pressed_once(GLFW_KEY_T);
    const bool slash_key = key_pressed_once(GLFW_KEY_SLASH);
    if (screen_ == Screen::None && (chat_key || slash_key)) open_chat(slash_key ? "/" : "");

    if (f1) hud_hidden_ = !hud_hidden_;
    if (f2) screenshot_requested_ = true;
    if (f3) show_debug_ = !show_debug_;
    if (f4) apply_game_mode(next_game_mode(mode_), true);
    if (f5) {
        camera_ = camera_ == Camera::FirstPerson ? Camera::ThirdBack
                : (camera_ == Camera::ThirdBack ? Camera::ThirdFront : Camera::FirstPerson);
        show_notice(camera_ == Camera::FirstPerson ? "First person"
                  : (camera_ == Camera::ThirdBack ? "Third person (back)" : "Third person (front)"));
    }

    const bool slots_usable = (screen_ == Screen::None || screen_ == Screen::Inventory) && rules.shows_hotbar;
    if (slots_usable) {
        for (int i = 0; i < 9; ++i) {
            if (number_pressed[static_cast<std::size_t>(i)]) {
                selected_slot_ = i;
                item_name_until_ = now + 1.5;
            }
        }
        if (screen_ == Screen::None && scroll_accum_ != 0.0) {
            const int direction = scroll_accum_ > 0.0 ? -1 : 1;     // wheel up = previous slot
            selected_slot_ = step_selection(selected_slot_, direction, BlockInventory::kHotbarSlots);
            item_name_until_ = now + 1.5;
        }
    }
    if (screen_ == Screen::Inventory && mode_ == GameMode::Creative) {
        int turn = 0;
        if (scroll_accum_ > 0.0 || page_up) turn = -1;
        else if (scroll_accum_ < 0.0 || page_down) turn = 1;
        if (turn != 0) palette_page_ = step_selection(palette_page_, turn, palette_page_count(static_cast<int>(palette_.size())));
    }
    scroll_accum_ = 0.0;

    if (drop_item && screen_ == Screen::None && !rules.infinite_blocks && mode_ != GameMode::Spectator) {
        const bool whole = glfwGetKey(window_, GLFW_KEY_LEFT_CONTROL) == GLFW_PRESS;
        const BlockSlot dropped = inventory_.drop(selected_slot_, whole);
        if (!dropped.empty()) {
            item_entities_.spawn_thrown(dropped, eye_position(), look_direction());
            show_notice("Dropped " + std::to_string(dropped.count) + " x " + slot_name(dropped));
        }
    }
}

void Game::close_inventory() {
    for (BlockSlot& cell : craft_grid_) {
        if (!cell.empty() && inventory_.add_slot(cell) > 0) {
            item_entities_.spawn_thrown(cell, eye_position(), look_direction());
        }
        cell = BlockSlot{};
    }
    if (!carried_.empty() && !rules_for(mode_).infinite_blocks) {
        if (inventory_.add_slot(carried_) > 0) show_notice("Inventory full");
    }
    carried_ = BlockSlot{};
    station_ = Station::None;
}

void Game::click_inventory_slot(int slot, bool right_click) {
    const BlockSlot current = inventory_.at(slot);
    auto swap_with_carried = [&]() {
        inventory_.set_slot(slot, carried_);
        carried_ = current;
    };
    if (!right_click) {
        if (carried_.empty()) {
            carried_ = current;
            inventory_.set(slot, Block::Air, 0);
        } else if (!current.empty() && current.same_kind(carried_) && current.damage == carried_.damage) {
            const int moved = std::min(carried_.count, current.stack_limit() - current.count);
            BlockSlot merged = current;
            merged.count += moved;
            inventory_.set_slot(slot, merged);
            carried_.count -= moved;
            if (carried_.count <= 0) carried_ = BlockSlot{};
        } else {
            swap_with_carried();
        }
        return;
    }
    if (carried_.empty()) {
        if (current.empty()) return;
        const int taken = (current.count + 1) / 2;            // right click takes half
        carried_ = current;
        carried_.count = taken;
        BlockSlot left = current;
        left.count = current.count - taken;
        inventory_.set_slot(slot, left);
    } else if (current.empty() || (current.same_kind(carried_) && current.damage == carried_.damage)) {
        if (!current.empty() && current.count >= current.stack_limit()) return;
        BlockSlot placed = carried_;                           // right click puts one
        placed.count = (current.empty() ? 0 : current.count) + 1;
        inventory_.set_slot(slot, placed);
        if (--carried_.count <= 0) carried_ = BlockSlot{};
    } else {
        swap_with_carried();
    }
}

// A crafting grid cell behaves like an inventory slot.
void Game::click_craft_slot(int index, bool right_click) {
    click_cell(craft_grid_[static_cast<std::size_t>(index)], right_click);
}

// Furnace input (0) and fuel (1) work the same, but the fuel slot only takes fuel.
void Game::click_furnace_slot(int which, bool right_click) {
    FurnaceState& furnace = furnaces_.at(station_pos_.x, station_pos_.y, station_pos_.z);
    if (which == 1 && !carried_.empty() && fuel_seconds(carried_) <= 0.0F) return;
    click_cell(which == 0 ? furnace.input : furnace.fuel, right_click);
}

// Taking the smelted stack: needs an empty hand or the same item.
void Game::click_furnace_output() {
    FurnaceState& furnace = furnaces_.at(station_pos_.x, station_pos_.y, station_pos_.z);
    if (furnace.output.empty()) return;
    if (carried_.empty()) {
        carried_ = furnace.output;
        furnace.output = BlockSlot{};
        return;
    }
    if (!carried_.same_kind(furnace.output) || carried_.damage != furnace.output.damage) return;
    const int moved = std::min(furnace.output.count, carried_.stack_limit() - carried_.count);
    carried_.count += moved;
    furnace.output.count -= moved;
    if (furnace.output.count <= 0) furnace.output = BlockSlot{};
}

void Game::open_station(Station station, BlockPos position) {
    station_ = station;
    station_pos_ = position;
    set_screen(Screen::Inventory);
}

// Which cells of the 3x3 grid exist: 2x2 in the plain inventory, all nine at a table,
// input (top middle) and fuel (bottom middle) at a furnace.
bool Game::craft_cell_active(int index) const {
    switch (station_) {
        case Station::Crafting: return true;
        case Station::Furnace: return index == 1 || index == 7;
        case Station::None: break;
    }
    return index % 3 < 2 && index / 3 < 2;
}

void Game::click_cell(BlockSlot& cell, bool right_click) {
    const BlockSlot current = cell;
    auto same = [&]() { return !current.empty() && current.same_kind(carried_) && current.damage == carried_.damage; };
    if (!right_click) {
        if (carried_.empty()) {
            carried_ = current;
            cell = BlockSlot{};
        } else if (same()) {
            const int moved = std::min(carried_.count, current.stack_limit() - current.count);
            cell.count += moved;
            carried_.count -= moved;
            if (carried_.count <= 0) carried_ = BlockSlot{};
        } else {
            cell = carried_;
            carried_ = current;
        }
        return;
    }
    if (carried_.empty()) {
        if (current.empty()) return;
        const int taken = (current.count + 1) / 2;
        carried_ = current;
        carried_.count = taken;
        cell.count -= taken;
        if (cell.count <= 0) cell = BlockSlot{};
    } else if (current.empty() || (same() && current.count < current.stack_limit())) {
        const int had = current.empty() ? 0 : current.count;
        cell = carried_;
        cell.count = had + 1;
        if (--carried_.count <= 0) carried_ = BlockSlot{};
    } else {
        cell = carried_;
        carried_ = current;
    }
}

// Taking the result: needs an empty hand or the same item; uses one of each ingredient.
void Game::click_craft_output() {
    const BlockSlot result = crafting_.match(craft_grid_);
    if (result.empty()) return;
    if (!carried_.empty()) {
        if (!carried_.same_kind(result) || carried_.damage != result.damage ||
            carried_.count + result.count > carried_.stack_limit()) return;
        carried_.count += result.count;
    } else {
        carried_ = result;
    }
    CraftingBook::consume(craft_grid_);
}

// Clicking an armor slot: take the piece off, or swap in the carried piece.
void Game::click_armor_slot(int index) {
    if (carried_.empty()) {
        carried_ = armor_.take(index);
        return;
    }
    if (ArmorSet::slot_for(carried_) != index) return;   // only the right piece fits
    BlockSlot piece = carried_;
    piece.count = 1;
    const BlockSlot old = armor_.equip(piece);
    if (--carried_.count <= 0) carried_ = BlockSlot{};
    if (!old.empty()) {
        if (carried_.empty()) carried_ = old;
        else if (inventory_.add_slot(old) > 0) show_notice("Inventory full");
    }
}

void Game::update_inventory_screen() {
    const bool left = glfwGetMouseButton(window_, GLFW_MOUSE_BUTTON_LEFT) == GLFW_PRESS;
    const bool right = glfwGetMouseButton(window_, GLFW_MOUSE_BUTTON_RIGHT) == GLFW_PRESS;
    const bool left_click = left && !previous_left_;
    const bool right_click = right && !previous_right_;
    previous_left_ = left;
    previous_right_ = right;
    previous_middle_ = glfwGetMouseButton(window_, GLFW_MOUSE_BUTTON_MIDDLE) == GLFW_PRESS;
    if (!left_click && !right_click) return;

    const bool creative = mode_ == GameMode::Creative;
    const int pages = palette_page_count(static_cast<int>(palette_.size()));
    const InventoryLayout layout = layout_inventory(gui_.width(), gui_.height());
    const int first_entry = palette_page_ * kPaletteSlots;
    const int on_page = std::clamp(static_cast<int>(palette_.size()) - first_entry, 0, kPaletteSlots);
    const int palette = creative ? palette_at(layout, on_page, cursor_x_, cursor_y_) : -1;
    const int slot = slot_at(layout, cursor_x_, cursor_y_);
    const int armor_slot = armor_at(layout, cursor_x_, cursor_y_);
    const bool crafting = !creative && mode_ != GameMode::Spectator;
    int craft_slot = crafting ? craft_at(layout, cursor_x_, cursor_y_) : -1;
    if (craft_slot >= 0 && !craft_cell_active(craft_slot)) craft_slot = -1;
    const bool craft_result = crafting && layout.craft_out.contains(cursor_x_, cursor_y_);
    const int page_button = creative ? page_button_at(layout, cursor_x_, cursor_y_) : -1;
    if (craft_slot >= 0) {
        if (station_ == Station::Furnace) click_furnace_slot(craft_slot == 1 ? 0 : 1, right_click);
        else click_craft_slot(craft_slot, right_click);
    } else if (craft_result) {
        if (left_click) {
            if (station_ == Station::Furnace) click_furnace_output();
            else click_craft_output();
        }
    } else if (armor_slot >= 0) {
        if (left_click) click_armor_slot(armor_slot);
    } else if (page_button >= 0) {
        if (left_click) palette_page_ = step_selection(palette_page_, page_button == 0 ? -1 : 1, pages);
    } else if (palette >= 0) {
        if (left_click) {
            const BlockSlot picked = palette_stack(palette_[static_cast<std::size_t>(first_entry + palette)]);
            // Clicking the same entry again puts it back.
            carried_ = (!carried_.empty() && carried_.same_kind(picked)) ? BlockSlot{} : picked;
        }
    } else if (slot >= 0) {
        click_inventory_slot(slot, right_click);
    } else if (!layout.panel.contains(cursor_x_, cursor_y_)) {
        carried_ = BlockSlot{};   // clicking outside throws the carried stack away
    }
}

void Game::apply_pause_result(const PauseResult& result) {
    if (result.mode_changed) apply_game_mode(mode_, false);
    if (result.render_distance_changed) world_.set_render_distance(settings_.render_distance);
    if (result.vsync_changed) glfwSwapInterval(settings_.vsync ? 1 : 0);
    if (result.fullscreen_changed) toggle_fullscreen();
    if (result.settings_changed) {
        settings_.clamp();
        settings_dirty_ = true;
    }
    if (result.show_controls) set_screen(Screen::Controls);
    if (result.resume) set_screen(Screen::None);
    if (result.quit) glfwSetWindowShouldClose(window_, GLFW_TRUE);
}

void Game::update_pause_menu() {
    const bool left = glfwGetMouseButton(window_, GLFW_MOUSE_BUTTON_LEFT) == GLFW_PRESS;
    const bool right = glfwGetMouseButton(window_, GLFW_MOUSE_BUTTON_RIGHT) == GLFW_PRESS;
    const bool left_click = left && !previous_left_;
    const bool right_click = right && !previous_right_;
    previous_left_ = left;
    previous_right_ = right;
    previous_middle_ = glfwGetMouseButton(window_, GLFW_MOUSE_BUTTON_MIDDLE) == GLFW_PRESS;

    const bool up = key_pressed_once(GLFW_KEY_UP);
    const bool down = key_pressed_once(GLFW_KEY_DOWN);
    const bool key_left = key_pressed_once(GLFW_KEY_LEFT);
    const bool key_right = key_pressed_once(GLFW_KEY_RIGHT);
    const bool enter = key_pressed_once(GLFW_KEY_ENTER) || key_pressed_once(GLFW_KEY_KP_ENTER) || key_pressed_once(GLFW_KEY_SPACE);

    if (screen_ == Screen::Controls) {
        if (left_click) set_screen(Screen::Pause);
        return;
    }
    if (screen_ != Screen::Pause) return;

    const ListLayout layout = layout_list(static_cast<std::size_t>(kPauseItemCount), gui_.width(), gui_.height());
    const int hover = item_at(layout, cursor_x_, cursor_y_);
    if (hover >= 0) pause_index_ = hover;
    if (up) pause_index_ = step_selection(pause_index_, -1, kPauseItemCount);
    if (down) pause_index_ = step_selection(pause_index_, 1, kPauseItemCount);

    int direction = 2;   // 2 = nothing happened
    if (enter) direction = 0;
    else if (key_left) direction = -1;
    else if (key_right) direction = 1;
    else if (left_click && hover >= 0) direction = 0;
    else if (right_click && hover >= 0) direction = -1;
    if (direction == 2) return;
    apply_pause_result(pause_activate(static_cast<PauseItem>(pause_index_), direction, settings_, mode_));
}

void Game::update_fluid(float delta_time) {
    fluid_timer_ += delta_time;
    if (fluid_timer_ < 0.25F) return;
    fluid_timer_ = 0.0F;
    fluid_.update(
        [this](int x, int y, int z) {
            if (y < 0 || y >= kWorldHeight || !world_.is_chunk_loaded(x, z)) return FluidCell::Solid;
            const Block block = world_.get_block(x, y, z);
            if (block == Block::Water) return FluidCell::Water;
            return is_solid(block) ? FluidCell::Solid : FluidCell::Air;
        },
        [this](int x, int y, int z, bool water) { (void)world_.set_block(x, y, z, water ? Block::Water : Block::Air); }, 64);
}

void Game::open_chat(const std::string& initial) {
    chat_input_ = initial;
    chat_history_pos_ = -1;
    pending_chars_.clear();
    pending_keys_.clear();
    set_screen(Screen::Chat);
}

void Game::chat_add(const std::string& text) {
    chat_log_.push_back({text, glfwGetTime()});
    if (chat_log_.size() > 100) chat_log_.erase(chat_log_.begin());
}

void Game::update_chat() {
    // No click-through when the chat closes.
    previous_left_ = glfwGetMouseButton(window_, GLFW_MOUSE_BUTTON_LEFT) == GLFW_PRESS;
    previous_right_ = glfwGetMouseButton(window_, GLFW_MOUSE_BUTTON_RIGHT) == GLFW_PRESS;
    previous_middle_ = glfwGetMouseButton(window_, GLFW_MOUSE_BUTTON_MIDDLE) == GLFW_PRESS;

    for (const char c : pending_chars_) {
        if (chat_input_.size() < 100) chat_input_.push_back(c);
    }
    pending_chars_.clear();
    const std::vector<int> keys = std::move(pending_keys_);
    pending_keys_.clear();
    for (const int key : keys) {
        if (screen_ != Screen::Chat) break;
        const int history = static_cast<int>(chat_history_.size());
        if (key == GLFW_KEY_BACKSPACE) {
            if (!chat_input_.empty()) chat_input_.pop_back();
        } else if (key == GLFW_KEY_UP) {
            if (history > 0) {
                chat_history_pos_ = chat_history_pos_ < 0 ? history - 1 : std::max(0, chat_history_pos_ - 1);
                chat_input_ = chat_history_[static_cast<std::size_t>(chat_history_pos_)];
            }
        } else if (key == GLFW_KEY_DOWN) {
            if (chat_history_pos_ >= 0) {
                ++chat_history_pos_;
                if (chat_history_pos_ >= history) {
                    chat_history_pos_ = -1;
                    chat_input_.clear();
                } else {
                    chat_input_ = chat_history_[static_cast<std::size_t>(chat_history_pos_)];
                }
            }
        } else {   // Enter
            const std::string line = chat_input_;
            chat_input_.clear();
            set_screen(Screen::None);
            if (!line.empty()) {
                chat_history_.push_back(line);
                if (chat_history_.size() > 50) chat_history_.erase(chat_history_.begin());
                execute_chat_line(line);
            }
        }
    }
}

void Game::execute_chat_line(const std::string& line) { execute_command(parse_command(line)); }

void Game::execute_command(const Command& command) {
    auto slot_title = [](const BlockSlot& slot) {
        const ItemInfo* info = slot.is_item() ? slot.info() : nullptr;
        return info != nullptr ? std::string(info->name) : std::string(block_name(slot.block));
    };
    switch (command.kind) {
        case CommandKind::Say:
            if (!command.text.empty()) chat_add("<Player> " + command.text);
            break;
        case CommandKind::Error: chat_add(command.text); break;
        case CommandKind::Help:
            for (const std::string& help : command_help_lines()) chat_add(help);
            break;
        case CommandKind::GameMode:
            apply_game_mode(command.mode, false);
            chat_add("Game mode set to " + std::string(game_mode_title(mode_)));
            break;
        case CommandKind::TimeSet:
            clock_.set_ticks(command.ticks);
            chat_add("Time set to " + clock_.text());
            break;
        case CommandKind::TimeAdd:
            clock_.set_ticks(clock_.ticks() + command.ticks);
            chat_add("Time is now " + clock_.text());
            break;
        case CommandKind::TimeQuery:
            chat_add("It is " + clock_.text() + " (tick " + std::to_string(static_cast<int>(clock_.ticks())) + ")");
            break;
        case CommandKind::Give: {
            BlockSlot stack = command.stack;
            const int left = inventory_.add_slot(stack);
            if (left > 0) {
                stack.count = left;
                item_entities_.spawn_thrown(stack, eye_position(), look_direction());
            }
            chat_add("Gave " + std::to_string(command.stack.count) + " x " + slot_title(command.stack));
            break;
        }
        case CommandKind::Clear:
            for (int i = 0; i < kInventorySlots; ++i) inventory_.set_slot(i, BlockSlot{});
            chat_add("Cleared the inventory");
            break;
        case CommandKind::Teleport: {
            Vec3 target = player_.position;
            target.x = command.relative[0] ? player_.position.x + command.coords[0] : command.coords[0];
            target.y = command.relative[1] ? player_.position.y + command.coords[1] : command.coords[1];
            target.z = command.relative[2] ? player_.position.z + command.coords[2] : command.coords[2];
            player_.position = target;
            player_.vertical_velocity = 0.0F;
            last_position_ = target;
            fall_ = FallTracker{};
            chat_add("Teleported to " + format_fixed(target.x, 1) + " " + format_fixed(target.y, 1) + " " + format_fixed(target.z, 1));
            break;
        }
        case CommandKind::Kill:
            if (rules_for(mode_).uses_health) vitals_.health = 0.0F;
            else respawn();
            chat_add("Ouch. That looked like it hurt.");
            break;
        case CommandKind::Seed: chat_add("Seed: " + std::to_string(world_.seed())); break;
        case CommandKind::Summon: {
            const Vec3 look = look_direction();
            const MobKind kind = command.target == "zombie" ? MobKind::Zombie : MobKind::Pig;
            const bool ok = mobs_.spawn(kind, {player_.position.x + look.x * 2.0F, player_.position.y + 0.1F, player_.position.z + look.z * 2.0F});
            chat_add(ok ? "Summoned " + command.target : "Too many mobs");
            break;
        }
    }
}

void Game::draw_chat() {
    const bool open = screen_ == Screen::Chat;
    const double now = glfwGetTime();
    const float view_height = gui_.height();
    const float view_width = gui_.width();
    const std::size_t shown_max = open ? 12 : 8;
    const float base = view_height - (open ? 24.0F : 50.0F);
    std::size_t row = 0;
    for (std::size_t i = chat_log_.size(); i > 0 && row < shown_max; --i) {
        const ChatLine& line = chat_log_[i - 1];
        const double age = now - line.time;
        if (!open && age > 8.0) break;
        const float fade = open || age < 6.0 ? 1.0F : static_cast<float>((8.0 - age) / 2.0);
        const float y = base - 9.0F * static_cast<float>(row + 1);
        gui_.rect(2.0F, y - 1.0F, std::min(view_width - 4.0F, 4.0F * static_cast<float>(line.text.size()) + 6.0F), 9.0F, 0.0F, 0.0F, 0.0F, 0.4F * fade);
        gui_.text(4.0F, y, line.text, fade, fade, fade);
        ++row;
    }
    if (!open) return;
    gui_.rect(2.0F, view_height - 13.0F, view_width - 4.0F, 11.0F, 0.0F, 0.0F, 0.0F, 0.6F);
    const bool caret = static_cast<long>(now * 2.0) % 2 == 0;
    gui_.text(4.0F, view_height - 11.0F, "> " + chat_input_ + (caret ? "_" : ""), 1.0F, 1.0F, 1.0F);
}

void Game::update(float delta_time) {
    const bool escape = key_pressed_once(GLFW_KEY_ESCAPE);
    const bool open_inventory = key_pressed_once(GLFW_KEY_E);
    const bool drop_item = key_pressed_once(GLFW_KEY_Q);
    if (screen_ != Screen::Chat) handle_hotkeys();   // V, [, ], -, = must not fire while typing
    handle_gameplay_keys(escape, open_inventory, drop_item);
    update_cursor();

    world_.update_streaming(floor_to_int(player_.position.x), floor_to_int(player_.position.z));
    world_.pump_jobs();

    if (screen_ == Screen::Pause || screen_ == Screen::Controls) {
        update_pause_menu();       // the game is paused
        return;
    }
    if (screen_ == Screen::Inventory) update_inventory_screen();
    if (screen_ == Screen::Chat) update_chat();

    update_player(delta_time, screen_ == Screen::None);
    update_vitals(delta_time);
    update_item_entities(delta_time);
    furnaces_.update(delta_time);
    update_fluid(delta_time);
    clock_.advance(delta_time);
    update_mobs(delta_time);
    update_projectiles(delta_time);
    update_target();
    if (screen_ == Screen::None) {
        handle_block_interaction(delta_time);
    } else {
        has_target_ = false;
        mining_active_ = false;
        mining_progress_ = 0.0F;
        use_charge_ = 0.0F;
        use_progress_ = 0.0F;
        blocking_ = false;
    }
}

void Game::update_item_entities(float delta_time) {
    item_entities_.update(delta_time, [this](int x, int y, int z) {
        if (!world_.is_chunk_loaded(x, z)) return true;
        return is_solid(world_.get_block(x, y, z));
    });
    if (mode_ == GameMode::Spectator) return;
    if (rules_for(mode_).infinite_blocks) return;   // creative takes nothing from the floor
    (void)item_entities_.collect(player_.position, kPlayerHeight, inventory_);
}

// Dropped items: a small spinning, bobbing cube (blocks in their colour, items in a flat tint).
void Game::draw_item_entities() const {
    if (item_entities_.size() == 0) return;
    glDisable(GL_TEXTURE_2D);
    const float time = static_cast<float>(glfwGetTime());
    for (const ItemEntity& e : item_entities_.items()) {
        Color3 c{0.85F, 0.85F, 0.85F};
        if (!e.stack.is_item()) c = block_color(e.stack.block);
        else if (const ItemInfo* info = e.stack.info()) {
            c = info->food > 0 ? Color3{0.85F, 0.45F, 0.25F} : Color3{0.75F, 0.75F, 0.8F};
        }
        const float bob = 0.05F * std::sin(time * 2.0F + e.age) + 0.12F;
        const float spin = (time + e.age) * 45.0F;
        const int copies = e.stack.count > 16 ? 3 : (e.stack.count > 1 ? 2 : 1);
        for (int k = 0; k < copies; ++k) {
            glPushMatrix();
            glTranslatef(e.position.x + 0.07F * static_cast<float>(k), e.position.y + bob + 0.1F * static_cast<float>(k) * 0.3F,
                         e.position.z + 0.05F * static_cast<float>(k));
            glRotatef(spin, 0.0F, 1.0F, 0.0F);
            glBegin(GL_QUADS);
            emit_box(0.0F, 0.0F, 0.0F, 0.12F, 0.12F, 0.12F, c);
            glEnd();
            glPopMatrix();
        }
    }
    glColor3f(1.0F, 1.0F, 1.0F);
    if (textured_) glEnable(GL_TEXTURE_2D);
}

// True when a solid block lies on the ray before `distance`.
bool Game::block_between(const Vec3& from, const Vec3& direction, float distance) const {
    for (float d = 0.1F; d < distance; d += 0.1F) {
        const Vec3 point = from + direction * d;
        if (is_solid(world_.get_block(floor_to_int(point.x), floor_to_int(point.y), floor_to_int(point.z)))) return true;
    }
    return false;
}

// The mob under the crosshair within arm's reach, unless a block hides it.
MobHit Game::find_mob_target() const {
    const Vec3 eye = eye_position();
    const Vec3 direction = look_direction();
    const MobHit hit = mobs_.raycast(eye, direction, kAttackReach);
    if (hit.hit && block_between(eye, direction, hit.distance)) return MobHit{};
    return hit;
}

// Left click on a mob. Damage is the held item's attack damage, scaled by how
// charged the attack is (0.2 + 0.8 * charge^2), x1.5 for a falling critical hit.
bool Game::attack_mob() {
    if (mode_ == GameMode::Spectator) return false;
    const MobHit target = find_mob_target();
    if (!target.hit) return false;
    const GameModeRules rules = rules_for(mode_);
    const ItemInfo* tool = held_item();
    float damage = (tool != nullptr ? tool->attack_damage : 1.0F) + effects_.strength_bonus();
    damage *= 0.2F + attack_charge_ * attack_charge_ * 0.8F;
    const bool falling = !player_.grounded && player_.vertical_velocity < 0.0F && !flying_ && !body_in_water();
    const bool critical = attack_charge_ > 0.9F && falling;
    const bool is_mace = tool != nullptr && tool->key == "mace";
    if (is_mace && fall_.falling && fall_.peak_y - player_.position.y > 1.5F) {
        // Smash attack: +4 per block for the first 3 blocks fallen, +2 for the next 5, +1 after that.
        const float fallen = fall_.peak_y - player_.position.y;
        damage += 4.0F * std::min(3.0F, fallen) + 2.0F * std::clamp(fallen - 3.0F, 0.0F, 5.0F) + std::max(0.0F, fallen - 8.0F);
        fall_ = FallTracker{};   // the smash cancels the fall damage
    } else if (critical) {
        damage *= 1.5F;
    }
    const std::size_t target_index = static_cast<std::size_t>(target.index);
    const Vec3 target_position = mobs_.mobs()[target_index].position;
    (void)mobs_.hit(target_index, damage, player_.position, 1.0F);
    // A fully charged sword hit on the ground also sweeps nearby mobs for 1 damage.
    if (tool != nullptr && tool->tool == ToolKind::Sword && attack_charge_ > 0.9F && player_.grounded) {
        for (std::size_t i = 0; i < mobs_.size(); ++i) {
            if (i == target_index) continue;
            const Mob& other = mobs_.mobs()[i];
            const float dx = other.position.x - target_position.x;
            const float dz = other.position.z - target_position.z;
            if (dx * dx + dz * dz <= 2.25F && std::fabs(other.position.y - target_position.y) < 1.0F) {
                (void)mobs_.hit(i, 1.0F, player_.position, 0.4F);
            }
        }
    }
    attack_charge_ = 0.0F;
    if (!rules.infinite_blocks) {
        hunger_.add_exhaustion(0.1F);
        if (tool != nullptr && tool->durability > 0) {
            const std::string name = tool->name;
            // Swords wear 1 per hit, other tools 2.
            if (inventory_.wear(selected_slot_, tool->tool == ToolKind::Sword ? 1 : 2)) show_notice("Your " + name + " broke");
        }
    }
    return true;
}

// Pigs on grass in every mode, zombies only where the player can be hurt.
void Game::try_spawn_mob(bool allow_hostile) {
    const int pigs = mobs_.count(MobKind::Pig);
    const int zombies = mobs_.count(MobKind::Zombie);
    const bool want_zombie = allow_hostile && zombies < 5 && (pigs >= 6 || mobs_.next_float() < 0.5F);
    if (!want_zombie && pigs >= 6) return;
    const MobKind kind = want_zombie ? MobKind::Zombie : MobKind::Pig;
    const float angle = mobs_.next_float() * 6.2831853F;
    const float distance = 14.0F + mobs_.next_float() * 12.0F;
    const int x = floor_to_int(player_.position.x + std::cos(angle) * distance);
    const int z = floor_to_int(player_.position.z + std::sin(angle) * distance);
    if (!world_.is_chunk_loaded(x, z)) return;
    // The topmost block of the column decides: no lakes, no tree tops, pigs only on grass.
    for (int y = kWorldHeight - 3; y >= 1; --y) {
        const Block block = world_.get_block(x, y, z);
        if (block == Block::Air) continue;
        if (is_liquid(block) || block == Block::Leaves || block == Block::Wood) return;
        if (kind == MobKind::Pig && block != Block::Grass) return;
        (void)mobs_.spawn(kind, {static_cast<float>(x) + 0.5F, static_cast<float>(y) + 1.01F, static_cast<float>(z) + 0.5F});
        return;
    }
}

// Uses up one arrow (free in creative). False when there is none.
bool Game::take_arrow() {
    if (rules_for(mode_).infinite_blocks) return true;
    const ItemInfo* arrow = find_item_by_key("arrow");
    if (arrow == nullptr) return false;
    const int slot = inventory_.find_item(arrow->id);
    return slot >= 0 && inventory_.take_one(slot);
}

bool Game::has_arrow() const {
    if (rules_for(mode_).infinite_blocks) return true;
    const ItemInfo* arrow = find_item_by_key("arrow");
    return arrow != nullptr && inventory_.find_item(arrow->id) >= 0;
}

BlockSlot Game::arrow_payload() const {
    const ItemInfo* arrow = find_item_by_key("arrow");
    return arrow != nullptr ? make_item_slot(arrow->id, 1) : BlockSlot{};
}

// Starts a projectile at the eyes along the look direction. What the player
// gets back when picking it up is `payload` (nothing in creative).
void Game::launch_projectile(ProjectileKind kind, float speed, float damage, const BlockSlot& payload) {
    const Vec3 direction = look_direction();
    Projectile p;
    p.kind = kind;
    p.position = eye_position() + direction * 0.4F + Vec3{0.0F, -0.1F, 0.0F};
    p.velocity = direction * speed;
    p.damage = damage;
    p.payload = rules_for(mode_).infinite_blocks ? BlockSlot{} : payload;
    projectiles_.launch(p);
}

// Ender pearl: the player appears where it landed, a bit shifted when that spot is cramped.
void Game::teleport_player(const Vec3& target) {
    static constexpr float kOffsets[][3] = {
        {0.0F, 0.0F, 0.0F},  {0.0F, 0.5F, 0.0F},  {0.0F, 1.0F, 0.0F},  {0.4F, 0.0F, 0.0F},  {-0.4F, 0.0F, 0.0F},
        {0.0F, 0.0F, 0.4F},  {0.0F, 0.0F, -0.4F}, {0.4F, 0.5F, 0.0F},  {-0.4F, 0.5F, 0.0F}, {0.0F, 0.5F, 0.4F},
        {0.0F, 0.5F, -0.4F}, {0.0F, 1.5F, 0.0F},  {0.0F, 2.0F, 0.0F},
    };
    for (const auto& offset : kOffsets) {
        const Vec3 spot{target.x + offset[0], target.y + offset[1], target.z + offset[2]};
        if (collides(spot)) continue;
        player_.position = spot;
        player_.vertical_velocity = 0.0F;
        player_.grounded = false;
        fall_ = FallTracker{};
        last_position_ = spot;
        const GameModeRules rules = rules_for(mode_);
        if (rules.uses_health && !rules.invulnerable && vitals_.damage(5.0F) > 0.0F) damage_flash_ = 0.6F;
        return;
    }
    show_notice("The ender pearl fizzled");
}

// A shield held up covers bites from zombies in front of the player.
bool Game::shield_covers_zombie() const {
    if (!blocking_) return false;
    const Vec3 look = look_direction();
    const float look_length = std::sqrt(look.x * look.x + look.z * look.z);
    if (look_length < 0.001F) return false;
    for (const Mob& m : mobs_.mobs()) {
        if (m.kind != MobKind::Zombie || m.dead()) continue;
        const float dx = m.position.x - player_.position.x;
        const float dz = m.position.z - player_.position.z;
        const float distance = std::sqrt(dx * dx + dz * dz);
        if (distance > kZombieReach + 0.7F || distance < 0.001F) continue;
        if ((dx * look.x + dz * look.z) / (distance * look_length) > 0.0F) return true;
    }
    return false;
}

// A totem of undying anywhere in the hotbar saves you once: half a heart and regeneration.
bool Game::use_totem() {
    const ItemInfo* totem = find_item_by_key("totem_of_undying");
    if (totem == nullptr) return false;
    for (int slot = 0; slot < BlockInventory::kHotbarSlots; ++slot) {
        const BlockSlot& s = inventory_.at(slot);
        if (s.empty() || s.item != totem->id) continue;
        (void)inventory_.take_one(slot);
        vitals_.health = 1.0F;
        vitals_.air = kMaxAirSeconds;
        vitals_.drown_timer = 0.0F;
        vitals_.add_regeneration(40.0F);
        show_notice("The Totem of Undying saved you");
        return true;
    }
    return false;
}

// Right mouse button with the held item: throwing snowballs, eggs and ender
// pearls, drawing a bow, loading and firing a crossbow, throwing a trident,
// raising a shield.
void Game::update_item_use(float delta_time, bool right_held, bool right_pressed) {
    const GameModeRules rules = rules_for(mode_);
    throw_cooldown_ = std::max(0.0F, throw_cooldown_ - delta_time);
    const ItemInfo* info = mode_ == GameMode::Spectator ? nullptr : held_item();
    blocking_ = false;
    if (info == nullptr) {
        use_item_ = 0;
        use_charge_ = 0.0F;
        use_progress_ = 0.0F;
        use_latched_ = false;
        return;
    }
    const std::string key = info->key;
    blocking_ = right_held && key == "shield";

    // Thrown at once.
    if (right_pressed && throw_cooldown_ <= 0.0F && (key == "snowball" || key == "egg" || key == "ender_pearl")) {
        const ProjectileKind kind =
            key == "snowball" ? ProjectileKind::Snowball : (key == "egg" ? ProjectileKind::Egg : ProjectileKind::EnderPearl);
        launch_projectile(kind, 30.0F, 0.0F, BlockSlot{});
        if (!rules.infinite_blocks) (void)inventory_.take_one(selected_slot_);
        throw_cooldown_ = key == "ender_pearl" ? 1.0F : 0.25F;
        return;
    }

    // A loaded crossbow fires at full power on the next click.
    const BlockSlot held = inventory_.at(selected_slot_);
    if (right_pressed && key == "crossbow" && held.charged) {
        launch_projectile(ProjectileKind::Arrow, 63.0F, 9.0F, arrow_payload());
        BlockSlot unloaded = held;
        unloaded.charged = false;
        inventory_.set_slot(selected_slot_, unloaded);
        if (!rules.infinite_blocks && inventory_.wear(selected_slot_, 1)) show_notice("Your Crossbow broke");
        use_latched_ = true;
        return;
    }

    if (info->id != use_item_) {
        use_item_ = info->id;
        use_charge_ = 0.0F;
        use_progress_ = 0.0F;
        use_latched_ = false;
    }
    if (!right_held) {
        // Letting go releases a drawn bow or a raised trident.
        if (use_charge_ > 0.0F) {
            const float power = bow_power(use_charge_);
            if (key == "bow" && power >= 0.1F && take_arrow()) {
                launch_projectile(ProjectileKind::Arrow, 60.0F * power, power >= 1.0F ? 9.0F : 6.0F * power, arrow_payload());
                if (!rules.infinite_blocks && inventory_.wear(selected_slot_, 1)) show_notice("Your Bow broke");
            } else if (key == "trident" && use_charge_ >= 0.5F) {
                BlockSlot thrown = held;
                thrown.count = 1;
                launch_projectile(ProjectileKind::Trident, 50.0F, 8.0F, thrown);
                if (!rules.infinite_blocks) inventory_.set_slot(selected_slot_, BlockSlot{});
            }
        }
        use_charge_ = 0.0F;
        use_progress_ = 0.0F;
        use_latched_ = false;
        return;
    }

    const bool crossbow_empty = key == "crossbow" && !held.charged;
    const bool chargeable = key == "bow" || crossbow_empty || key == "trident";
    const bool ready = chargeable && (key == "trident" || has_arrow());
    if (!ready) {
        use_charge_ = 0.0F;
        use_progress_ = 0.0F;
        return;
    }
    if (use_latched_) return;
    use_charge_ += delta_time;
    const float needed = key == "crossbow" ? 1.25F : (key == "trident" ? 0.5F : 1.0F);
    use_progress_ = std::min(1.0F, use_charge_ / needed);
    if (key == "crossbow" && use_charge_ >= needed && take_arrow()) {
        BlockSlot loaded = held;
        loaded.charged = true;
        inventory_.set_slot(selected_slot_, loaded);
        use_charge_ = 0.0F;
        use_progress_ = 0.0F;
        use_latched_ = true;
    }
}

void Game::update_projectiles(float delta_time) {
    const std::vector<ProjectileEvent> events = projectiles_.update(
        delta_time,
        [this](int x, int y, int z) {
            if (!world_.is_chunk_loaded(x, z)) return true;
            return is_solid(world_.get_block(x, y, z));
        },
        [this](const Vec3& from, const Vec3& direction, float length) { return mobs_.raycast(from, direction, length); });
    for (const ProjectileEvent& e : events) {
        if (e.kind == ProjectileKind::EnderPearl) {
            teleport_player(e.position);
            continue;
        }
        if (!e.hit_mob || e.mob_index < 0) continue;
        const std::size_t index = static_cast<std::size_t>(e.mob_index);
        const Vec3 from = e.position - e.direction;
        if (e.damage > 0.0F) (void)mobs_.hit(index, e.damage, from, 0.8F);
        else mobs_.push(index, from, 0.6F);
    }
    if (mode_ != GameMode::Spectator && !rules_for(mode_).infinite_blocks) {
        (void)projectiles_.collect(player_.position, kPlayerHeight, inventory_);
    }
}

void Game::update_mobs(float delta_time) {
    const GameModeRules rules = rules_for(mode_);
    const bool hostile = rules.uses_health && !rules.invulnerable;
    const ItemInfo* tool = held_item();
    attack_charge_ = std::min(1.0F, attack_charge_ + delta_time * (tool != nullptr ? tool->attack_speed : 4.0F));

    const float bite = mobs_.update(delta_time, player_.position, hostile, [this](int x, int y, int z) {
        if (!world_.is_chunk_loaded(x, z)) return MobCell::Solid;
        const Block block = world_.get_block(x, y, z);
        if (is_solid(block)) return MobCell::Solid;
        return is_liquid(block) ? MobCell::Liquid : MobCell::Open;
    });
    if (bite > 0.0F && hostile) {
        if (shield_covers_zombie()) {
            // The shield takes the bite and loses 1 + the damage in uses.
            if (inventory_.wear(selected_slot_, 1 + static_cast<int>(bite))) show_notice("Your Shield broke");
        } else {
            const float taken = vitals_.damage(armor_.reduce(bite));
            if (taken > 0.0F) {
                damage_flash_ = 0.6F;
                hunger_.add_exhaustion(0.1F);
            }
            // Every hit wears the armor: max(1, damage / 4) uses per piece.
            if (armor_.wear_protective(std::max(1, static_cast<int>(bite / 4.0F))) > 0) show_notice("A piece of armor broke");
        }
        // update_vitals (right after this) notices a death and respawns.
    }

    // Loot: pigs drop 1-3 raw porkchops, zombies 0-2 rotten flesh.
    for (const MobDeath& death : mobs_.take_dead()) {
        const ItemInfo* loot = find_item_by_key(death.kind == MobKind::Pig ? "porkchop" : "rotten_flesh");
        const int count = death.kind == MobKind::Pig ? mobs_.next_int(1, 3) : mobs_.next_int(0, 2);
        if (loot != nullptr && count > 0) {
            item_entities_.spawn(make_item_slot(loot->id, count), death.position + Vec3{0.0F, 0.4F, 0.0F}, {0.0F, 3.0F, 0.0F}, 0.5F);
        }
    }

    mob_spawn_timer_ -= delta_time;
    if (mob_spawn_timer_ <= 0.0F) {
        mob_spawn_timer_ = 3.0F;
        try_spawn_mob(hostile && clock_.is_night());   // zombies come out in the dark
    }
    mobs_.despawn_far(player_.position, 56.0F);
    mob_target_ = screen_ == Screen::None ? find_mob_target() : MobHit{};
}

// Mobs are built from a few coloured boxes; legs swing while walking, the body flashes red when hurt.
void Game::draw_mobs() const {
    if (mobs_.size() == 0) return;
    glDisable(GL_TEXTURE_2D);
    for (const Mob& m : mobs_.mobs()) {
        const MobStats st = mob_stats(m.kind);
        const float flash = m.hurt_timer > 0.0F ? std::min(1.0F, m.hurt_timer / 0.2F) : 0.0F;
        auto tint = [flash](const Color3& c) {
            return Color3{c.r + (1.0F - c.r) * 0.6F * flash, c.g * (1.0F - 0.6F * flash), c.b * (1.0F - 0.6F * flash)};
        };
        const float walking = std::min(1.0F, std::sqrt(m.velocity.x * m.velocity.x + m.velocity.z * m.velocity.z) / st.speed);
        const float swing = m.on_ground ? std::sin(m.age * 9.0F) * 35.0F * walking : 0.0F;

        glPushMatrix();
        glTranslatef(m.position.x, m.position.y, m.position.z);
        glRotatef(-m.yaw, 0.0F, 1.0F, 0.0F);   // local +X is the way it faces

        // A leg hangs from the hip and swings around the Z axis.
        auto leg = [&](float x, float z, float hip_y, float half_width, float length, float angle, const Color3& colour) {
            glPushMatrix();
            glTranslatef(x, hip_y, z);
            glRotatef(angle, 0.0F, 0.0F, 1.0F);
            glBegin(GL_QUADS);
            emit_box(0.0F, -length * 0.5F, 0.0F, half_width, length * 0.5F, half_width, colour);
            glEnd();
            glPopMatrix();
        };

        if (m.kind == MobKind::Pig) {
            const Color3 pink{0.93F, 0.66F, 0.65F};
            const Color3 dark{0.80F, 0.50F, 0.50F};
            glBegin(GL_QUADS);
            emit_box(0.0F, 0.47F, 0.0F, 0.45F, 0.22F, 0.30F, tint(pink));    // body
            emit_box(0.55F, 0.60F, 0.0F, 0.17F, 0.17F, 0.17F, tint(pink));   // head
            emit_box(0.73F, 0.55F, 0.0F, 0.03F, 0.07F, 0.10F, tint(dark));   // snout
            glEnd();
            leg(0.28F, 0.17F, 0.25F, 0.08F, 0.25F, swing, tint(dark));
            leg(0.28F, -0.17F, 0.25F, 0.08F, 0.25F, -swing, tint(dark));
            leg(-0.28F, 0.17F, 0.25F, 0.08F, 0.25F, -swing, tint(dark));
            leg(-0.28F, -0.17F, 0.25F, 0.08F, 0.25F, swing, tint(dark));
        } else {
            const Color3 skin{0.36F, 0.58F, 0.30F};
            const Color3 shirt{0.20F, 0.48F, 0.58F};
            const Color3 trousers{0.26F, 0.25F, 0.55F};
            glBegin(GL_QUADS);
            emit_box(0.0F, 1.125F, 0.0F, 0.125F, 0.375F, 0.25F, tint(shirt));   // torso
            emit_box(0.0F, 1.75F, 0.0F, 0.25F, 0.25F, 0.25F, tint(skin));       // head
            emit_box(0.40F, 1.35F, 0.37F, 0.35F, 0.12F, 0.12F, tint(skin));     // arms stretched forward
            emit_box(0.40F, 1.35F, -0.37F, 0.35F, 0.12F, 0.12F, tint(skin));
            glEnd();
            leg(0.0F, 0.125F, 0.75F, 0.125F, 0.75F, swing, tint(trousers));
            leg(0.0F, -0.125F, 0.75F, 0.125F, 0.75F, -swing, tint(trousers));
        }
        glPopMatrix();
    }
    glColor3f(1.0F, 1.0F, 1.0F);
    if (textured_) glEnable(GL_TEXTURE_2D);
}

void Game::draw_projectiles() const {
    if (projectiles_.size() == 0) return;
    glDisable(GL_TEXTURE_2D);
    for (const Projectile& p : projectiles_.items()) {
        glPushMatrix();
        glTranslatef(p.position.x, p.position.y, p.position.z);
        const Vec3 f = p.facing;
        glRotatef(-std::atan2(f.z, f.x) * 57.2957795F, 0.0F, 1.0F, 0.0F);
        glRotatef(std::asin(std::clamp(f.y, -1.0F, 1.0F)) * 57.2957795F, 0.0F, 0.0F, 1.0F);
        glBegin(GL_QUADS);
        switch (p.kind) {
            case ProjectileKind::Arrow:
                emit_box(0.0F, 0.0F, 0.0F, 0.30F, 0.02F, 0.02F, Color3{0.55F, 0.40F, 0.22F});
                emit_box(0.32F, 0.0F, 0.0F, 0.05F, 0.035F, 0.035F, Color3{0.62F, 0.62F, 0.65F});
                emit_box(-0.28F, 0.0F, 0.0F, 0.03F, 0.05F, 0.05F, Color3{0.92F, 0.92F, 0.92F});
                break;
            case ProjectileKind::Trident:
                emit_box(0.0F, 0.0F, 0.0F, 0.45F, 0.025F, 0.025F, Color3{0.25F, 0.65F, 0.60F});
                emit_box(0.48F, 0.0F, 0.0F, 0.06F, 0.09F, 0.025F, Color3{0.30F, 0.75F, 0.70F});
                break;
            case ProjectileKind::Snowball: emit_box(0.0F, 0.0F, 0.0F, 0.08F, 0.08F, 0.08F, Color3{0.96F, 0.97F, 1.0F}); break;
            case ProjectileKind::Egg: emit_box(0.0F, 0.0F, 0.0F, 0.07F, 0.09F, 0.07F, Color3{0.85F, 0.75F, 0.58F}); break;
            case ProjectileKind::EnderPearl: emit_box(0.0F, 0.0F, 0.0F, 0.10F, 0.10F, 0.10F, Color3{0.10F, 0.45F, 0.40F}); break;
        }
        glEnd();
        glPopMatrix();
    }
    glColor3f(1.0F, 1.0F, 1.0F);
    if (textured_) glEnable(GL_TEXTURE_2D);
}

void Game::take_screenshot() {
    screenshot_requested_ = false;
    int width = 0;
    int height = 0;
    glfwGetFramebufferSize(window_, &width, &height);
    if (width <= 0 || height <= 0) return;
    std::vector<std::uint8_t> pixels(static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 4U);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadPixels(0, 0, width, height, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
    for (std::size_t i = 3; i < pixels.size(); i += 4) pixels[i] = 255;
    try {
        const std::filesystem::path folder = std::filesystem::path(settings_.data_dir) / "screenshots";
        std::filesystem::create_directories(folder);
        const auto seconds = std::chrono::duration_cast<std::chrono::seconds>(
            std::chrono::system_clock::now().time_since_epoch()).count();
        std::filesystem::path file = folder / ("minecpp-" + std::to_string(seconds) + ".png");
        for (int n = 2; std::filesystem::exists(file) && n < 1000; ++n) {
            file = folder / ("minecpp-" + std::to_string(seconds) + "-" + std::to_string(n) + ".png");
        }
        write_png_file(file, width, height, pixels, true);
        show_notice("Saved screenshot " + file.filename().string());
        std::cout << "Screenshot: " << file.string() << '\n';
    } catch (const std::exception& problem) {
        show_notice("Screenshot failed");
        std::cerr << "Screenshot failed: " << problem.what() << '\n';
    }
}

void Game::draw_player_model() const {
    glDisable(GL_TEXTURE_2D);
    glPushMatrix();
    glTranslatef(player_.position.x, player_.position.y, player_.position.z);
    glRotatef(-player_.yaw, 0.0F, 1.0F, 0.0F);
    glScalef(0.9F, 0.9F, 0.9F);
    draw_box({-0.125F, 0.0F, -0.25F}, {0.125F, 0.75F, 0.25F}, 0.25F, 0.25F, 0.60F);     // legs
    draw_box({-0.125F, 0.75F, -0.25F}, {0.125F, 1.5F, 0.25F}, 0.00F, 0.65F, 0.70F);     // torso
    draw_box({-0.25F, 1.5F, -0.25F}, {0.25F, 2.0F, 0.25F}, 0.76F, 0.58F, 0.45F);        // head
    glColor3f(0.15F, 0.15F, 0.25F);                                                      // eyes on the front
    glBegin(GL_QUADS);
    for (const float z : {-0.15F, 0.07F}) {
        glVertex3f(0.252F, 1.72F, z); glVertex3f(0.252F, 1.72F, z + 0.08F);
        glVertex3f(0.252F, 1.80F, z + 0.08F); glVertex3f(0.252F, 1.80F, z);
    }
    glEnd();
    glPopMatrix();
}

void Game::render_world(const Vec3& eye, float yaw, float pitch, double aspect) {
    const double near_plane = 0.08;
    const double far_plane = 180.0;
    const double top = near_plane * std::tan(static_cast<double>(radians(settings_.fov)) * 0.5);
    const double right = top * aspect;
    glMatrixMode(GL_PROJECTION);
    glLoadIdentity();
    glFrustum(-right, right, -top, top, near_plane, far_plane);

    glMatrixMode(GL_MODELVIEW);
    glLoadIdentity();
    glRotatef(-pitch, 1.0F, 0.0F, 0.0F);
    glRotatef(90.0F + yaw, 0.0F, 1.0F, 0.0F);
    glTranslatef(-eye.x, -eye.y, -eye.z);

    // OpenGL 1.1 client arrays avoid a glColor/glVertex call for every vertex.
    glEnableClientState(GL_VERTEX_ARRAY);
    glEnableClientState(GL_COLOR_ARRAY);
    const auto stride = static_cast<GLsizei>(sizeof(MeshVertex));
    if (textured_) {
        glEnable(GL_TEXTURE_2D);
        glBindTexture(GL_TEXTURE_2D, atlas_texture_);
        glEnable(GL_ALPHA_TEST);  // leaves have transparent gaps
        glAlphaFunc(GL_GREATER, 0.5F);
        glEnableClientState(GL_TEXTURE_COORD_ARRAY);
    }
    for (const auto& [position, chunk] : world_.chunks()) {
        (void)position;
        if (!chunk.mesh_ready || chunk.mesh.empty()) continue;
        glVertexPointer(3, GL_FLOAT, stride, static_cast<const void*>(&chunk.mesh.front().x));
        glColorPointer(3, GL_FLOAT, stride, static_cast<const void*>(&chunk.mesh.front().r));
        if (textured_) glTexCoordPointer(2, GL_FLOAT, stride, static_cast<const void*>(&chunk.mesh.front().u));
        glDrawArrays(GL_TRIANGLES, 0, static_cast<GLsizei>(chunk.mesh.size()));
    }
    glDisableClientState(GL_COLOR_ARRAY);
    if (textured_) glDisable(GL_ALPHA_TEST);

    // Water: blended, drawn after the solid blocks, without writing depth.
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glDepthMask(GL_FALSE);
    if (textured_) glColor4f(1.0F, 1.0F, 1.0F, 0.72F);
    else glColor4f(0.20F, 0.40F, 0.85F, 0.62F);
    for (const auto& [position, chunk] : world_.chunks()) {
        (void)position;
        if (!chunk.mesh_ready || chunk.water_mesh.empty()) continue;
        glVertexPointer(3, GL_FLOAT, stride, static_cast<const void*>(&chunk.water_mesh.front().x));
        if (textured_) glTexCoordPointer(2, GL_FLOAT, stride, static_cast<const void*>(&chunk.water_mesh.front().u));
        glDrawArrays(GL_TRIANGLES, 0, static_cast<GLsizei>(chunk.water_mesh.size()));
    }
    glDepthMask(GL_TRUE);
    glDisable(GL_BLEND);
    if (textured_) {
        glDisableClientState(GL_TEXTURE_COORD_ARRAY);
        glDisable(GL_TEXTURE_2D);
    }
    glDisableClientState(GL_VERTEX_ARRAY);

    draw_item_entities();
    draw_mobs();
    draw_projectiles();
    if (camera_ != Camera::FirstPerson) draw_player_model();

    if (has_target_) {
        const float x0 = static_cast<float>(target_.x) - 0.002F;
        const float y0 = static_cast<float>(target_.y) - 0.002F;
        const float z0 = static_cast<float>(target_.z) - 0.002F;
        const float x1 = x0 + 1.004F;
        const float y1 = y0 + 1.004F;
        const float z1 = z0 + 1.004F;
        const std::array<Vec3, 8> corners{{
            {x0,y0,z0}, {x1,y0,z0}, {x1,y0,z1}, {x0,y0,z1},
            {x0,y1,z0}, {x1,y1,z0}, {x1,y1,z1}, {x0,y1,z1}
        }};
        constexpr std::array<int, 24> edges{
            0,1, 1,2, 2,3, 3,0,
            4,5, 5,6, 6,7, 7,4,
            0,4, 1,5, 2,6, 3,7
        };
        glColor3f(0.06F, 0.06F, 0.06F);
        glLineWidth(2.0F);
        glBegin(GL_LINES);
        for (int index : edges) {
            const Vec3& vertex = corners[static_cast<std::size_t>(index)];
            glVertex3f(vertex.x, vertex.y, vertex.z);
        }
        glEnd();
        glLineWidth(1.0F);
    }
}

void Game::render() {
    int width = 0;
    int height = 0;
    glfwGetFramebufferSize(window_, &width, &height);
    if (height <= 0 || width <= 0) return;
    glViewport(0, 0, width, height);
    const Color3 sky = clock_.sky_color();
    glClearColor(sky.r, sky.g, sky.b, 1.0F);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    const double aspect = static_cast<double>(width) / static_cast<double>(height);

    // Third person pulls the camera back (or in front) until it would hit a block.
    Vec3 eye = eye_position();
    float yaw = player_.yaw;
    float pitch = player_.pitch;
    if (camera_ != Camera::FirstPerson) {
        const Vec3 direction = look_direction();
        const float sign = camera_ == Camera::ThirdBack ? -1.0F : 1.0F;
        if (camera_ == Camera::ThirdFront) {
            yaw += 180.0F;
            pitch = -pitch;
        }
        float reach = 0.0F;
        for (float distance = 0.2F; distance <= 4.0F; distance += 0.1F) {
            const Vec3 point = eye + direction * (sign * distance);
            if (is_solid(world_.get_block(floor_to_int(point.x), floor_to_int(point.y), floor_to_int(point.z)))) break;
            reach = distance;
        }
        eye = eye + direction * (sign * reach);
    }
    render_world(eye, yaw, pitch, aspect);

    gui_.begin(width, height);
    const float view_width = gui_.width();
    const float view_height = gui_.height();
    if (clock_.night_tint() > 0.01F) gui_.rect(0.0F, 0.0F, view_width, view_height, 0.02F, 0.03F, 0.12F, clock_.night_tint());
    if (!hud_hidden_) {
        if (camera_ == Camera::FirstPerson && head_in_water()) gui_.rect(0.0F, 0.0F, view_width, view_height, 0.05F, 0.20F, 0.55F, 0.45F);
        if (damage_flash_ > 0.0F) gui_.rect(0.0F, 0.0F, view_width, view_height, 0.80F, 0.0F, 0.0F, std::min(0.45F, damage_flash_));
        draw_hud();
        if (show_debug_) draw_debug_text();
    }
    if (!hud_hidden_ || screen_ == Screen::Chat) draw_chat();
    if (screen_ == Screen::Pause) draw_pause_menu();
    else if (screen_ == Screen::Controls) draw_controls();
    else if (screen_ == Screen::Inventory) draw_inventory();
    gui_.end();

    if (screenshot_requested_) take_screenshot();
}

void Game::draw_hud() {
    const GameModeRules rules = rules_for(mode_);
    const float view_width = gui_.width();
    const float view_height = gui_.height();
    const float cx = view_width * 0.5F;
    const float cy = view_height * 0.5F;
    const double now = glfwGetTime();

    // Crosshair.
    if (screen_ == Screen::None && camera_ != Camera::ThirdFront) {
        gui_.rect(cx - 4.5F, cy - 1.0F, 10.0F, 2.0F, 0.0F, 0.0F, 0.0F, 0.35F);
        gui_.rect(cx - 1.0F, cy - 4.5F, 2.0F, 10.0F, 0.0F, 0.0F, 0.0F, 0.35F);
        gui_.rect(cx - 4.0F, cy - 0.5F, 9.0F, 1.0F, 1.0F, 1.0F, 1.0F, 0.9F);
        gui_.rect(cx - 0.5F, cy - 4.0F, 1.0F, 9.0F, 1.0F, 1.0F, 1.0F, 0.9F);
    }
    if (mob_target_.hit && screen_ == Screen::None && mob_target_.index >= 0 &&
        static_cast<std::size_t>(mob_target_.index) < mobs_.size()) {
        const Mob& looked_at = mobs_.mobs()[static_cast<std::size_t>(mob_target_.index)];
        const MobStats stats = mob_stats(looked_at.kind);
        gui_.text_centered(cx, cy + 16.0F,
                           std::string(stats.name) + " " + format_stat(std::max(0.0F, looked_at.health)) + "/" + format_stat(stats.max_health),
                           1.0F, 1.0F, 1.0F);
    }
    if (use_progress_ > 0.0F) {
        gui_.rect(cx - 10.0F, cy + 19.0F, 20.0F, 2.0F, 0.15F, 0.15F, 0.15F, 0.8F);
        gui_.rect(cx - 10.0F, cy + 19.0F, 20.0F * std::min(1.0F, use_progress_), 2.0F, 0.35F, 0.7F, 0.95F, 1.0F);
    }
    if (mining_progress_ > 0.0F) {
        gui_.rect(cx - 10.0F, cy + 9.0F, 20.0F, 2.0F, 0.15F, 0.15F, 0.15F, 0.8F);
        gui_.rect(cx - 10.0F, cy + 9.0F, 20.0F * std::min(1.0F, mining_progress_), 2.0F, 0.95F, 0.9F, 0.25F, 1.0F);
    }

    const HotbarLayout hotbar = layout_hotbar(view_width, view_height);
    if (rules.shows_hotbar) {
        if (hotbar_sprite_.ok()) {
            gui_.sprite(hotbar_sprite_, hotbar.bar);
        } else {
            gui_.rect(hotbar.bar, 0.08F, 0.08F, 0.08F, 0.75F);
            for (const GuiRect& slot : hotbar.slots) gui_.rect(slot.x - 1.0F, slot.y - 1.0F, slot.w + 2.0F, slot.h + 2.0F, 0.38F, 0.38F, 0.38F, 0.9F);
        }
        for (int i = 0; i < BlockInventory::kHotbarSlots; ++i) {
            const GuiRect& area = hotbar.slots[static_cast<std::size_t>(i)];
            draw_slot(inventory_.at(i), area, !rules.infinite_blocks || inventory_.at(i).is_item());
        }
        const GuiRect selected = {hotbar.bar.x - 1.0F + static_cast<float>(selected_slot_) * 20.0F, hotbar.bar.y - 1.0F, 24.0F, 24.0F};
        if (selection_sprite_.ok()) gui_.sprite(selection_sprite_, selected);
        else gui_.outline(selected, 2.0F, 1.0F, 0.85F, 0.25F);

        const BlockSlot& held = inventory_.at(selected_slot_);
        if (const ItemInfo* held_info = held.info(); !held.empty() && held_info != nullptr && held_info->key == "compass") {
            // Points to the world spawn: distance and the compass direction (north is -Z).
            const float dx = spawn_.x - player_.position.x;
            const float dz = spawn_.z - player_.position.z;
            const float distance = std::sqrt(dx * dx + dz * dz);
            static const char* const kPoints[8] = {"N", "NE", "E", "SE", "S", "SW", "W", "NW"};
            float heading = std::atan2(dx, -dz) * 180.0F / kPi;   // 0 = north, 90 = east
            if (heading < 0.0F) heading += 360.0F;
            const int point = static_cast<int>(std::floor((heading + 22.5F) / 45.0F)) % 8;
            const std::string text = distance < 2.0F ? std::string("Spawn: here")
                                                     : "Spawn: " + std::to_string(static_cast<int>(distance)) + " m " + kPoints[point];
            gui_.text_centered(cx, hotbar.bar.y - (rules.uses_health ? 44.0F : 32.0F), text, 0.8F, 0.9F, 1.0F);
        }
        if (const ItemInfo* clock_info = held.info(); !held.empty() && clock_info != nullptr && clock_info->key == "clock") {
            gui_.text_centered(cx, hotbar.bar.y - (rules.uses_health ? 44.0F : 32.0F), "Time: " + clock_.text(), 1.0F, 0.9F, 0.5F);
        }
        if (now < item_name_until_ && !held.empty()) {
            const float name_y = hotbar.bar.y - (rules.uses_health ? 32.0F : 20.0F);
            gui_.text_centered(cx, name_y, slot_name(held), 1.0F, 1.0F, 1.0F);
        }
    }

    // Active effects, top right: "Speed II 0:30".
    {
        float effect_y = 4.0F;
        for (const EffectInstance& effect : effects_.active()) {
            const std::string line = effect_name(effect.kind) + " " + roman_level(effect.amplifier) + "  " + format_effect_time(effect.seconds);
            const bool bad = effect.kind == EffectKind::Poison || effect.kind == EffectKind::Hunger;
            gui_.text(view_width - 4.0F * static_cast<float>(line.size()) - 6.0F, effect_y, line, bad ? 1.0F : 0.6F, bad ? 0.45F : 1.0F, bad ? 0.45F : 0.7F);
            effect_y += 9.0F;
        }
    }

    // Hearts, and air bubbles while swimming.
    if (rules.uses_health) {
        const float row_y = hotbar.bar.y - 10.0F;
        for (int i = 0; i < 10; ++i) {
            const float x = hotbar.bar.x + static_cast<float>(i) * 8.0F;
            const float remaining = vitals_.health - static_cast<float>(i) * 2.0F;
            const GuiRect heart{x, row_y, 9.0F, 9.0F};
            if (heart_container_.ok()) {
                gui_.sprite(heart_container_, heart);
                if (remaining >= 2.0F) gui_.sprite(heart_full_, heart);
                else if (remaining >= 1.0F) gui_.sprite(heart_half_, heart);
            } else {
                gui_.rect(heart, 0.15F, 0.0F, 0.0F, 0.9F);
                if (remaining >= 2.0F) gui_.rect(x + 1.0F, row_y + 1.0F, 7.0F, 7.0F, 0.88F, 0.1F, 0.1F);
                else if (remaining >= 1.0F) gui_.rect(x + 1.0F, row_y + 1.0F, 3.5F, 7.0F, 0.88F, 0.1F, 0.1F);
            }
        }
        if (vitals_.absorption > 0.0F) {
            // Golden hearts of the Absorption effect, above the armor row.
            const float gold_y = row_y - (armor_.points() > 0 ? 20.0F : 10.0F);
            const int hearts = std::min(10, static_cast<int>(std::ceil(vitals_.absorption / 2.0F)));
            for (int i = 0; i < hearts; ++i) {
                const float x = hotbar.bar.x + static_cast<float>(i) * 8.0F;
                const float remaining = vitals_.absorption - static_cast<float>(i) * 2.0F;
                gui_.rect(x, gold_y, 9.0F, 9.0F, 0.25F, 0.18F, 0.0F, 0.9F);
                gui_.rect(x + 1.0F, gold_y + 1.0F, remaining >= 2.0F ? 7.0F : 3.5F, 7.0F, 0.98F, 0.78F, 0.1F);
            }
        }
        if (armor_.points() > 0) {
            for (int i = 0; i < 10; ++i) {
                const float x = hotbar.bar.x + static_cast<float>(i) * 8.0F;
                const float remaining = static_cast<float>(armor_.points()) - static_cast<float>(i) * 2.0F;
                const GuiRect icon{x, row_y - 10.0F, 9.0F, 9.0F};
                if (armor_empty_.ok()) {
                    gui_.sprite(armor_empty_, icon);
                    if (remaining >= 2.0F) gui_.sprite(armor_full_, icon);
                    else if (remaining >= 1.0F) gui_.sprite(armor_half_, icon);
                } else {
                    gui_.rect(icon, 0.1F, 0.1F, 0.12F, 0.9F);
                    if (remaining >= 2.0F) gui_.rect(x + 1.0F, row_y - 9.0F, 7.0F, 7.0F, 0.65F, 0.7F, 0.75F);
                    else if (remaining >= 1.0F) gui_.rect(x + 1.0F, row_y - 9.0F, 3.5F, 7.0F, 0.65F, 0.7F, 0.75F);
                }
            }
        }
        for (int i = 0; i < 10; ++i) {
            const float x = hotbar.bar.x + hotbar.bar.w - 9.0F - static_cast<float>(i) * 8.0F;
            const float remaining = hunger_.food - static_cast<float>(i) * 2.0F;
            const GuiRect shank{x, row_y, 9.0F, 9.0F};
            if (food_empty_.ok()) {
                gui_.sprite(food_empty_, shank);
                if (remaining >= 2.0F) gui_.sprite(food_full_, shank);
                else if (remaining >= 1.0F) gui_.sprite(food_half_, shank);
            } else {
                gui_.rect(shank, 0.2F, 0.1F, 0.0F, 0.9F);
                if (remaining >= 2.0F) gui_.rect(x + 1.0F, row_y + 1.0F, 7.0F, 7.0F, 0.75F, 0.45F, 0.15F);
                else if (remaining >= 1.0F) gui_.rect(x + 1.0F, row_y + 1.0F, 3.5F, 7.0F, 0.75F, 0.45F, 0.15F);
            }
        }
        if (eating_progress_ > 0.0F) {
            gui_.rect(cx - 10.0F, cy + 14.0F, 20.0F, 2.0F, 0.15F, 0.15F, 0.15F, 0.8F);
            gui_.rect(cx - 10.0F, cy + 14.0F, 20.0F * std::min(1.0F, eating_progress_ / 1.6F), 2.0F, 0.75F, 0.45F, 0.15F, 1.0F);
        }
        if (head_in_water() || vitals_.air < kMaxAirSeconds) {
            const int bubbles = static_cast<int>(std::ceil(std::max(0.0F, vitals_.air) / kMaxAirSeconds * 10.0F));
            for (int i = 0; i < bubbles; ++i) {
                const GuiRect bubble{hotbar.bar.x + hotbar.bar.w - 9.0F - static_cast<float>(i) * 8.0F, row_y - 10.0F, 9.0F, 9.0F};
                if (air_sprite_.ok()) gui_.sprite(air_sprite_, bubble);
                else gui_.rect(bubble.x + 1.0F, bubble.y + 1.0F, 7.0F, 7.0F, 0.55F, 0.8F, 1.0F, 0.9F);
            }
        }
    }

    if (now < notice_until_) gui_.text_centered(cx, 12.0F, notice_, 1.0F, 1.0F, 1.0F);
    if (mode_ == GameMode::Spectator) gui_.text_centered(cx, view_height - 14.0F, "SPECTATOR MODE", 0.8F, 0.8F, 0.8F);
}

void Game::draw_debug_text() {
    std::vector<std::string> lines;
    const Vec3& p = player_.position;
    lines.push_back(std::string("MineCPP ") + kVersion + " (OpenGL 2.1)");
    lines.push_back(std::to_string(fps_) + " fps, vsync " + (settings_.vsync ? "on" : "off"));
    lines.push_back("XYZ: " + format_fixed(p.x, 3) + " / " + format_fixed(p.y, 3) + " / " + format_fixed(p.z, 3));
    lines.push_back("Block: " + std::to_string(floor_to_int(p.x)) + " " + std::to_string(floor_to_int(p.y)) + " " + std::to_string(floor_to_int(p.z)));
    lines.push_back("Chunk: " + std::to_string(floor_div(floor_to_int(p.x), kChunkSize)) + " " +
                    std::to_string(floor_div(floor_to_int(p.z), kChunkSize)));
    lines.push_back("Facing: " + facing_name(player_.yaw) + " (" + format_fixed(player_.yaw, 1) + " / " + format_fixed(player_.pitch, 1) + ")");
    lines.push_back("Chunks: " + std::to_string(world_.loaded_chunk_count()) + " loaded, " + std::to_string(world_.pending_job_count()) + " jobs");
    lines.push_back("Seed: " + std::to_string(world_.seed()) + ", render distance " + std::to_string(world_.render_distance()));
    lines.push_back("Time: " + clock_.text() + " (tick " + std::to_string(static_cast<int>(clock_.ticks())) + ", daylight " +
                    format_fixed(clock_.daylight(), 2) + ")");
    lines.push_back("Game mode: " + std::string(game_mode_title(mode_)) + (flying_ ? ", flying" : "") +
                    (sprinting_ ? ", sprinting" : "") + (sneaking_ ? ", sneaking" : "") + (body_in_water() ? ", in water" : ""));
    if (rules_for(mode_).uses_health) {
        lines.push_back("Health: " + format_fixed(vitals_.health, 1) + "  Air: " + format_fixed(vitals_.air, 1) + " s  Food: " +
                        format_fixed(hunger_.food, 0) + "  Sat: " + format_fixed(hunger_.saturation, 1));
    }
    if (has_target_) {
        lines.push_back("Looking at: " + std::string(block_name(world_.get_block(target_.x, target_.y, target_.z))) + " " +
                        std::to_string(target_.x) + " " + std::to_string(target_.y) + " " + std::to_string(target_.z));
    }
    float y = 2.0F;
    for (const std::string& line : lines) {
        gui_.rect(1.0F, y - 1.0F, static_cast<float>(text_width(line)) + 3.0F, 8.0F, 0.0F, 0.0F, 0.0F, 0.45F);
        gui_.text(2.0F, y, line, 0.95F, 0.95F, 0.95F);
        y += 8.0F;
    }
}

void Game::draw_pause_menu() {
    const float view_width = gui_.width();
    const float view_height = gui_.height();
    gui_.rect(0.0F, 0.0F, view_width, view_height, 0.0F, 0.0F, 0.0F, 0.55F);
    const ListLayout layout = layout_list(static_cast<std::size_t>(kPauseItemCount), view_width, view_height);
    gui_.text_centered(view_width * 0.5F, layout.title_y, "GAME MENU", 1.0F, 1.0F, 1.0F, 2.0F);
    for (int i = 0; i < kPauseItemCount; ++i) {
        const std::string label = pause_label(static_cast<PauseItem>(i), settings_, mode_);
        gui_.button(layout.items[static_cast<std::size_t>(i)], label, i == pause_index_);
    }
    gui_.text(2.0F, view_height - 8.0F, std::string("MineCPP ") + kVersion + "   Arrows/Enter or mouse. Right click = back", 0.6F, 0.6F, 0.6F);
}

void Game::draw_controls() {
    const float view_width = gui_.width();
    const float view_height = gui_.height();
    gui_.rect(0.0F, 0.0F, view_width, view_height, 0.0F, 0.0F, 0.0F, 0.75F);
    gui_.text_centered(view_width * 0.5F, 4.0F, "CONTROLS", 1.0F, 1.0F, 1.0F, 2.0F);
    float y = 20.0F;
    const float centre = view_width * 0.5F;
    for (const ControlHelp& line : kControlHelp) {
        const float keys_width = static_cast<float>(text_width(line.keys));
        gui_.text(centre - 4.0F - keys_width, y, line.keys, 1.0F, 0.85F, 0.30F);
        gui_.text(centre + 4.0F, y, line.action, 0.95F, 0.95F, 0.95F);
        y += 7.0F;
    }
    gui_.text_centered(centre, view_height - 8.0F, "ESC OR CLICK: BACK", 0.7F, 0.7F, 0.7F);
}

const Sprite* Game::item_sprite(int item_id) {
    const auto found = item_sprites_.find(item_id);
    if (found != item_sprites_.end()) return found->second.ok() ? &found->second : nullptr;
    Sprite sprite;
    const ItemInfo* info = find_item(item_id);
    if (info != nullptr && textured_ && !texture_dir_.empty()) {
        sprite = Gui::load_sprite(texture_dir_.parent_path() / "item" / (info->key + ".png"));
    }
    const auto inserted = item_sprites_.emplace(item_id, sprite);
    return inserted.first->second.ok() ? &inserted.first->second : nullptr;
}

// A block icon or item sprite, the wear bar and the stack count.
void Game::draw_slot(const BlockSlot& slot, const GuiRect& area, bool show_count) {
    if (slot.empty()) return;
    const ItemInfo* info = slot.info();
    if (!slot.is_item()) {
        gui_.block_icon(slot.block, area);
    } else if (const Sprite* sprite = item_sprite(slot.item)) {
        gui_.sprite(*sprite, area);
    } else {
        // No texture in the jar for this item: a coloured tile with its initial.
        float r = 0.55F, g = 0.55F, b = 0.6F;
        if (info != nullptr) {
            switch (info->category) {
                case ItemCategory::Tool: r = 0.45F; g = 0.55F; b = 0.75F; break;
                case ItemCategory::Weapon: r = 0.75F; g = 0.40F; b = 0.40F; break;
                case ItemCategory::Armor: r = 0.60F; g = 0.45F; b = 0.75F; break;
                case ItemCategory::Food: r = 0.85F; g = 0.60F; b = 0.25F; break;
                case ItemCategory::Misc: break;
            }
        }
        gui_.rect(area.x + 2.0F, area.y + 2.0F, area.w - 4.0F, area.h - 4.0F, r, g, b);
        const std::string initial = info != nullptr && !info->name.empty() ? info->name.substr(0, 1) : std::string("?");
        gui_.text_centered(area.x + area.w * 0.5F, area.y + 5.0F, initial, 1.0F, 1.0F, 1.0F);
    }
    if (info != nullptr && info->durability > 0 && slot.damage > 0) {
        const float fraction = std::clamp(1.0F - static_cast<float>(slot.damage) / static_cast<float>(info->durability), 0.0F, 1.0F);
        gui_.rect(area.x + 2.0F, area.y + 13.0F, 13.0F, 2.0F, 0.0F, 0.0F, 0.0F);
        gui_.rect(area.x + 2.0F, area.y + 13.0F, 13.0F * fraction, 1.0F, 1.0F - fraction, fraction, 0.1F);
    }
    if (show_count && slot.count > 1) {
        const std::string count = std::to_string(slot.count);
        gui_.text(area.x + area.w - static_cast<float>(text_width(count)) + 1.0F, area.y + 10.0F, count, 1.0F, 1.0F, 1.0F);
    }
}

void Game::draw_tooltip(const std::vector<std::string>& lines) {
    if (lines.empty()) return;
    int widest = 0;
    for (const std::string& line : lines) widest = std::max(widest, text_width(line));
    const float w = static_cast<float>(widest) + 8.0F;
    const float h = static_cast<float>(lines.size()) * 8.0F + 3.0F;
    float x = cursor_x_ + 8.0F;
    float y = cursor_y_ - 14.0F;
    if (x + w > gui_.width()) x = std::max(0.0F, cursor_x_ - w - 4.0F);
    if (y + h > gui_.height()) y = gui_.height() - h;
    if (y < 0.0F) y = 0.0F;
    gui_.rect(x - 1.0F, y - 1.0F, w + 2.0F, h + 2.0F, 0.25F, 0.05F, 0.45F, 0.95F);
    gui_.rect(x, y, w, h, 0.06F, 0.0F, 0.10F, 0.95F);
    float line_y = y + 3.0F;
    for (std::size_t i = 0; i < lines.size(); ++i) {
        if (i == 0) gui_.text(x + 4.0F, line_y, lines[i], 1.0F, 1.0F, 1.0F);
        else gui_.text(x + 4.0F, line_y, lines[i], 0.67F, 0.67F, 0.67F);
        line_y += 8.0F;
    }
}

void Game::draw_inventory() {
    const float view_width = gui_.width();
    const float view_height = gui_.height();
    const bool creative = mode_ == GameMode::Creative;
    gui_.rect(0.0F, 0.0F, view_width, view_height, 0.0F, 0.0F, 0.0F, 0.45F);
    const InventoryLayout layout = layout_inventory(view_width, view_height);
    gui_.rect(layout.panel.x - 1.0F, layout.panel.y - 1.0F, layout.panel.w + 2.0F, layout.panel.h + 2.0F, 0.08F, 0.08F, 0.08F);
    gui_.rect(layout.panel, 0.77F, 0.77F, 0.77F);
    const bool grid_usable = !creative && mode_ != GameMode::Spectator;
    const char* const title = creative ? "CREATIVE"
                              : !grid_usable ? "INVENTORY"
                              : station_ == Station::Crafting ? "CRAFTING TABLE"
                              : station_ == Station::Furnace ? "FURNACE" : "CRAFTING";
    gui_.text(layout.panel.x + 8.0F, layout.panel.y + 6.0F, title, 0.25F, 0.25F, 0.25F, 1.0F, false);
    gui_.text(layout.panel.x + 8.0F, layout.panel.y + 74.0F, "BACKPACK", 0.25F, 0.25F, 0.25F, 1.0F, false);
    gui_.text(layout.panel.x + 8.0F, layout.panel.y + 132.0F, "HOTBAR", 0.25F, 0.25F, 0.25F, 1.0F, false);

    const int hover_slot = slot_at(layout, cursor_x_, cursor_y_);
    const int hover_armor = armor_at(layout, cursor_x_, cursor_y_);
    const int first_entry = palette_page_ * kPaletteSlots;
    const int on_page = std::clamp(static_cast<int>(palette_.size()) - first_entry, 0, kPaletteSlots);
    const int hover_palette = creative ? palette_at(layout, on_page, cursor_x_, cursor_y_) : -1;
    const int hover_button = creative ? page_button_at(layout, cursor_x_, cursor_y_) : -1;

    auto draw_cell = [&](const GuiRect& r, bool hovered) {
        gui_.rect(r.x - 1.0F, r.y - 1.0F, r.w + 2.0F, r.h + 2.0F, 0.35F, 0.35F, 0.35F);
        gui_.rect(r, 0.55F, 0.55F, 0.55F);
        if (hovered) gui_.rect(r, 1.0F, 1.0F, 1.0F, 0.35F);
    };
    if (creative) {
        const int pages = palette_page_count(static_cast<int>(palette_.size()));
        gui_.button(layout.page_prev, "<", hover_button == 0);
        gui_.button(layout.page_next, ">", hover_button == 1);
        gui_.text_centered((layout.page_prev.x + layout.page_next.x + layout.page_next.w) * 0.5F, layout.page_prev.y + 3.0F,
                           std::to_string(palette_page_ + 1) + "/" + std::to_string(pages), 0.25F, 0.25F, 0.25F, 1.0F, false);
        for (int i = 0; i < on_page; ++i) {
            const GuiRect& cell = layout.palette[static_cast<std::size_t>(i)];
            draw_cell(cell, i == hover_palette);
            draw_slot(palette_stack(palette_[static_cast<std::size_t>(first_entry + i)]), cell, false);
        }
    }
    for (int i = 0; i < kInventorySlots; ++i) {
        const GuiRect& r = layout.slots[static_cast<std::size_t>(i)];
        draw_cell(r, i == hover_slot);
        draw_slot(inventory_.at(i), r, true);
    }
    {
        // Armor column to the right of the panel.
        const GuiRect& top = layout.armor[0];
        gui_.rect(top.x - 5.0F, top.y - 5.0F, kSlotPitch + 8.0F, 4.0F * kSlotPitch + 7.0F, 0.08F, 0.08F, 0.08F);
        gui_.rect(top.x - 4.0F, top.y - 4.0F, kSlotPitch + 6.0F, 4.0F * kSlotPitch + 5.0F, 0.77F, 0.77F, 0.77F);
        static const char* const kArmorLetters[4] = {"H", "C", "L", "B"};
        for (int i = 0; i < ArmorSet::kPieces; ++i) {
            const GuiRect& r = layout.armor[static_cast<std::size_t>(i)];
            draw_cell(r, i == hover_armor);
            if (armor_.at(i).empty()) gui_.text(r.x + 6.0F, r.y + 6.0F, kArmorLetters[i], 0.4F, 0.4F, 0.4F, 1.0F, false);
            else draw_slot(armor_.at(i), r, false);
        }
        gui_.text(top.x - 2.0F, top.y + 4.0F * kSlotPitch + 1.0F, "ARM " + std::to_string(armor_.points()), 0.25F, 0.25F, 0.25F, 1.0F, false);
    }
    int hover_craft = -1;
    bool hover_result = false;
    BlockSlot craft_preview;
    const bool furnace_ui = grid_usable && station_ == Station::Furnace;
    FurnaceState furnace_view;   // a copy, only read for drawing
    if (furnace_ui) {
        if (const FurnaceState* f = furnaces_.find(station_pos_.x, station_pos_.y, station_pos_.z)) furnace_view = *f;
    }
    auto furnace_slot = [&](int cell) -> const BlockSlot& { return cell == 1 ? furnace_view.input : furnace_view.fuel; };
    if (grid_usable) {
        hover_craft = craft_at(layout, cursor_x_, cursor_y_);
        if (hover_craft >= 0 && !craft_cell_active(hover_craft)) hover_craft = -1;
        hover_result = layout.craft_out.contains(cursor_x_, cursor_y_);
        craft_preview = furnace_ui ? furnace_view.output : crafting_.match(craft_grid_);
        for (int i = 0; i < 9; ++i) {
            if (!craft_cell_active(i)) continue;
            const GuiRect& r = layout.craft[static_cast<std::size_t>(i)];
            draw_cell(r, i == hover_craft);
            draw_slot(furnace_ui ? furnace_slot(i) : craft_grid_[static_cast<std::size_t>(i)], r, true);
        }
        if (furnace_ui) {
            // Flame between input and fuel, progress bar towards the output.
            const GuiRect& mid = layout.craft[4];
            const float flame = furnace_view.burn_fraction();
            gui_.rect(mid.x + 3.0F, mid.y + 2.0F, 10.0F, 12.0F, 0.35F, 0.35F, 0.35F);
            gui_.rect(mid.x + 3.0F, mid.y + 2.0F + 12.0F * (1.0F - flame), 10.0F, 12.0F * flame, 1.0F, 0.55F, 0.1F);
            const float bar_x = layout.craft[2].x + kSlotSize + 6.0F;
            const float bar_y = layout.craft_out.y + 6.0F;
            gui_.rect(bar_x, bar_y, 28.0F, 4.0F, 0.35F, 0.35F, 0.35F);
            gui_.rect(bar_x, bar_y, 28.0F * furnace_view.cook_fraction(), 4.0F, 1.0F, 1.0F, 1.0F);
        } else {
            gui_.text(layout.craft_out.x - 20.0F, layout.craft_out.y + 4.0F, "=>", 0.25F, 0.25F, 0.25F, 1.0F, false);
        }
        draw_cell(layout.craft_out, hover_result);
        draw_slot(craft_preview, layout.craft_out, true);
    }
    const GuiRect& chosen = layout.slots[static_cast<std::size_t>(selected_slot_)];
    gui_.outline({chosen.x - 2.0F, chosen.y - 2.0F, chosen.w + 4.0F, chosen.h + 4.0F}, 1.0F, 1.0F, 0.85F, 0.25F);

    if (!carried_.empty()) {
        const GuiRect at{cursor_x_ - 8.0F, cursor_y_ - 8.0F, 16.0F, 16.0F};
        draw_slot(carried_, at, true);
    } else {
        // Tooltip for what is under the cursor.
        BlockSlot hovered;
        if (hover_palette >= 0) hovered = palette_stack(palette_[static_cast<std::size_t>(first_entry + hover_palette)]);
        else if (hover_slot >= 0) hovered = inventory_.at(hover_slot);
        else if (hover_armor >= 0) hovered = armor_.at(hover_armor);
        else if (hover_craft >= 0) hovered = furnace_ui ? furnace_slot(hover_craft) : craft_grid_[static_cast<std::size_t>(hover_craft)];
        else if (hover_result) hovered = craft_preview;
        if (!hovered.empty()) {
            std::vector<std::string> lines;
            if (hovered.is_item()) {
                if (const ItemInfo* info = hovered.info()) lines = item_tooltip(*info, hovered.damage);
            } else {
                lines.push_back(slot_name(hovered));
                const float hardness = block_hardness(hovered.block);
                lines.push_back(hardness < 0.0F ? std::string("Unbreakable") : "Hardness: " + format_stat(hardness));
                const ToolKind best = preferred_tool(hovered.block);
                if (best != ToolKind::None) lines.push_back(std::string("Best tool: ") + tool_name(best));
                if (needs_pickaxe_to_drop(hovered.block)) lines.push_back("Drops only with a pickaxe");
            }
            draw_tooltip(lines);
        }
    }
}

void Game::update_window_title(double now) {
    if (now - last_title_update_ < 0.5) return;
    last_title_update_ = now;
    std::ostringstream title;
    title << "MineCPP " << kVersion << " | " << game_mode_title(mode_) << " | " << fps_ << " FPS | "
          << (textured_ ? "textures" : "flat colours");
    glfwSetWindowTitle(window_, title.str().c_str());
}

} // namespace minecpp
