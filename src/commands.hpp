#pragma once

// Chat commands: /help, /gamemode, /time, /give, /clear, /tp, /kill, /seed, /summon.
// Pure parsing, no game state: the game executes the returned Command. A line that
// does not start with '/' is a chat message.

#include "block.hpp"
#include "block_inventory.hpp"
#include "gamemode.hpp"
#include "item_data.hpp"

#include <algorithm>
#include <array>
#include <cstdlib>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace minecpp {

enum class CommandKind { Say, Help, GameMode, TimeSet, TimeAdd, TimeQuery, Give, Clear, Teleport, Kill, Seed, Summon, Error };

struct Command {
    CommandKind kind = CommandKind::Error;
    std::string text;                      // chat message, or the error text
    GameMode mode = GameMode::Survival;    // GameMode
    float ticks = 0.0F;                    // TimeSet, TimeAdd
    BlockSlot stack;                       // Give
    std::array<float, 3> coords{};         // Teleport
    std::array<bool, 3> relative{};        // Teleport: '~' means relative to the player
    std::string target;                    // Summon: "pig" or "zombie"
};

namespace detail {

inline std::string normalize_name(std::string_view text) {
    std::string name;
    for (const char c : text) {
        if (c >= 'A' && c <= 'Z') name.push_back(static_cast<char>(c - 'A' + 'a'));
        else if (c == ' ' || c == '-') name.push_back('_');
        else name.push_back(c);
    }
    if (name.rfind("minecraft:", 0) == 0) name.erase(0, 10);
    return name;
}

inline std::vector<std::string> split_words(std::string_view line) {
    std::vector<std::string> words;
    std::string current;
    for (const char c : line) {
        if (c == ' ' || c == '\t') {
            if (!current.empty()) words.push_back(std::move(current));
            current.clear();
        } else {
            current.push_back(c);
        }
    }
    if (!current.empty()) words.push_back(std::move(current));
    return words;
}

inline bool parse_number(const std::string& text, float& out) {
    if (text.empty()) return false;
    char* end = nullptr;
    const float value = std::strtof(text.c_str(), &end);
    if (end != text.c_str() + text.size()) return false;
    if (!(value > -3.0e7F && value < 3.0e7F)) return false;   // also rejects NaN and infinity
    out = value;
    return true;
}

}  // namespace detail

// An item key ("iron_sword") or a block name ("cobblestone", "oak planks", "crafting_table").
// `count` is clamped to the stack limit. False when the name is unknown.
inline bool resolve_stack(std::string_view name, int count, BlockSlot& out) {
    const std::string wanted = detail::normalize_name(name);
    if (wanted.empty()) return false;
    BlockSlot slot;
    if (const ItemInfo* info = find_item_by_key(wanted)) {
        slot = make_item_slot(info->id, 1);
    } else {
        static constexpr std::array<std::pair<std::string_view, Block>, 8> kAliases{{
            {"planks", Block::Planks}, {"oak_log", Block::Wood}, {"log", Block::Wood}, {"grass_block", Block::Grass},
            {"stripped_log", Block::StrippedLog}, {"path", Block::DirtPath}, {"table", Block::CraftingTable},
            {"grass_path", Block::DirtPath}}};
        Block found = Block::Air;
        for (const auto& [alias, block] : kAliases) {
            if (alias == wanted) found = block;
        }
        for (int id = static_cast<int>(Block::Grass); id <= static_cast<int>(kLastBlock) && found == Block::Air; ++id) {
            const Block block = static_cast<Block>(id);
            if (detail::normalize_name(block_name(block)) == wanted) found = block;
        }
        if (found == Block::Air) return false;
        slot = make_block_slot(found, 1);
    }
    slot.count = std::clamp(count, 1, slot.stack_limit());
    out = slot;
    return true;
}

