#pragma once

#include "block_inventory.hpp"
#include "gamemode.hpp"
#include "gui.hpp"
#include "item_data.hpp"
#include "crafting.hpp"
#include "commands.hpp"
#include "daytime.hpp"
#include "effects.hpp"
#include "elytra.hpp"
#include "fluid.hpp"
#include "furnace.hpp"
#include "item_entity.hpp"
#include "math.hpp"
#include "menu_layout.hpp"
#include "mobs.hpp"
#include "projectiles.hpp"
#include "pause_menu.hpp"
#include "player_save.hpp"
#include "settings.hpp"
#include "survival.hpp"
#include "tiles.hpp"
#include "world.hpp"

#include <cstdint>
#include <filesystem>
#include <map>
#include <string>
#include <vector>

struct GLFWwindow;

namespace minecpp {

class Game {
public:
    // `texture_dir` is the imported jar's textures/block folder; empty = flat colours.
    Game(std::filesystem::path world_path, std::uint32_t seed, bool seed_explicit,
         Settings settings, std::filesystem::path settings_path, std::filesystem::path texture_dir);
    ~Game();

    Game(const Game&) = delete;
    Game& operator=(const Game&) = delete;

    int run();

private:
    struct Player {
        Vec3 position;
        float yaw = -90.0F;
        float pitch = 0.0F;
        float vertical_velocity = 0.0F;
        bool grounded = false;
    };

    enum class Screen { None, Pause, Controls, Inventory, Chat };
    // What the inventory screen is attached to: nothing (2x2 grid), a crafting table (3x3) or a furnace.
    enum class Station { None, Crafting, Furnace };
    enum class Camera { FirstPerson, ThirdBack, ThirdFront };
    struct PaletteEntry {
        Block block = Block::Air;
        int item = 0;
    };

    static void mouse_callback(GLFWwindow* window, double x, double y);
    static void scroll_callback(GLFWwindow* window, double x, double y);
    static void char_callback(GLFWwindow* window, unsigned int codepoint);
    static void key_callback(GLFWwindow* window, int key, int scancode, int action, int mods);
    void on_mouse_move(double x, double y);

    // Frame steps.
    void update(float delta_time);
    void handle_hotkeys();
    void handle_gameplay_keys(bool escape, bool open_inventory, bool drop_item);
    void update_player(float delta_time, bool input);
    void update_vitals(float delta_time);
    void update_eating(float delta_time, bool right_held);
    void update_target();
    void handle_block_interaction(float delta_time);
    void update_pause_menu();
    void update_inventory_screen();
    void render();
    void render_world(const Vec3& eye, float yaw, float pitch, double aspect);
    void draw_player_model() const;
    void draw_item_entities() const;
    void draw_mobs() const;
    void draw_projectiles() const;
    void update_projectiles(float delta_time);
    void update_item_use(float delta_time, bool right_held, bool right_pressed);
    void launch_projectile(ProjectileKind kind, float speed, float damage, const BlockSlot& payload);
    void teleport_player(const Vec3& target);
    bool take_arrow();
    [[nodiscard]] bool has_arrow() const;
    [[nodiscard]] BlockSlot arrow_payload() const;
    [[nodiscard]] bool shield_covers_zombie() const;
    bool use_totem();
    bool update_glide(float delta_time, bool space_pressed);
    void update_mobs(float delta_time);
    void try_spawn_mob(bool allow_hostile);
    bool attack_mob();
    [[nodiscard]] MobHit find_mob_target() const;
    [[nodiscard]] bool block_between(const Vec3& from, const Vec3& direction, float distance) const;
    void update_item_entities(float delta_time);
    void draw_hud();
    void draw_debug_text();
    void draw_pause_menu();
    void draw_controls();
    void draw_inventory();
    void update_window_title(double now);

    // Helpers.
    void setup_textures();
    void load_hud_sprites();
    void toggle_fullscreen();
    void show_notice(const std::string& text);
    void set_screen(Screen screen);
    void apply_game_mode(GameMode mode, bool announce);
    void apply_pause_result(const PauseResult& result);
    void fill_creative_hotbar();
    void respawn();
    // Chat and commands (T or / opens it, Enter sends, Esc closes).
    void open_chat(const std::string& initial);
    void update_chat();
    void draw_chat();
    void chat_add(const std::string& text);
    void execute_chat_line(const std::string& line);
    void execute_command(const Command& command);
    void save_player() const;    // next to the world file
    void load_player();
    void choose_spawn();
    void break_block(BlockPos position);
    void take_screenshot();
    void close_inventory();
    void click_cell(BlockSlot& cell, bool right_click);
    void click_craft_slot(int index, bool right_click);
    void click_furnace_slot(int which, bool right_click);   // 0 = input, 1 = fuel
    void click_furnace_output();
    void open_station(Station station, BlockPos position);
    [[nodiscard]] bool craft_cell_active(int index) const;
    void click_craft_output();
    void click_inventory_slot(int slot, bool right_click);
    void click_armor_slot(int index);
    void update_cursor();
    void build_palette();
    void give_survival_kit();
    [[nodiscard]] const Sprite* item_sprite(int item_id);
    void draw_slot(const BlockSlot& slot, const GuiRect& area, bool show_count);
    void draw_tooltip(const std::vector<std::string>& lines);
    [[nodiscard]] const ItemInfo* held_item() const;
    [[nodiscard]] BlockSlot palette_stack(const PaletteEntry& entry) const;
    [[nodiscard]] bool key_pressed_once(int key);
    [[nodiscard]] bool collides(const Vec3& feet_position) const;
    [[nodiscard]] bool water_at(float x, float y, float z) const;
    [[nodiscard]] bool body_in_water() const;
    [[nodiscard]] bool head_in_water() const;
    [[nodiscard]] float eye_height() const;
    [[nodiscard]] Vec3 eye_position() const;
    [[nodiscard]] Vec3 look_direction() const;
    [[nodiscard]] bool raycast(BlockPos& hit, BlockPos& previous) const;
    [[nodiscard]] bool raycast_liquid(BlockPos& hit) const;   // first block that is not air, water included
    void use_held_on_block(const GameModeRules& rules);       // axe, hoe, shovel, buckets
    void update_fluid(float delta_time);                      // flowing water, 4 steps a second
    void exchange_held(const char* item_key);                 // one held item becomes another
    [[nodiscard]] bool block_overlaps_player(BlockPos position) const;
    [[nodiscard]] bool move_axis(int axis, float delta, bool no_clip, bool edge_guard);

