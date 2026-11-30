#pragma once

// Crafting: shaped and shapeless recipes on a 3x3 grid (a smaller pattern may
// sit anywhere in the grid). Pure logic; the GUI lives in renderer.cpp.
// Ingredients are written as short names: "log", "stone", "dirt", "sand",
// "grass", "leaves", "planks", "cobblestone", "gravel" (blocks) or an item key
// from item_data.hpp ("stick", "iron_ingot", ...).

#include "block_inventory.hpp"
#include "item_data.hpp"

#include <algorithm>
#include <array>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace minecpp {

inline constexpr int kCraftSize = 3;
using CraftGrid = std::array<BlockSlot, kCraftSize * kCraftSize>;

struct Ingredient {
    Block block = Block::Air;
    int item = 0;
    [[nodiscard]] bool empty() const { return block == Block::Air && item == 0; }
};

inline Ingredient parse_ingredient(std::string_view name) {
    Ingredient r;
    if (name.empty() || name == " " || name == ".") return r;
    if (name == "log") r.block = Block::Wood;
    else if (name == "stone") r.block = Block::Stone;
    else if (name == "dirt") r.block = Block::Dirt;
    else if (name == "sand") r.block = Block::Sand;
    else if (name == "grass") r.block = Block::Grass;
    else if (name == "leaves") r.block = Block::Leaves;
    else if (name == "planks") r.block = Block::Planks;
    else if (name == "cobblestone") r.block = Block::Cobblestone;
    else if (name == "gravel") r.block = Block::Gravel;
    else if (const ItemInfo* info = find_item_by_key(name)) r.item = info->id;
    return r;
}

struct Recipe {
    bool shaped = true;
    int width = 0;                       // shaped only
    int height = 0;
    std::vector<Ingredient> cells;       // shaped: width*height row by row; shapeless: the list
    BlockSlot result;
};

inline bool ingredient_matches(const Ingredient& need, const BlockSlot& have) {
    if (need.empty()) return have.empty();
    if (have.empty()) return false;
    return have.block == need.block && have.item == need.item;
}

class CraftingBook {
public:
    // Rows are strings of space separated names, e.g. {"planks planks", "planks planks"}.
    void add_shaped(const std::vector<std::string>& rows, const BlockSlot& result) {
        Recipe r;
        r.shaped = true;
        r.height = static_cast<int>(rows.size());
        for (const std::string& row : rows) {
            std::vector<Ingredient> parsed;
            std::size_t pos = 0;
            while (pos <= row.size()) {
                const std::size_t end = row.find(' ', pos);
                const std::string token = row.substr(pos, end == std::string::npos ? std::string::npos : end - pos);
                parsed.push_back(parse_ingredient(token.empty() ? "." : token));
                if (end == std::string::npos) break;
                pos = end + 1;
            }
            r.width = std::max(r.width, static_cast<int>(parsed.size()));
            r.cells.insert(r.cells.end(), parsed.begin(), parsed.end());
        }
        // Rows are expected to be the same width.
        r.result = result;
        recipes_.push_back(std::move(r));
    }

    void add_shapeless(const std::vector<std::string>& names, const BlockSlot& result) {
        Recipe r;
        r.shaped = false;
        for (const std::string& n : names) r.cells.push_back(parse_ingredient(n));
        r.result = result;
        recipes_.push_back(std::move(r));
    }

    // Result of the grid, or an empty slot when nothing matches.
    [[nodiscard]] BlockSlot match(const CraftGrid& grid) const {
        int min_x = kCraftSize, min_y = kCraftSize, max_x = -1, max_y = -1, filled = 0;
        for (int y = 0; y < kCraftSize; ++y) {
            for (int x = 0; x < kCraftSize; ++x) {
                if (grid[static_cast<std::size_t>(y * kCraftSize + x)].empty()) continue;
                min_x = std::min(min_x, x); max_x = std::max(max_x, x);
                min_y = std::min(min_y, y); max_y = std::max(max_y, y);
                ++filled;
            }
        }
        if (filled == 0) return {};
        const int w = max_x - min_x + 1;
        const int h = max_y - min_y + 1;
        for (const Recipe& r : recipes_) {
            if (r.shaped) {
                if (r.width != w || r.height != h) continue;
                if (shaped_matches(r, grid, min_x, min_y, false) || shaped_matches(r, grid, min_x, min_y, true)) return r.result;
            } else if (shapeless_matches(r, grid, filled)) {
                return r.result;
            }
        }
        return {};
    }

    // Takes one of each ingredient out of the grid after a craft.
    static void consume(CraftGrid& grid) {
        for (BlockSlot& s : grid) {
            if (s.empty()) continue;
            if (--s.count <= 0) s = BlockSlot{};
        }
    }

    [[nodiscard]] std::size_t size() const { return recipes_.size(); }

