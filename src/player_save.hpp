#pragma once

// Saving the player next to the world: position, health, food, inventory, worn
// armor, the world clock and the furnaces. A small line-based text format
// (`minecpp-player 1` header), so it can be read and fixed by hand. Pure logic.
// Loading is forgiving: a bad line is skipped, values are clamped to sane ranges.
// Items are stored by key (not by id), so the item table can grow without breaking saves.

#include "block_inventory.hpp"
#include "effects.hpp"
#include "furnace.hpp"
#include "item_data.hpp"
#include "math.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <sstream>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

namespace minecpp {

struct SavedFurnace {
    int x = 0;
    int y = 0;
    int z = 0;
    FurnaceState state;
};

struct PlayerSave {
    Vec3 position;
    float yaw = 0.0F;
    float pitch = 0.0F;
    float health = 20.0F;
    float food = 20.0F;
    float saturation = 5.0F;
    float clock_ticks = 1000.0F;
    int selected = 0;
    std::array<BlockSlot, 36> inventory{};
    std::array<BlockSlot, 4> armor{};
    std::vector<SavedFurnace> furnaces;
    std::vector<EffectInstance> effects;
    float absorption = 0.0F;
    std::vector<std::array<int, 4>> flows;   // x, y, z, level of flowing water
};

// "-" = empty, "b:<block id>:<count>" = a block, "i:<key>:<count>:<damage>:<charged>" = an item.
inline std::string encode_slot(const BlockSlot& slot) {
    if (slot.empty()) return "-";
    if (!slot.is_item()) return "b:" + std::to_string(static_cast<int>(slot.block)) + ":" + std::to_string(slot.count);
    const ItemInfo* info = slot.info();
    if (info == nullptr) return "-";
    return "i:" + info->key + ":" + std::to_string(slot.count) + ":" + std::to_string(slot.damage) + ":" + (slot.charged ? "1" : "0");
}

namespace detail {

inline bool parse_int(std::string_view text, int& out) {
    if (text.empty()) return false;
    const char* end = text.data() + text.size();
    const auto result = std::from_chars(text.data(), end, out);
    return result.ec == std::errc{} && result.ptr == end;
}

inline bool parse_float(const std::string& text, float& out) {
    if (text.empty()) return false;
    char* end = nullptr;
    const float value = std::strtof(text.c_str(), &end);
    if (end != text.c_str() + text.size() || !std::isfinite(value)) return false;
    out = value;
    return true;
}

inline std::string format_float(float value) {
    char buffer[40];
    std::snprintf(buffer, sizeof buffer, "%.9g", static_cast<double>(value));
    return buffer;
}

inline std::vector<std::string> split(std::string_view text, char separator) {
    std::vector<std::string> parts;
    std::size_t start = 0;
    while (true) {
        const std::size_t at = text.find(separator, start);
        if (at == std::string_view::npos) {
            parts.emplace_back(text.substr(start));
            break;
        }
        parts.emplace_back(text.substr(start, at - start));
        start = at + 1;
    }
    return parts;
}

}  // namespace detail

// False when the text is malformed or names an unknown block or item. `out` is untouched then.
inline bool decode_slot(std::string_view text, BlockSlot& out) {
    if (text == "-") {
        out = BlockSlot{};
        return true;
    }
    const std::vector<std::string> parts = detail::split(text, ':');
    BlockSlot slot;
    if (parts.size() == 3 && parts[0] == "b") {
        int block = 0;
        if (!detail::parse_int(parts[1], block) || !detail::parse_int(parts[2], slot.count)) return false;
        if (block <= static_cast<int>(Block::Air) || block > static_cast<int>(kLastBlock)) return false;
        slot.block = static_cast<Block>(block);
    } else if (parts.size() == 5 && parts[0] == "i") {
        const ItemInfo* info = find_item_by_key(parts[1]);
        int charged = 0;
        if (info == nullptr || !detail::parse_int(parts[2], slot.count) || !detail::parse_int(parts[3], slot.damage) ||
            !detail::parse_int(parts[4], charged)) return false;
        slot.item = info->id;
        slot.charged = charged != 0;
    } else {
        return false;
    }
    if (slot.count <= 0) return false;
    slot.count = std::min(slot.count, slot.stack_limit());
    slot.damage = std::max(0, slot.damage);
    out = slot;
    return true;
}

inline std::string serialize_player(const PlayerSave& save) {
    using detail::format_float;
    std::ostringstream out;
    out << "minecpp-player 1\n";
    out << "pos " << format_float(save.position.x) << ' ' << format_float(save.position.y) << ' ' << format_float(save.position.z) << '\n';
    out << "look " << format_float(save.yaw) << ' ' << format_float(save.pitch) << '\n';
    out << "vitals " << format_float(save.health) << ' ' << format_float(save.food) << ' ' << format_float(save.saturation) << '\n';
    out << "clock " << format_float(save.clock_ticks) << '\n';
    out << "selected " << save.selected << '\n';
    for (std::size_t i = 0; i < save.inventory.size(); ++i) {
        if (!save.inventory[i].empty()) out << "slot " << i << ' ' << encode_slot(save.inventory[i]) << '\n';
    }
    for (std::size_t i = 0; i < save.armor.size(); ++i) {
        if (!save.armor[i].empty()) out << "armor " << i << ' ' << encode_slot(save.armor[i]) << '\n';
    }
    for (const SavedFurnace& f : save.furnaces) {
        out << "furnace " << f.x << ' ' << f.y << ' ' << f.z << ' ' << format_float(f.state.burn_left) << ' '
            << format_float(f.state.burn_total) << ' ' << format_float(f.state.progress) << ' ' << encode_slot(f.state.input)
            << ' ' << encode_slot(f.state.fuel) << ' ' << encode_slot(f.state.output) << '\n';
    }
    for (const EffectInstance& e : save.effects) {
        out << "effect " << static_cast<int>(e.kind) << ' ' << e.amplifier << ' ' << format_float(e.seconds) << '\n';
    }
    if (save.absorption > 0.0F) out << "absorption " << format_float(save.absorption) << '\n';
    for (const std::array<int, 4>& flow : save.flows) {
        out << "flow " << flow[0] << ' ' << flow[1] << ' ' << flow[2] << ' ' << flow[3] << '\n';
    }
    return out.str();
}

// False when the header is missing. Bad lines are skipped; `out` starts from its current values.
inline bool parse_player(std::string_view text, PlayerSave& out) {
    std::istringstream in{std::string(text)};
    std::string line;
    if (!std::getline(in, line)) return false;
    while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
    if (line != "minecpp-player 1") return false;

    PlayerSave save = out;
    save.inventory = {};
    save.armor = {};
    save.furnaces.clear();
    save.flows.clear();
    save.effects.clear();
    save.absorption = 0.0F;
    while (std::getline(in, line)) {
        std::istringstream words(line);
        std::string key;
        words >> key;
        std::vector<std::string> a;
        for (std::string w; words >> w;) a.push_back(w);
        float f[3] = {0.0F, 0.0F, 0.0F};
        auto floats = [&](std::size_t from, std::size_t count) {
            if (a.size() < from + count) return false;
            for (std::size_t i = 0; i < count; ++i) {
                if (!detail::parse_float(a[from + i], f[i])) return false;
            }
            return true;
        };
        if (key == "pos" && floats(0, 3)) {
            save.position = {f[0], f[1], f[2]};
        } else if (key == "look" && floats(0, 2)) {
            save.yaw = f[0];
            save.pitch = std::clamp(f[1], -90.0F, 90.0F);
        } else if (key == "vitals" && floats(0, 3)) {
            save.health = std::clamp(f[0], 1.0F, 20.0F);   // a dead player is never saved
            save.food = std::clamp(f[1], 0.0F, 20.0F);
            save.saturation = std::clamp(f[2], 0.0F, 20.0F);
        } else if (key == "clock" && floats(0, 1)) {
            save.clock_ticks = f[0];
        } else if (key == "selected" && a.size() >= 1) {
            int n = 0;
            if (detail::parse_int(a[0], n)) save.selected = std::clamp(n, 0, 8);
        } else if ((key == "slot" || key == "armor") && a.size() >= 2) {
            int index = 0;
            BlockSlot slot;
            const std::size_t limit = key == "slot" ? save.inventory.size() : save.armor.size();
            if (!detail::parse_int(a[0], index) || index < 0 || static_cast<std::size_t>(index) >= limit) continue;
            if (!decode_slot(a[1], slot)) continue;
            if (key == "slot") save.inventory[static_cast<std::size_t>(index)] = slot;
            else save.armor[static_cast<std::size_t>(index)] = slot;
        } else if (key == "effect" && a.size() >= 3) {
            int kind = 0;
            int amplifier = 0;
            float seconds = 0.0F;
            if (detail::parse_int(a[0], kind) && detail::parse_int(a[1], amplifier) && detail::parse_float(a[2], seconds) && kind >= 0 &&
                kind <= static_cast<int>(EffectKind::Hunger) && amplifier >= 0 && amplifier <= 255 && seconds > 0.0F) {
                save.effects.push_back({static_cast<EffectKind>(kind), amplifier, std::min(seconds, 36000.0F)});
            }
        } else if (key == "absorption" && floats(0, 1)) {
            save.absorption = std::clamp(f[0], 0.0F, 40.0F);
        } else if (key == "flow" && a.size() >= 4) {
            std::array<int, 4> flow{};
            bool ok = true;
            for (std::size_t i = 0; i < 4; ++i) ok = ok && detail::parse_int(a[i], flow[i]);
            if (ok && flow[3] >= 1 && flow[3] <= 7) save.flows.push_back(flow);
        } else if (key == "furnace" && a.size() >= 9) {
            SavedFurnace furnace;
            if (!detail::parse_int(a[0], furnace.x) || !detail::parse_int(a[1], furnace.y) || !detail::parse_int(a[2], furnace.z)) continue;
            if (!floats(3, 3)) continue;
            furnace.state.burn_left = std::max(0.0F, f[0]);
            furnace.state.burn_total = std::max(0.0F, f[1]);
            furnace.state.progress = std::clamp(f[2], 0.0F, kSmeltSeconds);
            BlockSlot input_slot;
            BlockSlot fuel_slot;
            BlockSlot output_slot;
            if (!decode_slot(a[6], input_slot) || !decode_slot(a[7], fuel_slot) || !decode_slot(a[8], output_slot)) continue;
            furnace.state.input = input_slot;
            furnace.state.fuel = fuel_slot;
            furnace.state.output = output_slot;
            save.furnaces.push_back(furnace);
        }
    }
    out = save;
    return true;
}

}  // namespace minecpp
