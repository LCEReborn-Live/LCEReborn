#pragma once

#include "villager_home_runtime_check.hpp"
#include "game/core/SuperflatConfig.hpp"
#include "game/world/generation/VillageFeature.hpp"

namespace FlatVillageSpacingCheck
{
class Feature : public VillageFeature
{
public:
    Feature(SuperflatConfig* config, Level* world) : VillageFeature(config, 54) { level = world; }
};
}

inline int RunFlatVillageSpacingRegression()
{
    CGameNetworkManager::sInstance.Initialise();
    auto storage = boost::shared_ptr<MockedLevelStorage>(new MockedLevelStorage());
    auto* server = new MinecraftServer();
    gMinecraftServer = server;
    server->mSettings = new Settings();
    server->mLevels = arrayWithLength<ServerLevel*>(3, true);
    server->setPlayers(new PlayerList(server, nullptr));
    LevelSettings settings(1, GameType::SURVIVAL, false, false, false, LevelType::FLAT,
                           54, 3, 128, false, 0, 0, 0);
    auto* data = new LevelData(&settings, L"Flat village spacing test");
    data->setDifficulty(Difficulty::NORMAL);
    data->setSpawn(BlockPos(0, 4, 0));
    auto* world = new ServerLevel(server, storage, data, 0);
    world->postConstruct();
    world->mListeners.clear();
    static_cast<ServerChunkCache*>(world->getChunkSource())->create(0, 0);

    for (int distance : {0, 1, 8, 9, 16, 32, 255})
    {
        SuperflatConfig config;
        config.setOption(0x20, 1, static_cast<unsigned char>(distance));
        // Exercise persisted data too, without rewriting the player's config.
        SuperflatConfig reloaded;
        reloaded.fromBlob(config.toBlob());
        if (!reloaded.hasOption(0x20, 1) || reloaded.getOption(0x20, 1) != distance)
        {
            std::printf("FAIL: saved spacing %d reloaded as %d\n", distance, reloaded.getOption(0x20, 1));
            return 2;
        }
        SuperflatConfig reference;
        reference.setOption(0x20, 1, static_cast<unsigned char>(std::max(9, distance)));
        FlatVillageSpacingCheck::Feature feature(&reloaded, world), expected(&reference, world);
        for (int x = -20; x <= 20; ++x)
            for (int z = -20; z <= 20; ++z)
                if (feature.isFeatureChunk(x, z, true) != expected.isFeatureChunk(x, z, true)
                    || feature.isFeatureChunk(x, z, false) != expected.isFeatureChunk(x, z, false))
                    {
                        std::printf("FAIL: spacing %d at chunk %d,%d\n", distance, x, z);
                        return 1;
                    }
        if (reloaded.getOption(0x20, 1) != distance) return 2;
        std::printf("PASS: saved village spacing %d handles positive and negative chunks\n", distance);
    }
    std::puts("PASS: flat village spacing regression");
    return 0;
}
