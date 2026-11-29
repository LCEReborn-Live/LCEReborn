#pragma once

#include "worldgen_runtime_check.hpp"
#include "game/core/Pillager.hpp"
#include "game/core/Mirror.hpp"
#include "game/entity/mob/MobCategory.hpp"
#include "game/item/ItemInstance.hpp"
#include "game/world/block/BannerBlockEntity.hpp"
#include "game/world/block/ChestBlockEntity.hpp"
#include "game/world/generation/PillagerOutpostFeature.hpp"
#include "game/world/generation/StructurePlaceSettings.hpp"

namespace
{
class OutpostTestTerrain : public GenericOverworldLevelSource
{
public:
    void prepareHeights(int, int, ChunkPrimer* primer) override
    {
        for (int x = 0; x < 16; ++x)
            for (int z = 0; z < 16; ++z)
                primer->setState(x, 72, z, Blocks::stone->defaultBlockState());
    }
};
}

// Ground is 73 inside the tower and 70 at every possible entrance.
class OutpostSlopeTerrain : public GenericOverworldLevelSource
{
public:
    int height(int x, int z) const
    {
        return std::max(std::abs((x & 15) - 8), std::abs((z & 15) - 8)) <= 4 ? 73 : 70;
    }

    void prepareHeights(int cx, int cz, ChunkPrimer* primer) override
    {
        for (int x = 0; x < 16; ++x)
            for (int z = 0; z < 16; ++z)
                primer->setState(x, height(cx * 16 + x, cz * 16 + z), z, Blocks::stone->defaultBlockState());
    }
};

inline int RunOutpostSlopeRegression()
{
    CGameNetworkManager::sInstance.Initialise();
    auto* server = new MinecraftServer();
    gMinecraftServer = server;
    server->mSettings = new Settings();
    server->mLevels = arrayWithLength<ServerLevel*>(3, true);
    server->setPlayers(new PlayerList(server, nullptr));
    const long long seed = 51;
    auto* world = WorldgenCheck::createWorld(server, seed, 0);
    server->mLevels[0] = world;
    FixedBiomeSource plains(Biome::PLAINS, 0.f);
    world->testBiomes = &plains;
    // Use the real piece planner, clipping, and block placement with fixed terrain.
    OutpostSlopeTerrain terrain;
    PillagerOutpostFeature feature(&terrain, false);
    std::unique_ptr<BlockPos> nearest(feature.getNearestGeneratedFeature(world, BlockPos(0, 72, 0), false));
    if (!nearest) return 50;
    const ChunkPos center(*nearest);
    const BlockPos pivot(center.x * 16 + 8, 74, center.z * 16 + 8);
    feature.apply(world, center.x, center.z, nullptr);
    auto* cache = static_cast<ServerChunkCache*>(world->getChunkSource());
    for (int cx = center.x - 2; cx <= center.x + 2; ++cx)
        for (int cz = center.z - 2; cz <= center.z + 2; ++cz)
        {
            cache->create(cx, cz);
            for (int x = cx * 16; x < cx * 16 + 16; ++x)
                for (int z = cz * 16; z < cz * 16 + 16; ++z)
                    for (int y = 66; y <= 95; ++y)
                        world->setBlock(BlockPos(x, y, z), (y <= terrain.height(x, z) ? Blocks::stone : Blocks::air)
                            ->defaultBlockState(), Block::UPDATE_INVISIBLE, false);
        }
    Random random(seed);
    for (int cx = center.x - 2; cx <= center.x + 2; ++cx)
        for (int cz = center.z - 2; cz <= center.z + 2; ++cz)
        {
            ChunkPos chunk(cx, cz);
            feature.postProcess(world, random, &chunk);
        }
    if (!feature.getStructureAt(pivot)) return 51;
    const auto solid = [&](const BlockPos& pos) { return world->getBlockState(pos)->getMaterial()->blocksMotion(); };
    for (const BlockPos& dir : {BlockPos(1,0,0), BlockPos(-1,0,0), BlockPos(0,0,1), BlockPos(0,0,-1)})
    {
        const auto floor = pivot.offset(dir.x * 5, 0, dir.z * 5);
        if (!solid(floor) || solid(floor.above()) || solid(floor.above(2))) continue;
        int last = floor.y;
        for (int distance = 6; distance <= 9; ++distance)
        {
            const auto column = pivot.offset(dir.x * distance, 0, dir.z * distance);
            int ground = column.y;
            while (ground > 65 && !solid(BlockPos(column.x, ground, column.z))) --ground;
            if (std::abs(last - ground) > 1 || solid(BlockPos(column.x, ground + 2, column.z)))
            {
                std::printf("FAIL: seed %lld entry at (%d,%d,%d) has a %d-block step\n",
                            seed, floor.x, floor.y, floor.z, std::abs(last - ground));
                return 52;
            }
            last = ground;
        }
        std::printf("PASS: seed %lld entry at (%d,%d,%d) is reachable across heights 70 and 73\n",
                    seed, floor.x, floor.y, floor.z);
        return 0;
    }
    return 53;
}

