#pragma once
#include "pillager_outpost_runtime_check.hpp"

inline int RunSurfaceStructureRegression()
{
    const int outpostResult = RunPillagerOutpostRegression();
    if (outpostResult) return outpostResult;
    auto* server = gMinecraftServer;
    for (int seed = 1; seed <= 16; ++seed)
    {
        auto* world = WorldgenCheck::createWorld(server, seed, 0, true);
        server->mLevels[0] = world;
        const auto start = std::chrono::steady_clock::now();
        std::unique_ptr<BlockPos> location(world->findNearestMapFeature(
            LargeFeature::PILLAGER_OUTPOST, BlockPos(0, 72, 0), false));
        if (!location)
        {
            std::printf("FAIL: default-size world seed %d has no outpost\n", seed);
            return 40;
        }
        std::printf("PASS: default-size seed %d outpost at %d,%d (%lld ms)\n", seed, location->x, location->z,
            static_cast<long long>(std::chrono::duration_cast<std::chrono::milliseconds>(
                std::chrono::steady_clock::now() - start).count()));
    }
    auto* world = WorldgenCheck::createWorld(server, 1, 0);
    auto* cache = static_cast<ServerChunkCache*>(world->getChunkSource());
    cache->create(0, 0);
    const BlockPos origin(4, 100, 4);
    StructureTemplate structure;
    using Info = StructureTemplate::StructureBlockInfo;
    structure.setNative(BlockPos(3, 1, 1),
        {new Info(BlockPos(0, 0, 0), Blocks::air->defaultBlockState(), nullptr),
         new Info(BlockPos(1, 0, 0), Blocks::air->defaultBlockState(), nullptr),
         new Info(BlockPos(2, 0, 0), Blocks::cobblestone->defaultBlockState(), nullptr)}, {}, {});
    const std::vector<Block*> naturalBlocks = {Blocks::grass, Blocks::dirt, Blocks::stone, Blocks::log, Blocks::leaves};
    for (auto* natural : naturalBlocks)
    {
        world->setBlock(origin, natural->defaultBlockState(), 0, false);
        world->setBlock(origin.east(), natural->defaultBlockState(), 0, false);
        StructurePlaceSettings settings;
        settings.preserveTerrain = true;
        structure.placeInWorld(world, origin, &settings, 0);
        if (world->getBlock(origin) != natural || world->getBlock(origin.east()) != natural
            || world->getBlock(origin.east(2)) != Blocks::cobblestone)
            return 41;
    }
    StructurePlaceSettings ordinary;
    structure.placeInWorld(world, origin, &ordinary, 0);
    if (!world->isEmptyBlock(origin)) return 42;
    std::puts("PASS: surface template air preserves ground and trees; ordinary templates still clear air");
    std::puts("PASS: surface structure regression");
    return 0;
}
