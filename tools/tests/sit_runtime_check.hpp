#pragma once
#include "patrol_runtime_check.hpp"
#include "game/command/ChatCommands.hpp"
#include "game/command/ChatCommand.hpp"
#include "game/entity/mob/SynchedEntityData.hpp"
#include "game/network/ClientboundSetEntityDataPacket.hpp"
#include "game/core/ByteArrayInputStream.hpp"
#include "game/core/ByteArrayOutputStream.hpp"
#include "game/core/Boat.hpp"
#include "game/core/DataInputStream.hpp"
#include "game/core/DataOutputStream.hpp"
#include "game/client/render/PlayerRenderer.hpp"
#include "game/client/render/ModelDefinition.hpp"
#include "game/client/render/ModelPart.hpp"
#include "game/core/Minecraft.hpp"

namespace
{
class SitTestPlayer : public PatrolTestPlayer
{
public:
    using PatrolTestPlayer::PatrolTestPlayer;
    // The fixture has no active game session to record jump statistics into.
    GameMode* GetGameMode() override { return nullptr; }
};
}

inline int RunSitRegression()
{
    CGameNetworkManager::sInstance.Initialise();
    auto* server = new MinecraftServer();
    gMinecraftServer = server;
    server->mSettings = new Settings();
    server->mLevels = arrayWithLength<ServerLevel*>(3, true);
    server->setPlayers(new PlayerList(server, nullptr));
    const auto storage = boost::shared_ptr<MockedLevelStorage>(new MockedLevelStorage());
    LevelSettings settings(1, GameType::SURVIVAL, false, false, false, LevelType::FLAT,
        54, 3, 128, false, 0, 0, 0);
    auto* data = new LevelData(&settings, L"Sit regression");
    data->setDifficulty(Difficulty::NORMAL);
    auto* world = new ServerLevel(server, storage, data, 0);
    world->postConstruct();
    server->mLevels[0] = world;
    world->mListeners.clear();
    static_cast<ServerChunkCache*>(world->getChunkSource())->create(0, 0);
    auto player = boost::shared_ptr<SitTestPlayer>(new SitTestPlayer(server, world));
    player->moveTo(8.5, 4, 8.5, 0, 0);
    player->mOnGround = true;
    player->mAbilities.mFlying = false;
    player->startSwimming();
    if (player->canSit()) return 19;
    player->stopSwimming();
    CommandSource source = {};
    source.player = player;
    source.entity = player;
    source.level = world;
    auto* command = ChatCommands::Find(L"sit");
    if (!command || !command->canUse(ChatCommand::ePermission_Everyone)) return 1;
    if (!command->run(source, {L"sit"}) || !player->isSeated() || player->getEyeHeight() != 1.0f) return 2;
    for (bool slim : {false, true})
    {
        PlayerRenderer renderer(Minecraft::GetInstance()->getEntityRenderDispatcher(), slim, true);
        renderer.setModelProperties(player, 0);
        auto* model = static_cast<PlayerModel*>(renderer.getModel());
        model->setupAnim(0, 0, 0, 0, 0, 0.0625f, player, _SkinAdjustments());
        if (!model->mSitting || std::abs(model->mLeftLeg->mXRot + 1.5707964f) > .001f
            || model->mHead->mY != 10.0f || model->mBody->mY != 10.0f
            || model->mLeftArm->mY != 12.0f || model->mRightArm->mY != 12.0f) return 11;

        HumanoidModel armor(ModelDefinition(), 0.5f, true);
        armor.copyPropertiesFrom(model);
        armor.setupAnim(0, 0, 0, 0, 0, 0.0625f, player, _SkinAdjustments());
        if (!armor.mSitting || armor.mBody->mY != model->mBody->mY
            || armor.mLeftLeg->mY != model->mLeftLeg->mY) return 12;

        player->setSeated(false);
        renderer.setModelProperties(player, 0);
        model->setupAnim(0, 0, 0, 0, 0, 0.0625f, player, _SkinAdjustments());
        if (model->mSitting || model->mBody->mY != 0.0f || model->mHead->mY != 0.0f) return 13;
        player->setSeated(true);
    }
    if (command->run(source, {L"sit", L"anotherPlayer"}) || !player->isSeated()) return 3;
    auto replica = boost::shared_ptr<PatrolTestPlayer>(new PatrolTestPlayer(server, world));
    for (bool seated : {true, false})
    {
        player->setSeated(seated);
        ClientboundSetEntityDataPacket packet(player->getId(), EntityType::PLAYER, player->getEntityData(), true);
        ByteArrayOutputStream bytes;
        DataOutputStream output(&bytes);
        packet.write(&output);
        ByteArrayInputStream buffer(bytes.toByteArray());
        DataInputStream input(&buffer);
        ClientboundSetEntityDataPacket received;
        received.read(&input);
        replica->getEntityData()->assignValues(received.getUnpackedData());
        if (replica->isSeated() != seated) return 4;
    }
    command->run(source, {L"sit"});
    command->run(source, {L"sit"});
    if (player->isSeated()) return 5;
    command->run(source, {L"sit"});
    player->moveTo(9, 4, 8.5, 0, 0);
    player->updateSeatedPose();
    if (player->isSeated()) return 6;
    player->mOnGround = false;
    command->run(source, {L"sit"});
    if (player->isSeated()) return 7;
    player->mOnGround = true;
    command->run(source, {L"sit"});
    player->setSneaking(true);
    player->updateSeatedPose();
    if (player->isSeated()) return 8;
    player->setSneaking(false);
    command->run(source, {L"sit"});
    if (!player->isSeated()) return 14;
    player->jumpFromGround();
    if (player->isSeated()) return 15;
    command->run(source, {L"sit"});
    if (!player->isSeated()) return 16;
    player->mAbilities.mFlying = true;
    player->updateSeatedPose();
    if (player->isSeated() || player->canSit()) return 17;
    player->mAbilities.mFlying = false;

    const BlockPos ceiling(9, 5, 8);
    world->setBlock(ceiling, Blocks::stone->defaultBlockState(), Block::UPDATE_CLIENTS, false);
    if (!player->needsCrawlPose() || player->canSit()) return 18;
    world->setBlock(ceiling, Blocks::air->defaultBlockState(), Block::UPDATE_CLIENTS, false);

    command->run(source, {L"sit"});
    if (!player->isSeated()) return 20;
    auto boat = boost::shared_ptr<Boat>(new Boat(world, 9, 4, 8.5));
    if (!player->Entity::startRiding(boat, true)) return 21;
    player->updateSeatedPose();
    if (player->isSeated() || player->canSit()) return 22;
    player->Entity::stopRiding();
    player->setHealth(0);
    if (player->canSit()) return 23;
    player->setHealth(player->getMaxHealth());

    player->spectator = true;
    command->run(source, {L"sit"});
    if (player->isSeated()) return 9;
    source.player.reset();
    if (!command->run(source, {L"sit"})) return 10;
    std::puts("PASS: /sit replicates, aligns slim/wide models and armor, restores standing, and handles movement, sneak, jump, flight, crawling, mounting and death");
    return 0;
}
