#pragma once

#include "worldgen_runtime_check.hpp"
#include "game/world/block/BambooBlock.hpp"

inline int RunBambooWorldgenRegression()
{
    CGameNetworkManager::sInstance.Initialise();
    auto* server = new MinecraftServer();
    gMinecraftServer = server;
    server->mSettings = new Settings();
    server->mLevels = arrayWithLength<ServerLevel*>(3, true);
    server->setPlayers(new PlayerList(server, nullptr));

    constexpr long long seed = 8;
    constexpr int cx = -10, cz = 19;
    const BlockPos origin(cx * 16, 0, cz * 16);
    auto* world = WorldgenCheck::createWorld(server, seed, 0);
    server->mLevels[0] = world;
    auto* source = world->getBiomeSource();
    auto* cache = static_cast<ServerChunkCache*>(world->getChunkSource());
    for (int x = cx - 2; x <= cx + 2; ++x)
        for (int z = cz - 2; z <= cz + 2; ++z)
            cache->create(x, z);
    int stalks = 0;
    BlockPos first;
    for (int x = 0; x < 16; ++x)
        for (int z = 0; z < 16; ++z)
            for (int y = 1; y < world->getMaxBuildHeight() - 1; ++y)
            {
                const auto pos = origin.offset(x, y, z);
                if (world->getBlock(pos) == Blocks::bamboo && world->getBlock(pos.below()) != Blocks::bamboo)
                {
                    if (world->getBlock(pos.below()) != Blocks::grass && world->getBlock(pos.below()) != Blocks::dirt)
                        return 81;
                    if (stalks++ == 0)
                        first = pos;
                }
            }
    if (!stalks) return 86;
    const auto biomePosition = origin.offset(8, 0, 8);
    auto* chunk = world->getChunk(cx, cz);
    if (chunk->getBiome(biomePosition, source)->id != 168) return 82;
    ByteArrayOutputStream bytes;
    DataOutputStream out(&bytes);
    OldChunkStorage::save(chunk, world, &out);
    ByteArrayInputStream reader(bytes.toByteArray());
    DataInputStream in(&reader);
    std::unique_ptr<DataFixerUpper> fixer(DataFixers::createFixerUpper());
    std::unique_ptr<LevelChunk> restored(OldChunkStorage::load(world, &in, fixer.get(), nullptr));
    if (!restored || restored->getBiome(biomePosition, source)->id != 168) return 83;
    int height = 0;
    for (auto pos = first; world->getBlock(pos) == Blocks::bamboo; pos = pos.above(), ++height)
        if (world->getBlockState(pos) != restored->getBlockState(pos.x & 15, pos.y, pos.z & 15))
            return 84;
    if (height < 2 || height > 16) return 85;
    std::printf("PASS: bamboo biome 168 and %d natural stalks; seed %lld chunk (%d,%d), stalk %d,%d,%d height %d\n",
                stalks, seed, cx, cz, first.x, first.y, first.z, height);

    auto* bamboo = static_cast<BambooBlock*>(Blocks::bamboo);
    Random random(seed);
    const auto start = origin.offset(2, 115, 2);
    world->setBlock(start.below(), Blocks::grass->defaultBlockState(), 0, false);
    for (int y = 0; y <= 16; ++y)
        world->setBlock(start.above(y), Blocks::air->defaultBlockState(), 0, false);
    if (!bamboo->placeStalk(world, start, 5)) return 87;
    const auto top = start.above(4);
    for (int i = 0; i < 32 && world->isEmptyBlock(top.above()); ++i)
        bamboo->tick(world, top, world->getBlockState(top), &random);
    if (world->getBlock(top.above()) != bamboo) return 88;
    for (int i = 0; i < 16; ++i)
        bamboo->performBonemeal(world, &random, start, world->getBlockState(start));
    if (world->getBlock(start.above(15)) != bamboo || !world->isEmptyBlock(start.above(16))) return 89;

    for (int x = -24; x <= 23; ++x)
        for (int z = -24; z <= 23; ++z)
        {
            const BlockPos sample(x * 16 + 8, 0, z * 16 + 8);
            if (source->getBiome(sample) != Biome::JUNGLE) continue;
            auto* ordinary = cache->create(x, z);
            if (ordinary->getBiome(sample, source) != Biome::JUNGLE) return 90;
            std::printf("PASS: bamboo natural and bonemeal growth to 16; ordinary jungle chunk (%d,%d) hash %llu\n",
                        x, z, static_cast<unsigned long long>(WorldgenCheck::chunkHash(*ordinary, 128)));
            return 0;
        }
    return 91;
}