    std::filesystem::path world_path_;
    Settings settings_;
    std::filesystem::path settings_path_;
    std::filesystem::path texture_dir_;
    World world_;
    GLFWwindow* window_ = nullptr;
    Player player_;
    Vec3 spawn_;

    // Game state.
    GameMode mode_ = GameMode::Creative;
    BlockInventory inventory_;
    int selected_slot_ = 0;
    Vitals vitals_;
    FallTracker fall_;
    Hunger hunger_;
    StatusEffects effects_;
    float eating_progress_ = 0.0F;
    Vec3 last_position_{};
    bool flying_ = false;
    bool sneaking_ = false;
    bool sprinting_ = false;
    bool sprint_latched_ = false;
    bool space_down_ = false;
    bool w_down_ = false;
    double last_space_press_ = -10.0;
    double last_w_press_ = -10.0;
    float damage_flash_ = 0.0F;
    BlockSlot carried_;
    CraftGrid craft_grid_{};
    Station station_ = Station::None;
    BlockPos station_pos_{};
    Furnaces furnaces_;
    Fluid fluid_;
    float fluid_timer_ = 0.0F;
    WorldClock clock_;
    CraftingBook crafting_ = CraftingBook::vanilla();
    ItemEntities item_entities_;
    Mobs mobs_;
    Projectiles projectiles_;
    int use_item_ = 0;            // item being charged (bow, crossbow, trident)
    float use_charge_ = 0.0F;     // seconds the button has been held
    float use_progress_ = 0.0F;   // 0..1 for the HUD bar
    bool use_latched_ = false;    // crossbow loaded: wait for the button to be released
    float throw_cooldown_ = 0.0F;
    bool blocking_ = false;       // shield raised
    bool gliding_ = false;        // elytra flight
    ElytraFlight glide_;
    float glide_wear_ = 0.0F;
    MobHit mob_target_;
    float mob_spawn_timer_ = 3.0F;
    float attack_charge_ = 1.0F;
    bool mob_attack_latched_ = false;
    unsigned drop_counter_ = 0;
    ArmorSet armor_;
    std::vector<PaletteEntry> palette_;
    int palette_page_ = 0;

    // Interaction.
    bool has_target_ = false;
    BlockPos target_{};
    BlockPos target_previous_{};
    bool mining_active_ = false;
    BlockPos mining_position_{};
    float mining_progress_ = 0.0F;
    double last_break_time_ = -10.0;
    bool previous_left_ = false;
    bool previous_right_ = false;
    bool previous_middle_ = false;

    // View and screens.
    Screen screen_ = Screen::None;
    Camera camera_ = Camera::FirstPerson;
    bool hud_hidden_ = false;
    bool show_debug_ = false;
    int pause_index_ = 0;
    bool first_mouse_ = true;
    double last_mouse_x_ = 0.0;
    double last_mouse_y_ = 0.0;
    double scroll_accum_ = 0.0;
    float cursor_x_ = 0.0F;
    float cursor_y_ = 0.0F;
    bool screenshot_requested_ = false;
    double last_title_update_ = 0.0;
    double last_save_ = 0.0;
    double fps_window_start_ = 0.0;
    int fps_frames_ = 0;
    int fps_ = 0;

    // Rendering.
    unsigned int atlas_texture_ = 0;
    bool textured_ = false;
    TileUvTable uv_table_;
    Gui gui_;
    Sprite hotbar_sprite_;
    Sprite selection_sprite_;
    Sprite heart_container_;
    Sprite heart_full_;
    Sprite heart_half_;
    Sprite air_sprite_;
    Sprite armor_empty_;
    Sprite armor_full_;
    Sprite armor_half_;
    Sprite food_empty_;
    Sprite food_full_;
    Sprite food_half_;
    std::map<int, Sprite> item_sprites_;

    // Window.
    bool settings_dirty_ = false;
    int windowed_x_ = 100;
    int windowed_y_ = 100;
    int windowed_width_ = 1280;
    int windowed_height_ = 720;
    std::map<int, bool> hotkey_state_;
    struct ChatLine {
        std::string text;
        double time = 0.0;
    };
    std::string chat_input_;
    std::vector<ChatLine> chat_log_;
    std::vector<std::string> chat_history_;
    int chat_history_pos_ = -1;
    std::string pending_chars_;     // typed characters, filled by the GLFW callbacks
    std::vector<int> pending_keys_; // Enter, Backspace, Up, Down
    std::string notice_;
    double notice_until_ = 0.0;
    double item_name_until_ = 0.0;
};

} // namespace minecpp