    // The vanilla recipes for the blocks and items that exist here.
    static CraftingBook vanilla() {
        CraftingBook b;
        auto item = [](const char* key, int count) {
            const ItemInfo* info = find_item_by_key(key);
            return info != nullptr ? make_item_slot(info->id, count) : BlockSlot{};
        };
        // Rows use M for the material, S for a stick, "." for an empty cell.
        auto shaped = [&](const std::vector<const char*>& pattern, const char* material, const BlockSlot& result) {
            std::vector<std::string> rows;
            for (const char* row : pattern) rows.push_back(expand_row(row, material));
            b.add_shaped(rows, result);
        };

        b.add_shapeless({"log"}, make_block_slot(Block::Planks, 4));
        b.add_shaped({"planks", "planks"}, item("stick", 4));
        b.add_shaped({"planks planks", "planks planks"}, make_block_slot(Block::CraftingTable, 1));
        b.add_shaped({"cobblestone cobblestone cobblestone", "cobblestone . cobblestone", "cobblestone cobblestone cobblestone"},
                     make_block_slot(Block::Furnace, 1));

        const struct { const char* prefix; const char* material; } tool_tiers[] = {
            {"wooden", "planks"}, {"stone", "cobblestone"}, {"golden", "gold_ingot"}, {"iron", "iron_ingot"}, {"diamond", "diamond"},
        };
        const struct { const char* name; std::vector<const char*> pattern; } tools[] = {
            {"pickaxe", {"M M M", ". S .", ". S ."}},
            {"axe", {"M M", "M S", ". S"}},
            {"shovel", {"M", "S", "S"}},
            {"hoe", {"M M", ". S", ". S"}},
            {"sword", {"M", "M", "S"}},
        };
        for (const auto& tier : tool_tiers) {
            for (const auto& tool : tools) {
                shaped(tool.pattern, tier.material, item((std::string(tier.prefix) + "_" + tool.name).c_str(), 1));
            }
        }

        const struct { const char* name; std::vector<const char*> pattern; } pieces[] = {
            {"helmet", {"M M M", "M . M"}},
            {"chestplate", {"M . M", "M M M", "M M M"}},
            {"leggings", {"M M M", "M . M", "M . M"}},
            {"boots", {"M . M", "M . M"}},
        };
        const struct { const char* prefix; const char* material; } armor_tiers[] = {
            {"golden", "gold_ingot"}, {"iron", "iron_ingot"}, {"diamond", "diamond"},
        };
        for (const auto& tier : armor_tiers) {
            for (const auto& piece : pieces) {
                shaped(piece.pattern, tier.material, item((std::string(tier.prefix) + "_" + piece.name).c_str(), 1));
            }
        }

        b.add_shaped({"planks iron_ingot planks", "planks planks planks", ". planks ."}, item("shield", 1));
        b.add_shaped({"iron_ingot . iron_ingot", ". iron_ingot ."}, item("bucket", 1));
        b.add_shaped({". iron_ingot", "iron_ingot ."}, item("shears", 1));
        b.add_shapeless({"iron_ingot", "flint"}, item("flint_and_steel", 1));
        b.add_shaped({". stick string", "stick . string", ". stick string"}, item("bow", 1));
        b.add_shaped({"flint", "stick", "feather"}, item("arrow", 4));
        b.add_shaped({". iron_ingot .", "iron_ingot redstone iron_ingot", ". iron_ingot ."}, item("compass", 1));
        b.add_shaped({". gold_ingot .", "gold_ingot redstone gold_ingot", ". gold_ingot ."}, item("clock", 1));
        return b;
    }

private:
    // Replaces M with the material and S with a stick in a pattern row.
    static std::string expand_row(const char* row, const char* material) {
        std::string out;
        for (const char* p = row; *p != 0; ++p) {
            if (*p == 'M') out += material;
            else if (*p == 'S') out += "stick";
            else out += *p;
        }
        return out;
    }

    static bool shaped_matches(const Recipe& r, const CraftGrid& grid, int ox, int oy, bool mirrored) {
        for (int y = 0; y < r.height; ++y) {
            for (int x = 0; x < r.width; ++x) {
                const int rx = mirrored ? r.width - 1 - x : x;
                const Ingredient& need = r.cells[static_cast<std::size_t>(y * r.width + rx)];
                if (!ingredient_matches(need, grid[static_cast<std::size_t>((oy + y) * kCraftSize + ox + x)])) return false;
            }
        }
        return true;
    }

    static bool shapeless_matches(const Recipe& r, const CraftGrid& grid, int filled) {
        if (static_cast<int>(r.cells.size()) != filled) return false;
        std::array<bool, kCraftSize * kCraftSize> used{};
        for (const Ingredient& need : r.cells) {
            bool found = false;
            for (std::size_t i = 0; i < grid.size(); ++i) {
                if (used[i] || !ingredient_matches(need, grid[i])) continue;
                used[i] = true;
                found = true;
                break;
            }
            if (!found) return false;
        }
        return true;
    }

    std::vector<Recipe> recipes_;
};

}  // namespace minecpp