inline std::vector<std::string> command_help_lines() {
    return {
        "/gamemode <survival|creative|adventure|spectator>",
        "/time set <day|noon|night|midnight|ticks>, /time add <ticks>, /time query",
        "/give <item or block> [count]    /clear    /kill",
        "/tp <x> <y> <z>  (~ = relative)    /summon <pig|zombie>    /seed",
    };
}

inline Command parse_command(std::string_view line) {
    Command command;
    const std::vector<std::string> words = detail::split_words(line);
    if (words.empty()) {
        command.kind = CommandKind::Say;
        return command;
    }
    if (words[0].front() != '/') {
        command.kind = CommandKind::Say;
        command.text = std::string(line);
        return command;
    }
    auto fail = [&command](const std::string& text) {
        command.kind = CommandKind::Error;
        command.text = text;
        return command;
    };
    const std::string name = detail::normalize_name(std::string_view(words[0]).substr(1));

    if (name == "help" || name == "?") {
        command.kind = CommandKind::Help;
    } else if (name == "gamemode" || name == "gm") {
        if (words.size() != 2 || !parse_game_mode(words[1], command.mode)) return fail("Usage: /gamemode <survival|creative|adventure|spectator>");
        command.kind = CommandKind::GameMode;
    } else if (name == "time") {
        if (words.size() == 2 && words[1] == "query") {
            command.kind = CommandKind::TimeQuery;
        } else if (words.size() == 3 && (words[1] == "set" || words[1] == "add")) {
            const std::string value = detail::normalize_name(words[2]);
            float ticks = 0.0F;
            bool ok = true;
            if (words[1] == "set" && value == "day") ticks = 1000.0F;
            else if (words[1] == "set" && value == "noon") ticks = 6000.0F;
            else if (words[1] == "set" && value == "night") ticks = 13000.0F;
            else if (words[1] == "set" && value == "midnight") ticks = 18000.0F;
            else ok = detail::parse_number(words[2], ticks);
            if (!ok) return fail("Not a time: " + words[2]);
            command.kind = words[1] == "set" ? CommandKind::TimeSet : CommandKind::TimeAdd;
            command.ticks = ticks;
        } else {
            return fail("Usage: /time set <day|noon|night|midnight|ticks>, /time add <ticks>, /time query");
        }
    } else if (name == "give") {
        if (words.size() < 2 || words.size() > 3) return fail("Usage: /give <item or block> [count]");
        float count = 1.0F;
        if (words.size() == 3 && (!detail::parse_number(words[2], count) || count < 1.0F)) return fail("Not a count: " + words[2]);
        if (!resolve_stack(words[1], static_cast<int>(std::min(count, 1000.0F)), command.stack)) return fail("Unknown item: " + words[1]);
        command.kind = CommandKind::Give;
    } else if (name == "clear") {
        command.kind = CommandKind::Clear;
    } else if (name == "kill") {
        command.kind = CommandKind::Kill;
    } else if (name == "seed") {
        command.kind = CommandKind::Seed;
    } else if (name == "tp" || name == "teleport") {
        if (words.size() != 4) return fail("Usage: /tp <x> <y> <z>  (~ = relative to you)");
        for (std::size_t i = 0; i < 3; ++i) {
            std::string word = words[i + 1];
            if (!word.empty() && word[0] == '~') {
                command.relative[i] = true;
                word.erase(0, 1);
                if (word.empty()) {
                    command.coords[i] = 0.0F;
                    continue;
                }
            }
            if (!detail::parse_number(word, command.coords[i])) return fail("Not a number: " + words[i + 1]);
        }
        command.kind = CommandKind::Teleport;
    } else if (name == "summon") {
        const std::string what = words.size() == 2 ? detail::normalize_name(words[1]) : std::string();
        if (what != "pig" && what != "zombie") return fail("Usage: /summon <pig|zombie>");
        command.kind = CommandKind::Summon;
        command.target = what;
    } else {
        return fail("Unknown command: " + words[0] + " (try /help)");
    }
    return command;
}

}  // namespace minecpp
