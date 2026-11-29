#include "block.hpp"
#include "chunk.hpp"
#include "math.hpp"
#include "mesh.hpp"
#include "world.hpp"

#include <algorithm>
#include <stdexcept>
#include <cstddef>
#include <chrono>
#include <filesystem>
#include <iostream>
#include <thread>
#include <vector>

using namespace minecpp;

#define CHECK(expression) do { if (!(expression)) throw std::runtime_error("Test failed: " #expression); } while (false)

int main() {
    CHECK(floor_div(0, 16) == 0);
    CHECK(floor_div(15, 16) == 0);
    CHECK(floor_div(16, 16) == 1);
    CHECK(floor_div(-1, 16) == -1);
    CHECK(floor_div(-16, 16) == -1);
    CHECK(floor_div(-17, 16) == -2);
    CHECK(positive_mod(-1, 16) == 15);

    for (int z = -400; z <= 400; z += 37) {
        for (int x = -400; x <= 400; x += 41) {
            const int height = World::terrain_height(1337U, x, z);
            CHECK(height >= 7 && height <= 82);
            CHECK(height == World::terrain_height(1337U, x, z));
        }
    }

    const auto generated_a = World::generate_chunk_blocks({-2, 3}, 12345U);
    const auto generated_b = World::generate_chunk_blocks({-2, 3}, 12345U);
    CHECK(generated_a.size() == static_cast<std::size_t>(kChunkSize * kWorldHeight * kChunkSize));
    CHECK(generated_a == generated_b);

    for (int z = 0; z < kChunkSize; ++z) {
        for (int x = 0; x < kChunkSize; ++x) {
            CHECK(generated_a[block_index(x, 0, z)] == Block::Bedrock);
            const int world_x = -2 * kChunkSize + x;
            const int world_z = 3 * kChunkSize + z;
            const int top = World::terrain_height(12345U, world_x, world_z);
            const Block surface = generated_a[block_index(x, top, z)];
            CHECK(surface == Block::Grass || surface == Block::Sand);
            const Block above = generated_a[block_index(x, top + 1, z)];
            CHECK(above == Block::Air || above == Block::Wood || above == Block::Leaves || above == Block::Water);
            // Hollows are flooded exactly up to sea level.
            if (top < kSeaLevel) {
                for (int y = top + 1; y <= kSeaLevel; ++y) CHECK(generated_a[block_index(x, y, z)] == Block::Water);
                CHECK(generated_a[block_index(x, kSeaLevel + 1, z)] == Block::Air);
            }
        }
    }

    const BlockEdit edit{{-31, 20, 49}, Block::Wood};
    const auto edited = World::generate_chunk_blocks({-2, 3}, 12345U, {edit});
    CHECK(edited[block_index(1, 20, 1)] == Block::Wood);
    CHECK(edited != generated_a);

    ChunkSnapshot one;
    one.position = {0, 0};
    one.blocks.assign(static_cast<std::size_t>(kWorldHeight * (kChunkSize + 2) * (kChunkSize + 2)), Block::Air);
    const auto snapshot_index = [](int x, int y, int z) {
        return (static_cast<std::size_t>(y) * (kChunkSize + 2) + static_cast<std::size_t>(z + 1)) *
               (kChunkSize + 2) + static_cast<std::size_t>(x + 1);
    };
    one.blocks[snapshot_index(4, 10, 4)] = Block::Stone;
    CHECK(build_chunk_mesh(one).size() == 36U);

    one.blocks[snapshot_index(5, 10, 4)] = Block::Dirt;
    CHECK(build_chunk_mesh(one).size() == 60U);

    // Water: not solid, does not hide neighbouring faces, own blended mesh.
    CHECK(!is_solid(Block::Water) && is_liquid(Block::Water) && !is_opaque(Block::Water));
    CHECK(is_solid(Block::Stone) && is_opaque(Block::Stone) && !is_opaque(Block::Air));
    one.blocks[snapshot_index(5, 10, 4)] = Block::Water;
    CHECK(build_chunk_mesh(one).size() == 36U);        // the stone keeps all six faces
    CHECK(build_water_mesh(one).size() == 30U);        // five faces, the one touching stone is hidden
    one.blocks[snapshot_index(5, 11, 4)] = Block::Water;
    CHECK(build_water_mesh(one).size() == 54U);        // the face between the two waters is dropped
    {
        const auto surface = build_water_mesh(one);
        float highest = 0.0F;
        for (const MeshVertex& v : surface) highest = std::max(highest, v.y);
        CHECK(highest == 11.875F);                      // top surface sits below the block top
    }
    CHECK(block_hardness(Block::Stone) == 1.5F && block_hardness(Block::Bedrock) < 0.0F);

    {
        World small(1U, 4);
        small.set_render_distance(99);
        CHECK(small.render_distance() == 8);
        small.set_render_distance(0);
        CHECK(small.render_distance() == 2);
    }

    const auto save_path = std::filesystem::temp_directory_path() / "minecpp-world-tests.mcw";
    std::error_code remove_error;
    std::filesystem::remove(save_path, remove_error);
    {
        World world(24680U, 2);
        bool ready = false;
        for (int attempt = 0; attempt < 10000 && !ready; ++attempt) {
            world.update_streaming(8, 8);
            world.pump_jobs();
            ready = world.has_spawn_chunk();
            if (!ready) std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        CHECK(ready);
        const int ground = World::terrain_height(world.seed(), 1, 1);
        CHECK(world.set_block(1, ground + 1, 1, Block::Wood));
        world.save(save_path);
    }
    {
        World restored(1U, 2);
        restored.load(save_path);
        CHECK(restored.seed() == 24680U);
        bool ready = false;
        for (int attempt = 0; attempt < 10000 && !ready; ++attempt) {
            restored.update_streaming(8, 8);
            restored.pump_jobs();
            ready = restored.has_spawn_chunk();
            if (!ready) std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        CHECK(ready);
        const int ground = World::terrain_height(restored.seed(), 1, 1);
        CHECK(restored.get_block(1, ground + 1, 1) == Block::Wood);
    }
    std::filesystem::remove(save_path, remove_error);

    std::cout << "MineCPP world tests passed\n";
    return 0;
}