inline int RunOutpostPadRegression()
{
    CGameNetworkManager::sInstance.Initialise();
    auto* server = new MinecraftServer();
    gMinecraftServer = server;
    server->mSettings = new Settings();
    server->mLevels = arrayWithLength<ServerLevel*>(3, true);
    server->setPlayers(new PlayerList(server, nullptr));
    FixedBiomeSource plains(Biome::PLAINS, 0.f);
    class Plot : public GenericOverworldLevelSource
    {
    public:
        int relief = 1;
        bool wet = false;
        int height(int x, int z) const { return 72 + (((x + z) & 1) ? relief : 0); }
        void prepareHeights(int cx, int cz, ChunkPrimer* primer) override
        {
            for (int x = 0; x < 16; ++x)
                for (int z = 0; z < 16; ++z)
                {
                    const int y = height(cx * 16 + x, cz * 16 + z);
                    primer->setState(x, y, z, Blocks::stone->defaultBlockState());
                    if (wet) primer->setState(x, y + 1, z, Blocks::water->defaultBlockState());
                }
        }
    } terrain;

    int tents = 0, cages = 0;
    std::vector<std::uint64_t> firstOrder;
    const int seed = 1;
    for (const int direction : {1, -1})
    {
        auto* world = WorldgenCheck::createWorld(server, seed, 0);
        server->mLevels[0] = world;
        world->testBiomes = &plains;
        PillagerOutpostFeature feature(&terrain, false);
        std::unique_ptr<BlockPos> nearest(feature.getNearestGeneratedFeature(world, BlockPos(0, 74, 0), false));
        if (!nearest) return 54;
        const ChunkPos center(*nearest);
        feature.apply(world, center.x, center.z, nullptr);
        const BlockPos pivot(center.x * 16 + 8, 74, center.z * 16 + 8);
        auto* start = feature.getStructureAt(pivot);
        if (!start) return 55;
        auto* cache = static_cast<ServerChunkCache*>(world->getChunkSource());
        for (int cx = center.x - 3; cx <= center.x + 3; ++cx)
            for (int cz = center.z - 3; cz <= center.z + 3; ++cz)
            {
                cache->create(cx, cz);
                for (int x = cx * 16; x < cx * 16 + 16; ++x)
                    for (int z = cz * 16; z < cz * 16 + 16; ++z)
                        for (int y = 71; y <= 82; ++y)
                            world->setBlock(BlockPos(x, y, z), (y <= terrain.height(x,z) ? Blocks::stone : Blocks::air)
                                ->defaultBlockState(), Block::UPDATE_INVISIBLE, false);
            }
        Random random(seed);
        ChunkPos central(center.x, center.z);
        if (!feature.postProcess(world, random, &central)) return 56;
        world->setBlock(pivot, Blocks::air->defaultBlockState(), 0, false);
        const auto mobCount = world->mEntities.size();
        // Continue the partly processed structure using the deserialized plan.
        PillagerOutpostFeature restored(&terrain, false);
        if (!restored.isPatrolArea(world, pivot) || restored.postProcess(world, random, &central)
            || world->getBlock(pivot) != Blocks::air || world->mEntities.size() != mobCount)
            return 57;
        for (int dx = -3; dx <= 3; ++dx)
            for (int dz = -3; dz <= 3; ++dz)
            {
                ChunkPos chunk(center.x + direction * dx, center.z + direction * dz);
                restored.postProcess(world, random, &chunk);
            }
        std::vector<std::uint64_t> hashes;
        for (int cx = center.x - 3; cx <= center.x + 3; ++cx)
            for (int cz = center.z - 3; cz <= center.z + 3; ++cz)
                hashes.push_back(WorldgenCheck::chunkHash(*world->getChunk(cx, cz), 128));
        if (direction == 1)
            firstOrder = std::move(hashes);
        else if (firstOrder != hashes)
            return 62;
        auto* loaded = restored.getStructureAt(pivot);
        if (!loaded || loaded->getBoundingBox()->x0 != start->getBoundingBox()->x0) return 58;
        for (auto* piece : *start->getPieces())
        {
            ByteArrayOutputStream stored;
            DataOutputStream out(&stored);
            piece->addAdditionalSaveData(&out);
            ByteArrayInputStream data(stored.toByteArray());
            DataInputStream in(&data);
            const auto name = in.readUTF();
            const auto origin = in.readBlockPos();
            const auto rotation = Rotation::VALUES[in.readUnsignedByte()];
            const bool tent = name == L"feature_tent1" || name == L"feature_tent2";
            const bool cage = name == L"feature_cage1" || name == L"feature_cage2";
            if (!tent && !cage) continue;
            // Interior as well as the posts must be supported. On this
            // checkerboard fixture the former isolated supports leave holes.
            for (int x = (tent ? 1 : 2); x <= (tent ? 4 : 5); ++x)
                for (int z = (tent ? 1 : 2); z <= 5; ++z)
                {
                    const auto pos = StructureTemplate::transform(BlockPos(x, -1, z), Mirror::NONE, rotation).offset(origin);
                    if (!world->getBlockState(pos)->getMaterial()->blocksMotion())
                    {
                        std::printf("FAIL: %ls seed %d has a hole at (%d,%d,%d)\n", name.c_str(), seed, pos.x, pos.y, pos.z);
                        return 59;
                    }
                }
            if (tent) ++tents;
            else ++cages;
            std::printf("Pad %ls seed %d at (%d,%d,%d)\n", name.c_str(), seed, origin.x, origin.y, origin.z);
        }
    }
    if (!tents || !cages) return 60;
    for (const bool wet : {true, false})
    {
        auto* world = WorldgenCheck::createWorld(server, 51, 0);
        server->mLevels[0] = world;
        world->testBiomes = &plains;
        terrain.wet = wet;
        terrain.relief = wet ? 1 : 8;
        PillagerOutpostFeature feature(&terrain, false);
        std::unique_ptr<BlockPos> nearest(feature.getNearestGeneratedFeature(world, BlockPos(0, 74, 0), false));
        if (nearest) return 61;
    }
    std::puts("PASS: connected tent and cage pads on one-block relief, partial reload, both chunk orders, wet/steep site rejection");
    return 0;
}

