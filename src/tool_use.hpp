#pragma once

// What right click does with a tool or a bucket on a block. Pure logic: the game
// passes in what it sees and applies the answer.
//   axe     strips a log
//   hoe     tills grass, dirt and paths into farmland (air above)
//   shovel  flattens grass into a path (air above)
//   bucket  picks up water; a water bucket puts a water block into an empty cell

#include "block.hpp"
#include "item_data.hpp"

#include <optional>

namespace minecpp {

// The block that replaces `target`, or nothing when the tool does nothing here.
inline std::optional<Block> tool_use_result(ToolKind tool, Block target, Block above) {
    switch (tool) {
        case ToolKind::Axe:
            if (target == Block::Wood) return Block::StrippedLog;
            break;
        case ToolKind::Hoe:
            if ((target == Block::Grass || target == Block::Dirt || target == Block::DirtPath) && above == Block::Air) {
                return Block::Farmland;
            }
            break;
        case ToolKind::Shovel:
            if (target == Block::Grass && above == Block::Air) return Block::DirtPath;
            break;
        default: break;
    }
    return std::nullopt;
}

enum class BucketAction { None, Fill, Empty };

// `looked_at` = the first block on the line of sight that is not air (water counts),
// `placement_cell` = the empty-looking cell in front of the targeted solid face.
inline BucketAction bucket_action(const ItemInfo& item, Block looked_at, Block placement_cell) {
    if (item.key == "bucket" && looked_at == Block::Water) return BucketAction::Fill;
    if (item.key == "water_bucket" && placement_cell == Block::Air) return BucketAction::Empty;
    return BucketAction::None;
}

}  // namespace minecpp
