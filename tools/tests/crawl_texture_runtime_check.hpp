#include "patrol_runtime_check.hpp"
#include "game/client/render/Textures.hpp"
#include "game/client/render/Renderer.hpp"
#include "game/world/block/TrapDoorBlock.hpp"
#include "game/world/block/BlockState.hpp"
#include "game/entity/mob/SynchedEntityData.hpp"
#include "game/network/ClientboundSetEntityDataPacket.hpp"

static int RunCrawlTextureRegression()
{
    std::setvbuf(stdout, NULL, _IONBF, 0);
    CGameNetworkManager::sInstance.Initialise();
    auto* server = new MinecraftServer();
    gMinecraftServer = server;
    server->mSettings = new Settings();
    server->mLevels = arrayWithLength<ServerLevel*>(3, true);
    server->setPlayers(new PlayerList(server, nullptr));
    const auto storage = boost::shared_ptr<MockedLevelStorage>(new MockedLevelStorage());
    LevelSettings settings(1, GameType::SURVIVAL, false, false, false, LevelType::FLAT,
        54, 3, 128, false, 0, 0, 0);
    auto* data = new LevelData(&settings, L"Crawl regression");
    data->setDifficulty(Difficulty::NORMAL);
    auto* world = new ServerLevel(server, storage, data, 0);
    world->postConstruct();
    server->mLevels[0] = world;
    world->mListeners.clear();
    static_cast<ServerChunkCache*>(world->getChunkSource())->create(0, 0);
    auto player = boost::shared_ptr<PatrolTestPlayer>(new PatrolTestPlayer(server, world));
    player->moveTo(8.5, 70, 8.5, 0, 0);
    player->mAbilities.mFlying = false;
    player->mOnGround = true;
    world->setBlock(BlockPos(8, 69, 8), Blocks::stone->defaultBlockState(), 0, false);
    const BlockPos ceiling(8, 71, 8);
    const auto* closed = Blocks::trapdoor->defaultBlockState()
        ->setValue(TrapDoorBlock::HALF, TrapDoorBlock::BOTTOM)->setValue(TrapDoorBlock::OPEN, false);
    world->setBlock(ceiling, closed, 0, false);
    player->updatePlayerSize();
    if (!player->needsCrawlPose() || !player->isSwimming() || player->mBbHeight != .6f
        || player->getEyeHeight() != .55f) return 1;
    for (int i = 0; i < 5; ++i) player->updatePlayerSize();
    if (!player->isSwimming() || player->mBbHeight != .6f) return 2;

    auto replica = boost::shared_ptr<PatrolTestPlayer>(new PatrolTestPlayer(server, world));
    ClientboundSetEntityDataPacket packet(player->getId(), EntityType::PLAYER, player->getEntityData(), true);
    replica->getEntityData()->assignValues(packet.getUnpackedData());
    if (!replica->isSwimming()) return 3;
    world->setBlock(ceiling, closed->setValue(TrapDoorBlock::OPEN, true), 0, false);
    player->updatePlayerSize();
    if (player->needsCrawlPose() || player->isSwimming() || player->mBbHeight != 1.8f) return 4;

    world->setBlock(ceiling, Blocks::stone->defaultBlockState(), 0, false);
    player->updatePlayerSize();
    if (!player->isSwimming()) return 5;
    player->moveTo(10.5, 70, 8.5, 0, 0);
    player->updatePlayerSize();
    if (player->isSwimming() || player->mBbHeight != 1.8f) return 6;
    player->moveTo(8.5, 70, 8.5, 0, 0);
    player->spectator = true;
    if (player->needsCrawlPose()) return 7;
    player->spectator = false;
    player->mAbilities.mFlying = true;
    if (player->needsCrawlPose()) return 8;
    player->mAbilities.mFlying = false;
    world->setBlock(BlockPos(8, 70, 8), Blocks::stone->defaultBlockState(), 0, false);
    if (player->needsCrawlPose()) return 9;
    std::puts("PASS: trapdoor and low ceiling crawl, camera height, replication, exit and excluded poses");

    world->setBlock(BlockPos(8, 70, 8), Blocks::water->defaultBlockState(), 0, false);
    world->setBlock(ceiling, Blocks::water->defaultBlockState(), 0, false);
    player->updateInWaterState();
    player->startSwimming();
    player->updatePlayerSize();
    if (!player->isInWater() || !player->isSwimming() || player->mBbHeight != .6f) return 11;
    world->setBlock(BlockPos(8, 70, 8), Blocks::air->defaultBlockState(), 0, false);
    world->setBlock(ceiling, Blocks::air->defaultBlockState(), 0, false);
    player->updateInWaterState();
    player->updatePlayerSize();
    if (player->isSwimming() || player->mBbHeight != 1.8f) return 12;
    std::puts("PASS: normal swimming stays active in water and exits on unobstructed land");

    auto* textures = Minecraft::GetInstance()->mTextures;
    for (const auto* name : {L"mob/villager/tu80/plains_unskilled", L"mob/villager/tu80/savanna_unskilled",
                            L"mob/villager/tu80/plains_farmer", L"mob/villager/tu80/savanna_farmer"})
    {
        textures->bind(textures->loadTexture(TN_UNINDEXED, name));
        if (gRenderer->TextureGetTextureLevels() != 1) return 10;
    }
    std::puts("PASS: TU80 villager skins retain full-resolution alpha without atlas-bleeding mip levels");
    std::puts("PASS: crawl and villager texture regression");
    return 0;
}