inline int RunPillagerOutpostRegression()
{
    CGameNetworkManager::sInstance.Initialise();
    auto* server = new MinecraftServer();
    gMinecraftServer = server;
    server->mSettings = new Settings();
    server->mLevels = arrayWithLength<ServerLevel*>(3, true);
    server->setPlayers(new PlayerList(server, nullptr));

    OutpostTestTerrain terrain;
    FixedBiomeSource plains(Biome::PLAINS, 0.0f);
    bool checkedCage = false;
    for (int seed = 1; seed <= 12 && !checkedCage; ++seed)
    {
        auto* world = WorldgenCheck::createWorld(server, seed, 0);
        server->mLevels[0] = world;
        world->testBiomes = &plains;
        auto* manager = world->getLevelStorage()->getStructureManager();
        for (const auto* name : {L"base_plate", L"feature_plate", L"watchtower", L"watchtower_overgrown",
                                 L"feature_cage1", L"feature_cage2", L"feature_logs", L"feature_targets",
                                 L"feature_tent1", L"feature_tent2"})
        {
            const auto* original = manager->getNamed(std::wstring(L"LocalVillage/pillager_outpost/") + name);
            if (!original || original->getSize().x <= 0)
            {
                std::printf("FAIL: imported template %ls\n", name);
                return 10;
            }
        }
        const auto* fallback = manager->getNamed(L"Structures\\pillageroutpost\\watchtower");
        StructurePlaceSettings markerSettings;
        if (!fallback || fallback->getMarkers(BlockPos(), &markerSettings).empty())
            return 11;

        PillagerOutpostFeature feature(&terrain, false);
        std::unique_ptr<BlockPos> nearest(feature.getNearestGeneratedFeature(world, BlockPos(0, 72, 0), false));
        if (!nearest)
            return 12;
        const ChunkPos center(*nearest);
        if (feature.isFeatureChunk(center.x, center.z, true) || feature.isPatrolArea(world, *nearest))
            return 13;
        feature.apply(world, center.x, center.z, nullptr);
        if (!feature.isNearPiece(world, BlockPos(nearest->x, 200, nearest->z), 8)
            || feature.isNearPiece(world, BlockPos(400, 200, 400), 8))
            return 32;

        auto* cache = static_cast<ServerChunkCache*>(world->getChunkSource());
        for (int x = center.x - 2; x <= center.x + 2; ++x)
            for (int z = center.z - 2; z <= center.z + 2; ++z)
                cache->create(x, z);
        Random random(seed);
        ChunkPos towerChunk(center.x, center.z);
        if (!feature.postProcess(world, random, &towerChunk))
            return 14;

        for (int x = center.x + 2; x >= center.x - 2; --x)
            for (int z = center.z + 2; z >= center.z - 2; --z)
                if (x != center.x || z != center.z)
                {
                    ChunkPos chunk(x, z);
                    feature.postProcess(world, random, &chunk);
                }

        const BlockPos patrol(nearest->x, 74, nearest->z);
        if (!feature.isPatrolArea(world, patrol) || feature.isPatrolArea(world, patrol.offset(48, 0, 0)))
            return 15;
        auto* start = feature.getStructureAt(patrol);
        if (!start || start->getPieces()->size() < 3)
            return 16;

        int captains = 0, pillagers = 0, golems = 0, banners = 0, chests = 0;
        std::vector<boost::shared_ptr<BannerBlockEntity>> wallBanners;
        for (const auto& entity : world->mEntities)
        {
            if (auto* pillager = dynamic_cast<Pillager*>(entity.get()))
            {
                ++pillagers;
                captains += pillager->isCaptain();
            }
            golems += entity->GetType() == EntityType::VILLAGER_GOLEM;
        }
        const auto* tower = start->getPieces()->front()->getBoundingBox();
        for (int x = tower->x0; x <= tower->x1; ++x)
            for (int y = tower->y0; y <= tower->y1; ++y)
                for (int z = tower->z0; z <= tower->z1; ++z)
                {
                    const BlockPos pos(x, y, z);
                    auto* block = world->getBlock(pos);
                    if (block == Blocks::structure_block || block == Blocks::structure_void)
                        return 17;
                    if (block == Blocks::wall_banner)
                    {
                        auto banner = boost::dynamic_pointer_cast<BannerBlockEntity>(world->getBlockEntity(pos));
                        if (!banner || !banner->isIllagerBanner())
                            return 28;
                        wallBanners.push_back(banner);
                        ++banners;
                    }
                    if (auto chest = boost::dynamic_pointer_cast<ChestBlockEntity>(world->getBlockEntity(pos)))
                    {
                        CompoundTag nbt;
                        chest->save(&nbt);
                        if (nbt.getString(L"LootTable") != BuiltInLootTables::PILLAGER_OUTPOST.toString()
                            || nbt.getLong(L"LootTableSeed") == 0)
                            return 18;
                        int filled = 0;
                        for (unsigned int slot = 0; slot < chest->getContainerSize(); ++slot)
                            filled += !chest->getItem(slot)->isEmpty();
                        if (filled < 2)
                            return 25;
                        ++chests;
                    }
                }
        std::printf("Outpost seed %d: %zu pieces, %d pillagers (%d captain), %d golems, %d banners, %d chest\n",
                    seed, start->getPieces()->size(), pillagers, captains, golems, banners, chests);
        if (pillagers != 3 || captains != 2 || chests != 1 || banners < 7)
            return 19;

        PillagerOutpostFeature restored(&terrain, false);
        if (!restored.isPatrolArea(world, patrol) || restored.postProcess(world, random, &towerChunk))
            return 20;
        const auto* list = restored.getEnemies();
        if (list->size() != 1 || list->front()->mEntityBaseClass != EntityType::PILLAGER
            || list->front()->mMaxCount != 1)
            return 21;
        const auto* original = manager->getNamed(L"LocalVillage/pillager_outpost/watchtower");
        const auto originalFlag = std::find_if(original->getBlocks().begin(), original->getBlocks().end(),
            [](const auto* entry) { return entry->mState->getBlock() == Blocks::wall_banner && entry->mNbt; });
        if (originalFlag == original->getBlocks().end())
            return 29;
        for (size_t index = 0; index < 2; ++index)
        {
            const auto& banner = wallBanners[index];
            std::unique_ptr<CompoundTag> legacy((*originalFlag)->mNbt->copy());
            const auto& pos = banner->getBlockPos();
            legacy->putInt(L"x", pos.x);
            legacy->putInt(L"y", pos.y);
            legacy->putInt(L"z", pos.z);
            banner->load(legacy.get());
            if (banner->isIllagerBanner())
                return 30;
        }
        wallBanners[1]->setCustomName(L"Placed by a player", L"", false, true);
        for (size_t index = 0; index < 2; ++index)
        {
            const auto pos = wallBanners[index]->getBlockPos();
            const ChunkPos location(pos);
            ByteArrayOutputStream bytes;
            DataOutputStream output(&bytes);
            OldChunkStorage::save(world->getChunk(location.x, location.z), world, &output);
            const auto data = bytes.toByteArray();
            ByteArrayInputStream buffer(data);
            DataInputStream input(&buffer);
            std::unique_ptr<DataFixerUpper> fixer(DataFixers::createFixerUpper());
            std::unique_ptr<LevelChunk> reloaded(OldChunkStorage::load(world, &input, fixer.get(), nullptr));
            if (!reloaded)
                return 31;
            auto banner = boost::dynamic_pointer_cast<BannerBlockEntity>(
                reloaded->getBlockEntity(pos, LevelChunk::NO_CREATE));
            if (!banner || banner->isIllagerBanner())
                return 31;
            restored.updateLoadedBanners(world, *reloaded);
            if (banner->isIllagerBanner() != (index == 0))
            {
                std::printf("FAIL: reloaded banner %zu at %d, %d, %d\n", index, pos.x, pos.y, pos.z);
                return 31;
            }
        }
        std::puts("PASS: tower banners use the captain pattern and old template banners are updated on load");
        checkedCage = golems > 0;
    }
    if (!checkedCage)
        return 22;
    bool generated = false;
    for (int seed = 1; seed <= 12 && !generated; ++seed)
    {
        auto* world = WorldgenCheck::createWorld(server, seed, 0, true);
        server->mLevels[0] = world;
        std::unique_ptr<BlockPos> location(world->findNearestMapFeature(LargeFeature::PILLAGER_OUTPOST,
                                                                       BlockPos(0, 72, 0), true));
        if (!location)
            continue;
        const ChunkPos origin(*location);
        auto* cache = static_cast<ServerChunkCache*>(world->getChunkSource());
        for (int x = origin.x - 2; x <= origin.x + 2; ++x)
            for (int z = origin.z - 2; z <= origin.z + 2; ++z)
                cache->create(x, z);
        for (const auto& entity : world->mEntities)
        {
            auto* captain = dynamic_cast<Pillager*>(entity.get());
            if (captain && captain->isCaptain())
            {
                const BlockPos pos(captain);
                const auto* spawns = cache->getMobsAt(MobCategory::MONSTER, pos);
                if (!cache->isPosInFeature(world, LargeFeature::PILLAGER_OUTPOST, pos)
                    || spawns->size() != 1 || spawns->front()->mEntityBaseClass != EntityType::PILLAGER)
                    return 23;
                const auto spawn = pos.offset(10, 0, 0);
                auto probe = boost::static_pointer_cast<Pillager>(EntityIO::newEntity(EntityType::PILLAGER, world));
                probe->moveTo(spawn.x + 0.5, spawn.y, spawn.z + 0.5, 0.0f, 0.0f);
                probe->getRandom()->setSeed(31);
                bool allowed = false;
                for (int attempt = 0; attempt < 256 && !allowed; ++attempt)
                    allowed = probe->checkSpawnRules();
                if (!allowed || !world->addEntity(probe) || probe->getMaxSpawnClusterSize() != 1)
                    return 26;
                auto extra = boost::static_pointer_cast<Pillager>(EntityIO::newEntity(EntityType::PILLAGER, world));
                extra->moveTo(spawn.x + 0.5, spawn.y, spawn.z + 0.5, 0.0f, 0.0f);
                extra->getRandom()->setSeed(31);
                for (int attempt = 0; attempt < 256; ++attempt)
                    if (extra->checkSpawnRules())
                        return 27;
                std::puts("PASS: outpost refills one guard at a time and stops at four nearby pillagers");
                generated = true;
                break;
            }
        }
        if (generated)
            std::printf("PASS: ordinary overworld seed %d generated an outpost near %d, %d\n",
                        seed, location->x, location->z);
    }
    if (!generated)
        return 24;
    std::puts("PASS: imported outpost templates, tower, captain, cage golem, loot and save round-trip");
    return 0;
}
