#pragma once
#include "patrol_runtime_check.hpp"
#include "game/command/ChatCommands.hpp"
#include "game/command/ChatCommand.hpp"
#include "game/entity/mob/SynchedEntityData.hpp"
#include "game/network/ClientboundSetEntityDataPacket.hpp"
#include "game/core/ByteArrayInputStream.hpp"
#include "game/core/ByteArrayOutputStream.hpp"
#include "game/core/DataInputStream.hpp"
#include "game/core/DataOutputStream.hpp"
#include "game/client/render/PlayerRenderer.hpp"
#include "game/client/render/ModelPart.hpp"
#include "game/core/Minecraft.hpp"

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
    auto player = boost::shared_ptr<PatrolTestPlayer>(new PatrolTestPlayer(server, world));
    player->moveTo(8.5, 4, 8.5, 0, 0);
    player->mOnGround = true;
    player->mAbilities.mFlying = false;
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
            || model->mHead->mY != 10.0f) return 11;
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
    player->spectator = true;
    command->run(source, {L"sit"});
    if (player->isSeated()) return 9;
    source.player.reset();
    if (!command->run(source, {L"sit"})) return 10;
    std::puts("PASS: /sit toggles for ordinary players, replicates over metadata, and cancels on movement/sneak");
    return 0;
}
