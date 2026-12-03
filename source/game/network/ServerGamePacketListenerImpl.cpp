#include "game/network/ClientboundContainerSetSlotPacket.hpp"
#include "game/network/ServerGamePacketListenerImpl.hpp"
#include "game/ui/TwoInputMenu.hpp"
#include "game/item/ShieldItem.hpp"
#include "game/core/DamageSource.hpp"
#include "game/core/EntityType.hpp"
#include "game/core/GameRules.hpp"
#include <algorithm>
#include <cmath>
#include "net/NetLog.hpp"
#include <cstdlib>
#include "game/core/System.hpp"
#include "game/core/NbtIo.hpp"
#include "game/core/Socket.hpp"
#include "game/item/Inventory.hpp"
#include "game/server/ServerPlayer.hpp"
#include "game/entity/mob/Entity.hpp"
#include "game/entity/mob/ItemEntity.hpp"
#include "game/util/Vec3.hpp"
#include "game/network/ServerboundPlayerInputPacket.hpp"
#include "game/network/ServerboundMoveVehiclePacket.hpp"
#include "game/network/ServerboundAcceptTeleportationPacket.hpp"
#include "game/network/ServerboundSwingPacket.hpp"
#include "game/network/ServerboundUseItemPacket.hpp"
#include "game/network/ServerboundSetCarriedItemPacket.hpp"
#include "game/network/ServerboundContainerClosePacket.hpp"
#include "game/network/ClientboundPlayerPositionPacket.hpp"
#include "game/network/ClientboundRespawnPacket.hpp"
#include "game/network/ClientboundBlockUpdatePacket.hpp"
#include "game/network/ClientboundMoveVehiclePacket.hpp"
#include "game/network/ClientboundContainerAckPacket.hpp"
#include "game/network/ClientboundChatPacket.hpp"
#include "game/network/ServerboundChatPacket.hpp"
#include "game/network/CGameNetworkManager.hpp"
#include "game/network/INetworkPlayer.hpp"
#include "game/network/Packet.hpp"
#include "game/network/PlayerInfoPacket.hpp"
#include "game/network/DebugOptionsPacket.hpp"
#include "game/network/KickPlayerPacket.hpp"
#include "game/network/PlayerReadyPacket.hpp"
#include "game/network/ServerboundKeepAlivePacket.hpp"
#include "game/network/ServerboundVoicePacket.hpp"
#include "game/network/ClientboundVoicePacket.hpp"
#if LCE_PLATFORM_PC
#include "net/NetworkPlayerLan.hpp"
#endif
#include "net/NetworkPlayerLan.hpp"
#include "game/network/ServerboundPaddleBoatPacket.hpp"
#include "game/network/ServerboundPlayerAbilitiesPacket.hpp"
#include "game/network/ServerboundSetCarriedItemPacket.hpp"
#include "game/server/MinecraftServer.hpp"
#include "game/server/LeaderboardSavedData.hpp"
#include "game/core/ByteArrayOutputStream.hpp"
#include "game/core/DataOutputStream.hpp"
#include "game/network/ClientboundCustomPayloadPacket.hpp"
#include "game/server/ServerPlayerGameMode.hpp"
#include "game/world/generation/PlayerList.hpp"
#include "game/core/MasterGameMode.hpp"
#include "game/entity/mob/MoverType.hpp"
#include "game/util/AABB.hpp"
#include "game/entity/mob/MobEffects.hpp"
#include "game/core/Boat.hpp"
#include "game/core/ByteArrayInputStream.hpp"
#include "game/core/CConsoleMinecraftApp.hpp"
#include "game/core/CMinecraftApp.hpp"
#include "game/core/DataInputStream.hpp"
#include "game/world/block/LecternBlock.hpp"
#include "game/core/DLCSkinFile.hpp"
#include "game/core/Minecraft.hpp"
#include "game/world/generation/MultiplayerLocalPlayer.hpp"
#include "game/core/Voteable.hpp"
#include "game/core/Voteables.hpp"
#include "game/core/EquipmentSlot.hpp"
#include "game/core/GameMode.hpp"
#include "game/core/GenericStats.hpp"
#include "game/core/Merchant.hpp"
#include "game/core/Slot.hpp"
#include "game/command/CommandDispatcher.hpp"
#include "game/command/ChatCommands.hpp"
#include "game/command/CommandSender.hpp"
#include "game/entity/mob/AbstractHorse.hpp"
#include "game/entity/mob/Horse.hpp"
#include "game/item/ElytraItem.hpp"
#include "game/item/ItemInstance.hpp"
#include "game/item/Item.hpp"
#include "game/item/Items.hpp"
#include "game/item/MerchantRecipe.hpp"
#include "game/item/MerchantRecipeList.hpp"
#include "game/item/WritableBookItem.hpp"
#include "game/data/ListTag.hpp"
#include "game/data/StringTag.hpp"
#include "game/item/WrittenBookItem.hpp"
#include "game/minigame/MiniGameDef.hpp"
#include "game/world/LevelGenerationOptions.hpp"
#include "game/world/LevelRules.hpp"
#include "game/world/LevelRuleset.hpp"
#include "game/core/DLCPack.hpp"
#include "game/network/ClientboundSoundPacket.hpp"
#include "game/network/GameCommandPacket.hpp"
#include "game/network/GameModePacket.hpp"
#include "game/network/CraftItemPacket.hpp"
#include "game/network/VotePacket.hpp"
#include "game/network/ServerboundContainerButtonClickPacket.hpp"
#include "game/network/ServerboundContainerClickPacket.hpp"
#include "game/network/ServerboundContainerAckPacket.hpp"
#include "game/network/ServerboundClientCommandPacket.hpp"
#include "game/network/ServerboundCustomPayloadPacket.hpp"
#include "game/network/ServerboundInteractPacket.hpp"
#include "game/network/ServerboundPlayerCommandPacket.hpp"
#include "game/network/ServerboundSetCreativeModeSlotPacket.hpp"
#include "game/network/ServerboundPlayerActionPacket.hpp"
#include "game/network/ServerboundMovePlayerPacket.hpp"
#include "game/network/ServerboundUseItemOnPacket.hpp"
#include "game/network/ServerboundSignUpdatePacket.hpp"
#include "game/network/ServerboundTeleportToEntityPacket.hpp"
#include "game/network/ServerConnection.hpp"
#include "game/network/TexturePacket.hpp"
#include "game/network/TextureAndGeometryPacket.hpp"
#include "game/network/TextureChangePacket.hpp"
#include "game/network/TextureAndGeometryChangePacket.hpp"
#include "game/network/TradeItemPacket.hpp"
#include "game/network/ServerSettingsChangedPacket.hpp"
#include "game/ui/AbstractContainerMenu.hpp"
#include "game/ui/AnvilMenu.hpp"
#include "game/ui/BeaconMenu.hpp"
#include "game/ui/InventoryMenu.hpp"
#include "game/item/Recipes.hpp"
#include "game/ui/CraftingMenu.hpp"
#include "game/ui/FireworksMenu.hpp"
#include "game/ui/MerchantMenu.hpp"
#include "game/world/Level.hpp"
#include "game/world/LevelData.hpp"
#include "game/command/DefaultGameModeCommand.hpp"
#include "game/core/GameType.hpp"
#include "game/world/block/Blocks.hpp"
#include "game/world/block/Material.hpp"
#include "game/world/DimensionType.hpp"
#include "game/world/Dimension.hpp"
#include "game/world/block/BlockItem.hpp"
#include "game/world/block/SignBlockEntity.hpp"
#include "game/world/WorldBorder.hpp"
#include "game/server/ServerLevel.hpp"
#include "game/core/Mth.hpp"
#include "game/core/VideoSettings.hpp"
#include "game/world/chunk/PlayerChunkMap.hpp"

ServerGamePacketListenerImpl::ServerGamePacketListenerImpl(MinecraftServer* server, Connection* connection,
                                                           boost::shared_ptr<ServerPlayer> player)
    : mConnection(connection),
      mDisconnected(false),
      mPlayerUID(0),
      mOldPlayerUID(0),
      mServer(server),
      mTickCount(0),
      mKeepAliveId(0),
      mKeepAliveTime(0),
      mVoiceLastRefill(0),
      mVoiceLastWarning(0),
      mVoicePacketTokens(0),
      mVoiceByteTokens(0),
      mKeepAlivePending(0),
      mChatSpamTickCount(0),
      mDropSpamTickCount(0),
      mSentCommandPermission(-1),
      mPacksOffered(false),
      mFirstGoodX(0.0),
      mFirstGoodY(0.0),
      mFirstGoodZ(0.0),
      mLastGoodX(0.0),
      mLastGoodY(0.0),
      mLastGoodZ(0.0),
      mVehicleFirstGoodX(0.0),
      mVehicleFirstGoodY(0.0),
      mVehicleFirstGoodZ(0.0),
      mVehicleLastGoodX(0.0),
      mVehicleLastGoodY(0.0),
      mVehicleLastGoodZ(0.0),
      mPendingTeleportPosition(NULL),
      mTeleportId(0),
      mTeleportTime(0),
      mClientIsFloating(false),
      mAboveGroundTickCount(0),
      mClientVehicleIsFloating(false),
      mAboveGroundVehicleTickCount(0),
      mReceivedMovePacketCount(0),
      mKnownMovePacketCount(0),
      mRequestedViewDistance(VideoSettings::RENDER_DISTANCE_DEFAULT),
      mWideCoordinates(false)
{
    connection->setListener(this);
    mPlayer = player;
    InitializeCriticalSection(&mDisconnectMutex);
    mConnectionClosed = false;
    mFriendsOnly = false;
    mUseAltLeaveMessage = false;
    mPlayerUID = PlayerUID(0);
    mOldPlayerUID = PlayerUID(0);
    setShowOnMaps(gApp.GetGameHostOption(eGameHostOption_Gamertags) != 0);
}

ServerGamePacketListenerImpl::~ServerGamePacketListenerImpl()
{
    delete mPendingTeleportPosition;
    delete mConnection;
    DeleteCriticalSection(&mDisconnectMutex);
}

void ServerGamePacketListenerImpl::send(boost::shared_ptr<Packet> packet)
{
    if (mConnection->m_socket != 0
        && (mServer->getPlayers()->canReceiveAllPackets(mPlayer) || Packet::canSendToAnyClient(packet)))
        mConnection->send(packet);
}

INetworkPlayer* ServerGamePacketListenerImpl::getNetworkPlayer()
{
    if (mConnection != 0 && mConnection->m_socket != 0)
        return mConnection->m_socket->getPlayer();
    return 0;
}

void ServerGamePacketListenerImpl::info(const std::wstring& message)
{
}

void ServerGamePacketListenerImpl::warn(const std::wstring& message)
{
}

std::wstring ServerGamePacketListenerImpl::getConsoleName()
{
    return mPlayer->getName();
}

void ServerGamePacketListenerImpl::kick()
{
    mUseAltLeaveMessage = true;
    disconnect(DisconnectPacket::eDisconnectReason_Kicked);
}

void ServerGamePacketListenerImpl::disconnect(DisconnectPacket::eDisconnectReason reason)
{
    EnterCriticalSection(&mDisconnectMutex);
    if (!mDisconnected)
    {
        mPlayer->disconnect();
        mServer->getPlayers()->removePlayerFromReceiving(mPlayer, true, 0);
        send(boost::shared_ptr<Packet>(new DisconnectPacket(reason)));
        mConnection->sendAndQuit();
        ClientboundChatPacket::EChatPacketMessage message = mUseAltLeaveMessage
                                                                ? ClientboundChatPacket::eChatPacketMessage_PlayerKicked
                                                                : ClientboundChatPacket::eChatPacketMessage_PlayerLeft;
        mServer->getPlayers()->broadcastAll(
            boost::shared_ptr<Packet>(new ClientboundChatPacket(mPlayer->getName(), message, -1)));
        mServer->getPlayers()->remove(mPlayer);
        mDisconnected = true;
    }
    LeaveCriticalSection(&mDisconnectMutex);
}

void ServerGamePacketListenerImpl::setShowOnMaps(bool show)
{
    mPlayer->mShowOnMaps = show;
}

bool ServerGamePacketListenerImpl::isLocal()
{
    if (mConnection->getSocket() == 0)
        return false;
    return mConnection->getSocket()->isLocal();
}

int ServerGamePacketListenerImpl::countDelayedPackets()
{
    return mConnection->countDelayedPackets();
}

void ServerGamePacketListenerImpl::queueSend(boost::shared_ptr<Packet> packet)
{
    if (mConnection->m_socket != 0
        && (mServer->getPlayers()->canReceiveAllPackets(mPlayer) || Packet::canSendToAnyClient(packet)))
        mConnection->queueSend(packet);
}

void ServerGamePacketListenerImpl::resetPosition()
{
    mFirstGoodX = mPlayer->mX;
    mFirstGoodY = mPlayer->mY;
    mFirstGoodZ = mPlayer->mZ;
    mLastGoodX = mPlayer->mX;
    mLastGoodY = mPlayer->mY;
    mLastGoodZ = mPlayer->mZ;
}

void ServerGamePacketListenerImpl::teleport(
    double x, double y, double z, float yRot, float xRot,
    const boost::unordered_set<const ClientboundPlayerPositionPacket::RelativeArgument*>& relativeArguments,
    bool sendPacket, bool includeRotation)
{
    mLastGlideMoveTick = -1;
    delete mPendingTeleportPosition;
    mPendingTeleportPosition = sendPacket ? Vec3::newPermanent(x, y, z) : NULL;
    if (sendPacket)
    {
        mTeleportId = mTeleportId == 0x7ffffffe ? 0 : mTeleportId + 1;
        mTeleportTime = mTickCount;
#if LCE_PLATFORM_WIIU
        ++mTeleportsSent;
        mTeleportSentAt = System::processTimeInMilliSecs();
#endif
    }

    if (includeRotation)
    {
        mPlayer->absMoveTo(x, y, z, yRot, xRot);
        if (sendPacket)
            mPlayer->mConnection->send(boost::shared_ptr<ClientboundPlayerPositionPacket>(
                new ClientboundPlayerPositionPacket(x, y, z, yRot, xRot, relativeArguments, mTeleportId)));
    }
    else
    {
        mPlayer->absMoveTo(x, y, z);
        if (sendPacket)
            mPlayer->mConnection->send(boost::shared_ptr<ClientboundPlayerPositionPacket>(
                new ClientboundPlayerPositionPacket(x, y, z, relativeArguments, mTeleportId)));
    }
    resetPosition();
}

void ServerGamePacketListenerImpl::teleport(double x, double y, double z, float yRot, float xRot, bool sendPacket,
                                            bool includeRotation)
{
    boost::unordered_set<const ClientboundPlayerPositionPacket::RelativeArgument*> relativeArguments;
    teleport(x, y, z, yRot, xRot, relativeArguments, sendPacket, includeRotation);
}

void ServerGamePacketListenerImpl::tick()
{
    if (mDisconnected)
        return;
    if (mConnectionClosed)
    {
        disconnect(DisconnectPacket::eDisconnectReason_ConnectionClosed);
        return;
    }

    resetPosition();
    mPlayer->doTick(false, false, false);
    mPlayer->absMoveTo(mFirstGoodX, mFirstGoodY, mFirstGoodZ, mPlayer->mYRot, mPlayer->mXRot);
    ++mTickCount;
    mKnownMovePacketCount = mReceivedMovePacketCount;
#if LCE_PLATFORM_WIIU
    if (mTickCount % 200 == 0 && (mTeleportsSent || mIgnoredTeleportAcks))
    {
        NET_LOG_INFO("Movement: teleports=%u sleeping-corrections=%u retries=%u ignored-acks=%u ack-max=%lldms server=%.1fms",
                      mTeleportsSent, mSleepingCorrections, mTeleportResends, mIgnoredTeleportAcks, mMaxTeleportAckMs,
                      static_cast<double>(MinecraftServer::sAverageTickMilliseconds));
        mTeleportsSent = mSleepingCorrections = mTeleportResends = mIgnoredTeleportAcks = 0;
        mMaxTeleportAckMs = 0;
    }
#endif
    if (mPendingTeleportPosition != NULL && mTickCount - mTeleportTime > TELEPORT_RESEND_TICKS)
    {
        // Keep the original acknowledgement valid while the resend is in transit.
        const boost::unordered_set<const ClientboundPlayerPositionPacket::RelativeArgument*> absolute;
        send(boost::shared_ptr<ClientboundPlayerPositionPacket>(
            new ClientboundPlayerPositionPacket(mPendingTeleportPosition->x, mPendingTeleportPosition->y,
                mPendingTeleportPosition->z, mPlayer->mYRot, mPlayer->mXRot, absolute, mTeleportId)));
        mTeleportTime = mTickCount;
#if LCE_PLATFORM_WIIU
        ++mTeleportResends;
#endif
    }

    if (mClientIsFloating)
    {
        ++mAboveGroundTickCount;
        if (mAboveGroundTickCount > 80)
        {
            disconnect(DisconnectPacket::eDisconnectReason_NoFlying);
            return;
        }
    }
    else
    {
        mAboveGroundTickCount = 0;
        mClientIsFloating = false;
    }

    mLastVehicle = mPlayer->getRootVehicle();
    boost::shared_ptr<Entity> vehicle = mLastVehicle.lock();
    if (vehicle == mPlayer || vehicle->getControllingPassenger() != mPlayer)
    {
        mLastVehicle.reset();
        mClientVehicleIsFloating = false;
        mAboveGroundVehicleTickCount = 0;
    }
    else
    {
        mVehicleFirstGoodX = vehicle->mX;
        mVehicleFirstGoodY = vehicle->mY;
        mVehicleFirstGoodZ = vehicle->mZ;
        mVehicleLastGoodX = vehicle->mX;
        mVehicleLastGoodY = vehicle->mY;
        mVehicleLastGoodZ = vehicle->mZ;

        if (mClientVehicleIsFloating && mPlayer->getRootVehicle()->getControllingPassenger() == mPlayer)
        {
            ++mAboveGroundVehicleTickCount;
            if (mAboveGroundVehicleTickCount > 80)
            {
                disconnect(DisconnectPacket::eDisconnectReason_NoFlying);
                return;
            }
        }
        else
        {
            mAboveGroundVehicleTickCount = 0;
            mClientVehicleIsFloating = false;
        }
    }

    mConnection->tick();

    if (!mDisconnected)
    {
        if (mChatSpamTickCount > 0)
            --mChatSpamTickCount;
        if (mDropSpamTickCount > 0)
            --mDropSpamTickCount;
        sendCommands();
        offerPacks();
        mPackSender.tick(this);
    }
}

bool ServerGamePacketListenerImpl::removeIfMissingPacks()
{
    if (!mPackSender.sendRemovedIfUnanswered(this))
        return false;
    disconnect(DisconnectPacket::eDisconnectReason_MissingPack);
    return true;
}

void ServerGamePacketListenerImpl::offerPacks()
{
    if (mPacksOffered)
        return;
    mPacksOffered = true;
    INetworkPlayer* networkPlayer = getNetworkPlayer();
    if (networkPlayer == NULL || networkPlayer->IsLocal())
        return;
    mPackSender.offer(this, static_cast<unsigned int>(mServer->getGameModeId()) & 0x00ffffffu, false);

    const EMiniGameId miniGame = Minecraft::GetInstance()->GetMiniGame()->GetId();
    for (int type = LevelRules::eLevelRuleType_Battle;
         miniGame != eMiniGameId_Any && type <= LevelRules::eLevelRuleType_Build; ++type)
    {
        if (miniGame != eMiniGameId_Lobby && LevelRules::GetRuleTypeForMiniGame(miniGame) != type)
            continue;
        std::vector<LevelRuleset*> rules;
        gApp.getLevelRules()->getRulesByType(static_cast<LevelRules::ELevelRuleType>(type), &rules);
        for (size_t index = 0; index < rules.size(); ++index)
        {
            LevelGenerationOptions* options = rules[index]->getGenerationOptions();
            if (options == NULL)
                continue;
            if (options->getPack() != NULL)
                mPackSender.offer(this, options->getPack()->GetPackId(), true);
            mPackSender.offer(this, options->getTexturePackId() & 0x00ffffffu, false);
        }
    }
    mPackSender.offered(this);
}

void ServerGamePacketListenerImpl::sendCommands()
{
    const int permission = ChatCommands::PermissionOf(mPlayer);
    if (permission == mSentCommandPermission)
        return;
    mSentCommandPermission = permission;
    send(boost::shared_ptr<Packet>(new ClientboundCustomPayloadPacket(ClientboundCustomPayloadPacket::COMMANDS_PACKET,
                                                                      ChatCommands::WriteUsages(permission))));
}

bool ServerGamePacketListenerImpl::containsInvalidValues(boost::shared_ptr<ServerboundMoveVehiclePacket> packet)
{
    packet->getX();
    packet->getY();
    packet->getZ();
    packet->getXRot();
    packet->getYRot();
    return false;
}

void ServerGamePacketListenerImpl::handlePlayerInput(boost::shared_ptr<ServerboundPlayerInputPacket> packet)
{
    mPlayer->setPlayerInput(packet->getXxa(), packet->getZza(), packet->isJumping(), packet->isSneaking());
}
void ServerGamePacketListenerImpl::handleMoveVehicle(boost::shared_ptr<ServerboundMoveVehiclePacket> packet)
{
    if (containsInvalidValues(packet))
    {
        disconnect(DisconnectPacket::eDisconnectReason_InvalidMovement);
        return;
    }

    boost::shared_ptr<Entity> vehicle = mPlayer->getRootVehicle();
    if (vehicle == mPlayer || vehicle->getControllingPassenger() != mPlayer || vehicle != mLastVehicle.lock())
        return;

    ServerLevel* level = mPlayer->getLevel();
    double oldX = vehicle->mX;
    double oldY = vehicle->mY;
    double oldZ = vehicle->mZ;
    double x = packet->getX();
    double y = packet->getY();
    double z = packet->getZ();
    float yRot = packet->getYRot();
    float xRot = packet->getXRot();

    double dx = x - mVehicleFirstGoodX;
    double dy = y - mVehicleFirstGoodY;
    double dz = z - mVehicleFirstGoodZ;
    double expected = vehicle->mXd * vehicle->mXd + vehicle->mYd * vehicle->mYd + vehicle->mZd * vehicle->mZd;
    if (dx * dx + dy * dy + dz * dz - expected > 100.0)
    {
        mConnection->send(boost::shared_ptr<Packet>(new ClientboundMoveVehiclePacket(vehicle)));
        return;
    }

    int oldCollisions =
        level->getCollisionAABBs(vehicle, vehicle->mBoundingBox->shrink(0.0625), false, false, false)->size();
    dx = x - mVehicleLastGoodX;
    dy = y - mVehicleLastGoodY - 1.0E-6;
    dz = z - mVehicleLastGoodZ;
    vehicle->move(eMoverType_Player, dx, dy, dz, false);
    double movedY = dy;

    dx = x - vehicle->mX;
    dy = y - vehicle->mY;
    if (dy > -0.5 || dy < 0.5)
        dy = 0.0;
    dz = z - vehicle->mZ;
    vehicle->absMoveTo(x, y, z, yRot, xRot);
    int newCollisions =
        level->getCollisionAABBs(vehicle, vehicle->mBoundingBox->shrink(0.0625), false, false, false)->size();
    if (oldCollisions == 0 && (dx * dx + dy * dy + dz * dz > 0.0625 || newCollisions != 0))
    {
        vehicle->absMoveTo(oldX, oldY, oldZ, yRot, xRot);
        mConnection->send(boost::shared_ptr<Packet>(new ClientboundMoveVehiclePacket(vehicle)));
        return;
    }

    PlayerList* players = gMinecraftServer == NULL ? NULL : gMinecraftServer->mPlayers;
    players->move(mPlayer);
    mPlayer->checkMovementStatistiscs(mPlayer->mX - oldX, mPlayer->mY - oldY, mPlayer->mZ - oldZ);
    mClientVehicleIsFloating = movedY >= -0.03125 && !mServer->isFlightAllowed()
                               && !level->containsAnyBlocks(
                                   vehicle->mBoundingBox->grow(0.0625)->expand(0.0, -0.55, 0.0));
    mVehicleLastGoodX = vehicle->mX;
    mVehicleLastGoodY = vehicle->mY;
    mVehicleLastGoodZ = vehicle->mZ;
}
void ServerGamePacketListenerImpl::handleAcceptTeleportPacket(
    boost::shared_ptr<ServerboundAcceptTeleportationPacket> packet)
{
    if (mPendingTeleportPosition == NULL || packet->getId() != mTeleportId)
    {
#if LCE_PLATFORM_WIIU
        ++mIgnoredTeleportAcks;
#endif
        return;
    }
#if LCE_PLATFORM_WIIU
    mMaxTeleportAckMs = std::max(mMaxTeleportAckMs, System::processTimeInMilliSecs() - mTeleportSentAt);
#endif
    mPlayer->absMoveTo(mPendingTeleportPosition->x, mPendingTeleportPosition->y, mPendingTeleportPosition->z,
                       mPlayer->mYRot, mPlayer->mXRot);
    resetPosition();
    if (mPlayer->isChangingDimension())
        mPlayer->hasChangedDimension();
    delete mPendingTeleportPosition;
    mPendingTeleportPosition = NULL;
}
void ServerGamePacketListenerImpl::handleMovePlayer(boost::shared_ptr<ServerboundMovePlayerPacket> packet)
{
    ServerLevel* level = mServer->getLevel(mPlayer->mDimension);
    if (mPlayer->mRespawnState)
        return;

    if (mTickCount == 0)
        resetPosition();

    if (mPendingTeleportPosition != NULL)
        return;

    const double x = packet->getX(mPlayer->mX);
    const double y = packet->getY(mPlayer->mY);
    const double z = packet->getZ(mPlayer->mZ);
    const float yRot = packet->getYRot(mPlayer->mYRot);
    const float xRot = packet->getXRot(mPlayer->mXRot);
    if (!(std::abs(x) <= 30000000.0 && std::abs(y) <= 30000000.0 && std::abs(z) <= 30000000.0)
        || !std::isfinite(yRot) || !std::isfinite(xRot))
    {
        disconnect(DisconnectPacket::eDisconnectReason_InvalidMovement);
        return;
    }
    if (mPlayer->isPassenger())
    {
        mPlayer->absMoveTo(mPlayer->mX, mPlayer->mY, mPlayer->mZ, packet->getYRot(mPlayer->mYRot),
                           packet->getXRot(mPlayer->mXRot));
        PlayerList* players = gMinecraftServer == NULL ? NULL : gMinecraftServer->mPlayers;
        if (players != NULL)
            players->move(mPlayer);
        return;
    }

    double startX = mPlayer->mX;
    double startY = mPlayer->mY;
    double startZ = mPlayer->mZ;
    double fallStartY = mPlayer->mY;

    double dx = x - mFirstGoodX;
    double dy = y - mFirstGoodY;
    double dz = z - mFirstGoodZ;
    if (mPlayer->isSleeping() && dx * dx + dy * dy + dz * dz > 1.0)
    {
#if LCE_PLATFORM_WIIU
        ++mSleepingCorrections;
#endif
        teleport(mPlayer->mX, mPlayer->mY, mPlayer->mZ, yRot, xRot, true, true);
        return;
    }

    bool missedMovePackets = ++mReceivedMovePacketCount - mKnownMovePacketCount > 1;

    if (!mPlayer->isChangingDimension())
    {
        if (mPlayer->getLevel()->getGameRules()->getBoolean(GameRules::RULE_DISABLE_ELYTRA_MOVEMENT_CHECK))
            mPlayer->isFallFlying();
    }
    level->getCollisionAABBs(mPlayer, mPlayer->mBoundingBox->shrink(0.0625), false, false, false);

    dx = x - mLastGoodX;
    dy = y - mLastGoodY;
    dz = z - mLastGoodZ;
    if (mPlayer->mOnGround && !packet->isOnGround() && dy > 0.0)
        mPlayer->jumpFromGround();
    const bool gliding = mPlayer->isFallFlying() && !Minecraft::InMiniGame(eMiniGameId_Glide, true);
    mPlayer->move(eMoverType_Player, dx, dy, dz, false);
    if (gliding)
        checkElytraWallImpact(mPlayer->mX - startX, mPlayer->mZ - startZ);
    else
        mLastGlideMoveTick = -1;
    mPlayer->mOnGround = packet->isOnGround();

    double movedX = x - mPlayer->mX;
    double movedY = y - mPlayer->mY;
    if (movedY > -0.5 && movedY < 0.5)
        movedY = 0.0;
    double movedZ = z - mPlayer->mZ;
    if (!mPlayer->isChangingDimension() && movedX * movedX + movedY * movedY + movedZ * movedZ > 0.0625)
    {
        if (!mPlayer->isSleeping() && !mPlayer->mGameMode->isCreative())
            mPlayer->mGameMode->GetGameType();
    }

    mPlayer->absMoveTo(x, y, z, yRot, xRot);
    if (Minecraft::InMiniGame(eMiniGameId_Any, true))
        mPlayer->mYBodyRot = yRot;
    mPlayer->checkMovementStatistiscs(mPlayer->mX - startX, mPlayer->mY - startY, mPlayer->mZ - startZ);

    if (!mPlayer->mNoPhysics && !mPlayer->isSleeping())
        level->getCollisionAABBs(mPlayer, mPlayer->mBoundingBox->shrink(0.0625), false, false, false);

    mClientIsFloating = dy >= -0.03125;
    mClientIsFloating &= !mServer->isFlightAllowed() && !mPlayer->mAbilities.mMayfly;
    mClientIsFloating &= !mPlayer->hasEffect(MobEffects::LEVITATION) && !mPlayer->isFallFlying()
                         && !level->containsAnyBlocks(mPlayer->mBoundingBox->grow(0.0625)->expand(0.0, -0.55, 0.0));
    mPlayer->mOnGround = packet->isOnGround();

    PlayerList* players = gMinecraftServer == NULL ? NULL : gMinecraftServer->mPlayers;
    if (players != NULL)
        players->move(mPlayer);
    mPlayer->doCheckFallDamage(mPlayer->mY - fallStartY, packet->isOnGround());
    mLastGoodX = mPlayer->mX;
    mLastGoodY = mPlayer->mY;
    mLastGoodZ = mPlayer->mZ;

    const auto* miniGame = Minecraft::GetInstance()->GetMiniGame();
    if (missedMovePackets && miniGame != NULL && miniGame->HasFeatureCheckpoints())
    {
        MasterGameMode* masterGameMode = mServer->mMasterGameMode;
        double minX = std::min(startX, mPlayer->mX);
        double minY = std::min(startY, mPlayer->mY);
        double minZ = std::min(startZ, mPlayer->mZ);
        double maxX = std::max(startX, mPlayer->mX);
        double maxY = std::max(startY, mPlayer->mY);
        double maxZ = std::max(startZ, mPlayer->mZ);
        if (masterGameMode != NULL)
            masterGameMode->CatchUpCheckpointCheck(mPlayer, AABB::newTemp(minX, minY, minZ, maxX, maxY, maxZ));
    }
}
void ServerGamePacketListenerImpl::handlePlayerAction(boost::shared_ptr<ServerboundPlayerActionPacket> packet)
{
    ServerLevel* level = mServer->getLevel(mPlayer->mDimension);
    BlockPos pos = packet->getPos();
    mPlayer->resetLastActionTime();

    switch (packet->getAction())
    {
    case ServerboundPlayerActionPacket::SWAP_ITEM_WITH_OFFHAND:
        if (!mPlayer->isSpectator())
        {
            not_null_ptr<ItemInstance> offHand = mPlayer->getItemInHand(InteractionHand::eInteractionHand_OffHand);
            mPlayer->setItemInHand(InteractionHand::eInteractionHand_OffHand,
                                   mPlayer->getItemInHand(InteractionHand::eInteractionHand_MainHand));
            mPlayer->setItemInHand(InteractionHand::eInteractionHand_MainHand, offHand);
        }
        return;
    case ServerboundPlayerActionPacket::DROP_ITEM:
        if (!mPlayer->isSpectator())
            mPlayer->drop(false);
        return;
    case ServerboundPlayerActionPacket::DROP_ALL_ITEMS:
        if (!mPlayer->isSpectator())
            mPlayer->drop(true);
        return;
    case ServerboundPlayerActionPacket::RELEASE_USE_ITEM:
        mPlayer->releaseUsingItem(packet->getUseTime());
        return;
    case ServerboundPlayerActionPacket::START_DESTROY_BLOCK:
    case ServerboundPlayerActionPacket::ABORT_DESTROY_BLOCK:
    case ServerboundPlayerActionPacket::STOP_DESTROY_BLOCK:
    {
        double dx = mPlayer->mX - (pos.x + 0.5);
        double dy = mPlayer->mY - (pos.y + 0.5) + 1.5;
        double dz = mPlayer->mZ - (pos.z + 0.5);
        if (dx * dx + dy * dy + dz * dz > 36.0 || pos.y >= mServer->getMaxBuildHeight())
            return;
        break;
    }
    default:
        break;
    }

    if (packet->getAction() == ServerboundPlayerActionPacket::START_DESTROY_BLOCK)
    {
        if (level->getWorldBorder()->isWithinBounds(pos))
            mPlayer->mGameMode->startDestroyBlock(pos, packet->getDirection());
        else
            mPlayer->mConnection->send(
                boost::shared_ptr<ClientboundBlockUpdatePacket>(new ClientboundBlockUpdatePacket(level, pos)));
        return;
    }

    if (packet->getAction() == ServerboundPlayerActionPacket::STOP_DESTROY_BLOCK)
    {
        mPlayer->mGameMode->stopDestroyBlock(pos);
        mServer->getPlayers()->prioritiseBlockChanges(pos, level->mDimension->getType()->getId());
    }
    else if (packet->getAction() == ServerboundPlayerActionPacket::ABORT_DESTROY_BLOCK)
    {
        mPlayer->mGameMode->abortDestroyBlock();
    }
    if (level->getBlockState(pos)->getBlock()->mMaterial != Material::AIR)
        mPlayer->mConnection->send(
            boost::shared_ptr<ClientboundBlockUpdatePacket>(new ClientboundBlockUpdatePacket(level, pos)));
}
void ServerGamePacketListenerImpl::handleUseItemOn(boost::shared_ptr<ServerboundUseItemOnPacket> packet)
{
    ServerLevel* level = mServer->getLevel(mPlayer->mDimension);
    InteractionHand::EInteractionHand hand = packet->getHand();
    not_null_ptr<ItemInstance> item = mPlayer->getItemInHand(hand);
    BlockPos pos = packet->getPos();
    const Direction* face = packet->getFace();
    if (mPlayer->PositionLocked())
        return;

    mPlayer->resetLastActionTime();

    if ((pos.y < mServer->getMaxBuildHeight() - 1 || (face != Direction::UP && pos.y < mServer->getMaxBuildHeight()))
        && mPendingTeleportPosition == NULL && mPlayer->distanceToSqr(pos.x + 0.5, pos.y + 0.5, pos.z + 0.5) < 64.0
        && level->getWorldBorder()->isWithinBounds(pos))
    {
        mPlayer->mGameMode->useItemOn(mPlayer, level, item, hand, pos, face, packet->getClickX(), packet->getClickY(),
                                      packet->getClickZ(), false, NULL);
    }

    mPlayer->mConnection->send(
        boost::shared_ptr<ClientboundBlockUpdatePacket>(new ClientboundBlockUpdatePacket(level, pos)));
    if (level->getBlockState(pos)->getBlock() != Blocks::piston_head)
        mPlayer->mConnection->send(boost::shared_ptr<ClientboundBlockUpdatePacket>(
            new ClientboundBlockUpdatePacket(level, pos.relative(face))));
}
void ServerGamePacketListenerImpl::handleUseItem(boost::shared_ptr<ServerboundUseItemPacket> packet)
{
    ServerLevel* level = mServer->getLevel(mPlayer->mDimension);
    InteractionHand::EInteractionHand hand = packet->getHand();
    not_null_ptr<ItemInstance> item = mPlayer->getItemInHand(hand);
    mPlayer->resetLastActionTime();
    if (!item->isEmpty())
        mPlayer->mGameMode->useItem(mPlayer, level, hand, false);
}
void ServerGamePacketListenerImpl::handleTeleportToEntityPacket(
    boost::shared_ptr<ServerboundTeleportToEntityPacket> packet)
{
    if (!mPlayer->isSpectator())
        return;

    boost::shared_ptr<Entity> target;
    for (ServerLevel** it = mServer->mLevels.data; it != mServer->mLevels.data + mServer->mLevels.length; ++it)
    {
        ServerLevel* level = *it;
        if (level == 0)
            continue;

        target = packet->getEntity(level);
        if (!target)
            continue;

        mPlayer->SetCamera(mPlayer);
        mPlayer->stopRiding();

        if (target->mLevel == mPlayer->mLevel)
        {
            mPlayer->teleportTo(target->mX, target->mY, target->mZ);
            break;
        }

        ServerLevel* oldLevel = mPlayer->getLevel();
        ServerLevel* targetLevel = static_cast<ServerLevel*>(target->mLevel);
        mPlayer->mDimension = target->mDimension;

        send(boost::shared_ptr<ClientboundRespawnPacket>(new ClientboundRespawnPacket(
            (char)mPlayer->mDimension, oldLevel->getLevelData()->getSeed(), mPlayer->GetGameType(),
            oldLevel->getDifficulty(), oldLevel->getLevelData()->getGeneratorType(), targetLevel->useNewSeaLevel(),
            mPlayer->getId(), oldLevel->getLevelData()->getXZSize(), oldLevel->getLevelData()->getHellScale(),
            oldLevel->getLevelData()->getCloudHeight(), oldLevel->getLevelData()->getModernEnd(),
            (unsigned char)oldLevel->getLevelData()->getBiomeScale(), oldLevel->getLevelData()->getBiomeCentreXChunk(),
            oldLevel->getLevelData()->getBiomeCentreZChunk(), true,
            targetLevel->useNewSeaLevel() ? targetLevel->getSeaLevel() : -1)));

        oldLevel->removeEntityImmediately(mPlayer);
        mPlayer->mRemoved = false;
        mPlayer->moveTo(target->mX, target->mY, target->mZ, target->mYRot, target->mXRot);

        if (mPlayer->isAlive())
        {
            oldLevel->tick(mPlayer, false);
            targetLevel->addEntity(mPlayer);
            targetLevel->tick(mPlayer, false);
        }

        mPlayer->setLevel(targetLevel);
        (gMinecraftServer == NULL ? NULL : gMinecraftServer->mPlayers)->changeDimension(mPlayer, oldLevel);
        mPlayer->teleportTo(target->mX, target->mY, target->mZ);
        mPlayer->mGameMode->setLevel(targetLevel);
        (gMinecraftServer == NULL ? NULL : gMinecraftServer->mPlayers)->sendLevelInfo(mPlayer, targetLevel);
        (gMinecraftServer == NULL ? NULL : gMinecraftServer->mPlayers)->sendAllPlayerInfo(mPlayer);
        break;
    }
}
void ServerGamePacketListenerImpl::handlePaddleBoat(boost::shared_ptr<ServerboundPaddleBoatPacket> packet)
{
    boost::shared_ptr<Entity> vehicle = mPlayer->getVehicle();
    if (vehicle && eTYPE_DERIVED_FROM(EntityType::BOAT, vehicle->GetType()))
        boost::static_pointer_cast<Boat>(vehicle)->setPaddleState(packet->getLeft(), packet->getRight());
}

void ServerGamePacketListenerImpl::handleSetCarriedItem(boost::shared_ptr<ServerboundSetCarriedItemPacket> packet)
{
    int slot = packet->getSlot();
    if (slot >= 0 && slot < Inventory::getSelectionSize())
    {
        mPlayer->mInventory->m_selected = slot;
        mPlayer->resetLastActionTime();
    }
}
void ServerGamePacketListenerImpl::checkElytraWallImpact(double movedX, double movedZ)
{
    const double previousX = mLastGlideX;
    const double previousZ = mLastGlideZ;
    const int previousTick = mLastGlideMoveTick;
    mLastGlideX = movedX;
    mLastGlideZ = movedZ;
    mLastGlideMoveTick = mTickCount;

    if (previousTick < 0 || mTickCount - previousTick > 2 || mPlayer->mNoPhysics)
        return;

    const float damage = static_cast<float>((std::hypot(previousX, previousZ) - std::hypot(movedX, movedZ)) * 10 - 3);
    if (damage <= 0.0f)
        return;

    // Client movement is already clipped. Check for contact in the direction of the lost motion.
    constexpr double contactTolerance = 0.001;
    const double probeX = Mth::clamp(previousX - movedX, -contactTolerance, contactTolerance);
    const double probeZ = Mth::clamp(previousZ - movedZ, -contactTolerance, contactTolerance);
    const AABB* box = mPlayer->getBoundingBox();
    auto* collisions = mPlayer->getLevel()->getCollisionAABBs(mPlayer, box->expand(probeX, 0.0, probeZ),
                                                             true, false, false);
    for (const AABB* block : *collisions)
    {
        if (block->clipXCollide(box, probeX) == probeX && block->clipZCollide(box, probeZ) == probeZ)
            continue;
        if (mPlayer->hurt(DamageSource::FLY_INTO_WALL, damage))
            mPlayer->playSound(mPlayer->getFallDamageSound(static_cast<int>(damage)), 1.0f, 1.0f);
        break;
    }
}

void ServerGamePacketListenerImpl::handleChat(boost::shared_ptr<ClientboundChatPacket> packet)
{
}
void ServerGamePacketListenerImpl::handleChat(boost::shared_ptr<ServerboundChatPacket> packet)
{
    const std::wstring text = ChatCommands::CleanMessage(packet->getMessage());
    if (text.empty())
        return;
    mPlayer->resetLastActionTime();
    if (mChatSpamTickCount > CHAT_SPAM_LIMIT)
    {
        ChatCommands::Error(mPlayer, L"You are sending messages too quickly.");
        return;
    }
    mChatSpamTickCount += CHAT_SPAM_STEP;
    if (text[0] == L'/')
    {
        ChatCommands::Run(mPlayer, text);
        return;
    }
    const std::wstring formatted = ChatCommands::FormatMessage(text);
    if (formatted.empty())
        return;
    std::wstring strings[2] = {mPlayer->getName(), formatted};
    mServer->getPlayers()->broadcastAll(boost::shared_ptr<Packet>(
        new ClientboundChatPacket(ClientboundChatPacket::eChatPacketMessage_PlayerChat, NULL, 0, strings, 2)));
    ChatCommands::Echo(L"<" + mPlayer->getName() + L"> " + formatted);
}
void ServerGamePacketListenerImpl::handleAnimate(boost::shared_ptr<ServerboundSwingPacket> packet)
{
    mPlayer->resetLastActionTime();
    mPlayer->swing(packet->getHand());
}
void ServerGamePacketListenerImpl::handlePlayerCommand(boost::shared_ptr<ServerboundPlayerCommandPacket> packet)
{
    mPlayer->resetLastActionTime();
    switch (packet->getAction())
    {
    case ServerboundPlayerCommandPacket::PRESS_SHIFT_KEY:
        mPlayer->setSneaking(true);
        ShieldItem::updateCrouchBlocking(mPlayer.get());
        break;
    case ServerboundPlayerCommandPacket::RELEASE_SHIFT_KEY:
        mPlayer->setSneaking(false);
        ShieldItem::updateCrouchBlocking(mPlayer.get());
        break;
    case ServerboundPlayerCommandPacket::STOP_SLEEPING:
        if (mPlayer->isSleeping())
            mPlayer->stopSleepInBed(false, true, true);
        break;
    case ServerboundPlayerCommandPacket::START_SPRINTING:
        mPlayer->setSprinting(true);
        break;
    case ServerboundPlayerCommandPacket::STOP_SPRINTING:
        mPlayer->setSprinting(false);
        break;
    case ServerboundPlayerCommandPacket::RIDING_JUMP:
    {
        boost::shared_ptr<Entity> vehicle = mPlayer->getVehicle();
        if (vehicle && eTYPE_DERIVED_FROM(EntityType::HORSE, vehicle->GetType()))
        {
            boost::shared_ptr<Horse> horse = boost::static_pointer_cast<Horse>(vehicle);
            int jumpPower = packet->getData();
            if (horse->isPassenger())
                horse->stopRiding();
            if (horse->canJump() && jumpPower > 0)
                horse->handleStartJump(jumpPower);
        }
        break;
    }
    case ServerboundPlayerCommandPacket::STOP_RIDING_JUMP:
    {
        boost::shared_ptr<Entity> vehicle = mPlayer->getVehicle();
        if (vehicle && eTYPE_DERIVED_FROM(EntityType::ABSTRACT_HORSE, vehicle->GetType()))
        {
            boost::shared_ptr<Horse> horse = boost::static_pointer_cast<Horse>(vehicle);
            horse->onPlayerJump(packet->getData());
            horse->handleStopJump();
        }
        break;
    }
    case ServerboundPlayerCommandPacket::OPEN_INVENTORY:
    {
        boost::shared_ptr<Entity> vehicle = mPlayer->getVehicle();
        if (vehicle && eTYPE_DERIVED_FROM(EntityType::ABSTRACT_HORSE, vehicle->GetType()))
            boost::static_pointer_cast<AbstractHorse>(vehicle)->openInventory(mPlayer);
        break;
    }
    case ServerboundPlayerCommandPacket::START_FALL_FLYING:
    {
        if (!mPlayer->mOnGround && !mPlayer->isFallFlying() && !mPlayer->isInWater()
            && !mPlayer->isPassenger() && !mPlayer->mAbilities.mFlying)
        {
            not_null_ptr<ItemInstance> chest = mPlayer->getItemSlot(EquipmentSlot::CHEST);
            if (chest->getItem() == Items::elytra && ElytraItem::isFlyEnabled(chest))
            {
                mLastGlideMoveTick = -1;
                mPlayer->startFallFlying();
            }
        }
        else if (!Minecraft::GetInstance()->GetMiniGame()->HasFeatureAutoElytraFly())
        {
            mPlayer->stopFallFlying();
        }
        break;
    }
    case ServerboundPlayerCommandPacket::START_SWIMMING:
        mPlayer->startSwimming();
        break;
    case ServerboundPlayerCommandPacket::STOP_SWIMMING:
        mPlayer->stopSwimming();
        break;
    case ServerboundPlayerCommandPacket::START_SPIN_ATTACK:
        mPlayer->startSpinAttack();
        break;
    case ServerboundPlayerCommandPacket::STOP_SPIN_ATTACK:
        mPlayer->stopSpinAttack();
        break;
    }
}
void ServerGamePacketListenerImpl::handleInteract(boost::shared_ptr<ServerboundInteractPacket> packet)
{
    ServerLevel* level = mServer->getLevel(mPlayer->mDimension);
    boost::shared_ptr<Entity> target = packet->getTarget(level);
    mPlayer->resetLastActionTime();
    if (target && target->isAlive())
    {
        if (!eTYPE_DERIVED_FROM(EntityType::PLAYER, target->GetType()) || mPlayer->distanceToSqr(target) < 36.0)
        {
            if (packet->getAction() == ServerboundInteractPacket::INTERACT)
                mPlayer->interactOn(target, packet->getHand());
            else if (packet->getAction() == ServerboundInteractPacket::INTERACT_AT)
                target->interactAt(mPlayer, packet->getLocation(), packet->getHand());
            else if (packet->getAction() == ServerboundInteractPacket::ATTACK)
            {
                if (target->GetType() != EntityType::ITEM_ENTITY && target->GetType() != EntityType::EXPERIENCE_ORB
                    && target->GetType() != EntityType::ARROW && target->GetType() != EntityType::TIPPABLE_ARROW
                    && target != mPlayer)
                    mPlayer->attack(target);
            }
        }
    }
}
void ServerGamePacketListenerImpl::handleClientCommand(boost::shared_ptr<ServerboundClientCommandPacket> packet)
{
    mPlayer->resetLastActionTime();
    if (packet->getAction() != ServerboundClientCommandPacket::PERFORM_RESPAWN)
        return;

    if (mPlayer->mRespawnState)
    {
        PlayerList* players = gMinecraftServer == NULL ? NULL : gMinecraftServer->mPlayers;
        mPlayer = players->respawn(mPlayer, mPlayer->mWonGame ? 0 : mPlayer->mDimension, true);
        mPlayer->mRespawnState = false;
    }
    else if (mPlayer->mChangedDimension || mPlayer->getHealth() <= 0.0f)
    {
        PlayerList* players = gMinecraftServer == NULL ? NULL : gMinecraftServer->mPlayers;
        mPlayer = players->respawn(mPlayer, 0, false);
    }
}
void ServerGamePacketListenerImpl::handleContainerClose(boost::shared_ptr<ServerboundContainerClosePacket> packet)
{
    mPlayer->doCloseContainer();
}
void ServerGamePacketListenerImpl::handleContainerClick(boost::shared_ptr<ServerboundContainerClickPacket> packet)
{
    mPlayer->resetLastActionTime();
    AbstractContainerMenu* menu = mPlayer->mContainerMenu;
    if (menu->m_containerId != packet->getContainerId() || !menu->isSynched(mPlayer) || !menu->stillValid(mPlayer))
    {
        if (menu->m_containerId == packet->getContainerId())
            menu->resetQuickCraft();
        if (mPlayer->mContainerMenu->m_containerId != packet->getContainerId()
            || !mPlayer->mContainerMenu->stillValid(mPlayer))
            mPlayer->refreshContainer(mPlayer->mInventoryMenu);
        return;
    }

    if (mPlayer->isSpectator())
    {
        menu->resetQuickCraft();
        AbstractContainerMenu::ItemList items;
        for (unsigned int i = 0; i < mPlayer->mContainerMenu->m_slots.size(); ++i)
            items.push_back(mPlayer->mContainerMenu->m_slots.at(i)->getItem());
        mPlayer->refreshContainer(mPlayer->mContainerMenu, &items);
        return;
    }

    if (packet->getNumSlots() < 1 || packet->getClickType() < ClickType::eClickType_Pickup
        || packet->getClickType() > ClickType::eClickType_PickupAll)
    {
        menu->resetQuickCraft();
        mPlayer->refreshContainer(menu);
        return;
    }
    bool accepted = false;
    if (packet->getNumSlots() > 1)
    {
        const int start = packet->getSlotNum();
        const int size = static_cast<int>(menu->m_slots.size());
        if (packet->getClickType() != ClickType::eClickType_QuickMove || start < 0 || start >= size
            || packet->getNumSlots() > size - start)
        {
            menu->resetQuickCraft();
            mPlayer->refreshContainer(menu);
            return;
        }
        AbstractContainerMenu::ItemList taken = mPlayer->mContainerMenu->takeAll(
            mPlayer, packet->getButtonNum(), packet->getSlotNum(), packet->getNumSlots());
        if (taken.size() == packet->getItems().size())
        {
            accepted = true;
            for (unsigned int i = 0; i < taken.size(); ++i)
            {
                if (!ItemInstance::matches(taken.at(i), packet->getItemAt(i), true))
                {
                    accepted = false;
                    break;
                }
            }
        }
    }
    else
    {
        const bool validQuickCraft = packet->getClickType() != ClickType::eClickType_QuickCraft
            || menu->isValidQuickCraftClick(packet->getSlotNum(), packet->getButtonNum(), mPlayer);
        not_null_ptr<ItemInstance> result = mPlayer->mContainerMenu->clicked(
            packet->getSlotNum(), packet->getButtonNum(), packet->getClickType(), mPlayer);
        accepted = validQuickCraft && ItemInstance::matches(packet->getItem(), result, true);
    }

    if (accepted)
    {
        mPlayer->mConnection->send(boost::shared_ptr<Packet>(
            new ClientboundContainerAckPacket(packet->getContainerId(), packet->getUid(), true)));
        // Workstations calculate results on the server and send back the
        // authoritative slots and carried stack after a click.
        const bool quickCraftEnd = packet->getClickType() == ClickType::eClickType_QuickCraft
                                  && AbstractContainerMenu::getQuickcraftHeader(packet->getButtonNum()) == 2;
        const auto type = packet->getClickType();
        const bool shortcut = type == ClickType::eClickType_Swap || type == ClickType::eClickType_Clone
                              || type == ClickType::eClickType_Throw || type == ClickType::eClickType_PickupAll
                              || type == ClickType::eClickType_QuickMove;
        mPlayer->mIsChangingQuantityOnly = !quickCraftEnd && !shortcut && dynamic_cast<TwoInputMenu*>(menu) == nullptr;
        mPlayer->mContainerMenu->broadcastChanges();
        if (shortcut)
            mPlayer->refreshContainer(menu);
        else
            mPlayer->broadcastCarriedItem();
        if (type == ClickType::eClickType_Swap && packet->getButtonNum() == Inventory::OFFHAND_SLOT)
            mPlayer->mConnection->send(boost::shared_ptr<Packet>(new ClientboundContainerSetSlotPacket(
                -2, Inventory::OFFHAND_SLOT, mPlayer->mInventory->getItem(Inventory::OFFHAND_SLOT))));
        mPlayer->mIsChangingQuantityOnly = false;
        return;
    }

    mContainerType[mPlayer->mContainerMenu->m_containerId] = packet->getUid();
    menu->resetQuickCraft();
    mPlayer->mConnection->send(boost::shared_ptr<Packet>(
        new ClientboundContainerAckPacket(packet->getContainerId(), packet->getUid(), false)));
    mPlayer->mContainerMenu->setSynched(mPlayer, false);
    AbstractContainerMenu::ItemList items;
    for (unsigned int i = 0; i < mPlayer->mContainerMenu->m_slots.size(); ++i)
    {
        not_null_ptr<ItemInstance> item = mPlayer->mContainerMenu->m_slots.at(i)->getItem();
        items.push_back(item->isEmpty() ? ItemInstance::EMPTY : item);
    }
    mPlayer->refreshContainer(mPlayer->mContainerMenu, &items);
}
void ServerGamePacketListenerImpl::handleContainerButtonClick(
    boost::shared_ptr<ServerboundContainerButtonClickPacket> packet)
{
    mPlayer->resetLastActionTime();
    if (mPlayer->mContainerMenu->m_containerId == packet->getContainerId()
        && mPlayer->mContainerMenu->isSynched(mPlayer) && !mPlayer->isSpectator())
    {
        mPlayer->mContainerMenu->clickMenuButton(mPlayer, packet->getButtonId());
        mPlayer->mContainerMenu->broadcastChanges();
    }
}
void ServerGamePacketListenerImpl::handleSetCreativeModeSlot(
    boost::shared_ptr<ServerboundSetCreativeModeSlotPacket> packet)
{
    if (!mPlayer->mGameMode->isCreative() || mPlayer->isSpectator())
        return;

    bool drop = packet->getSlotNum() < 0;
    not_null_ptr<ItemInstance> item = packet->getItem();
    if (!item->isEmpty() && item->hasTag() && item->getTag()->contains(BlockItem::BLOCK_ENTITY_TAG, Tag::TAG_COMPOUND))
    {
        CompoundTag* tag = item->getTag()->getCompound(BlockItem::BLOCK_ENTITY_TAG);
        tag->remove(L"x");
        tag->remove(L"y");
        tag->remove(L"z");
    }

    bool validSlot = packet->getSlotNum() >= InventoryMenu::CRAFT_SLOT_START
                     && packet->getSlotNum() <= InventoryMenu::USE_ROW_SLOT_END;
    bool validItem = item->isEmpty() || (item->getAuxValue() >= 0 && item->getCount() <= item->getMaxStackSize() && item->getCount() > 0);
    if (validSlot && validItem)
    {
        if (item->isEmpty())
            mPlayer->mInventoryMenu->setItem(packet->getSlotNum(), ItemInstance::EMPTY);
        else
            mPlayer->mInventoryMenu->setItem(packet->getSlotNum(), item);
        mPlayer->mInventoryMenu->setSynched(mPlayer, true);
    }
    else if (drop && validItem && mDropSpamTickCount < DROP_SPAM_LIMIT)
    {
        mDropSpamTickCount += DROP_SPAM_STEP;
        boost::shared_ptr<ItemEntity> dropped = mPlayer->drop(item, true);
        if (dropped != NULL)
            dropped->setShortLifeTime();
    }

    if (item->getItem() == Items::filledMap)
    {
        std::vector<not_null_ptr<ItemInstance> > items;
        for (unsigned int i = 0; i < mPlayer->mInventoryMenu->m_slots.size(); ++i)
            items.push_back(mPlayer->mInventoryMenu->m_slots.at(i)->getItem());
        mPlayer->refreshContainer(mPlayer->mInventoryMenu, &items);
    }
}
void ServerGamePacketListenerImpl::handleContainerAck(boost::shared_ptr<ServerboundContainerAckPacket> packet)
{
    boost::unordered_map<int, short, IntKeyHash, IntKeyEq>::iterator transaction = mContainerType.find(
        mPlayer->mContainerMenu->m_containerId);
    if (transaction != mContainerType.end() && transaction->second == packet->getUid()
        && mPlayer->mContainerMenu->m_containerId == packet->getContainerId()
        && !mPlayer->mContainerMenu->isSynched(mPlayer) && !mPlayer->isSpectator())
        mPlayer->mContainerMenu->setSynched(mPlayer, true);
}
void ServerGamePacketListenerImpl::handleSignUpdate(boost::shared_ptr<ServerboundSignUpdatePacket> packet)
{
    mPlayer->resetLastActionTime();
    ServerLevel* level = mServer->getLevel(mPlayer->mDimension);
    BlockPos pos = packet->getPos();
    if (level->hasChunkAt(pos))
    {
        const BlockState* state = level->getBlockState(pos);
        boost::shared_ptr<BlockEntity> blockEntity = level->getBlockEntity(pos);
        if (boost::dynamic_pointer_cast<SignBlockEntity>(blockEntity) != NULL)
        {
            boost::shared_ptr<SignBlockEntity> sign = boost::dynamic_pointer_cast<SignBlockEntity>(blockEntity);
            for (int i = 0; i < 4; ++i)
            {
                std::wstring line = packet->getLines()[i].substr(0, 15);
                sign->SetMessage(i, line);
            }
            sign->SetVerified(false);
            sign->setCreatedByRestrictedPlayer(packet->isCreatedByRestrictedPlayer());
            sign->setChanged();
            level->sendBlockUpdated(pos, state, state, 3, true);
        }
    }
}
void ServerGamePacketListenerImpl::handleKeepAlive(boost::shared_ptr<ServerboundKeepAlivePacket> packet)
{
    if (packet->id == mKeepAliveId)
    {
        int elapsed = (int)(getMilliseconds() - mKeepAliveTime);
        mPlayer->latency = (mPlayer->latency * 3 + elapsed) / 4;
    }
}

void ServerGamePacketListenerImpl::handleVoice(boost::shared_ptr<ServerboundVoicePacket> packet)
{
    INetworkPlayer* sender = getNetworkPlayer();
    if (sender == NULL)
        return;

#if LCE_PLATFORM_PC
    // A separate budget per connection prevents one microphone from filling the
    // outgoing queues of every player in the room. Keep packet framing unchanged.
    static const unsigned int packetsPerSecond = []() {
        const char* value = std::getenv("LCE_VOICE_MAX_PACKETS_PER_SECOND");
        if (!value || !*value) return 75U;
        char* end = NULL;
        const unsigned long parsed = std::strtoul(value, &end, 10);
        return *end == 0 && parsed >= 1 && parsed <= 1000 ? static_cast<unsigned int>(parsed) : 75U;
    }();
    static const unsigned int bytesPerSecond = []() {
        const char* value = std::getenv("LCE_VOICE_MAX_BYTES_PER_SECOND");
        if (!value || !*value) return 16384U;
        char* end = NULL;
        const unsigned long parsed = std::strtoul(value, &end, 10);
        return *end == 0 && parsed >= 1024 && parsed <= 1048576 ? static_cast<unsigned int>(parsed) : 16384U;
    }();
    const uint64_t now = getMilliseconds();
    const double packetBurst = packetsPerSecond * 1.25;
    const double byteBurst = bytesPerSecond * 1.25;
    if (mVoiceLastRefill == 0)
    {
        mVoicePacketTokens = packetBurst;
        mVoiceByteTokens = byteBurst;
    }
    else if (now > mVoiceLastRefill)
    {
        const double elapsed = static_cast<double>(std::min<uint64_t>(now - mVoiceLastRefill, 1000));
        mVoicePacketTokens = std::min(packetBurst, mVoicePacketTokens + elapsed * packetsPerSecond / 1000.0);
        mVoiceByteTokens = std::min(byteBurst, mVoiceByteTokens + elapsed * bytesPerSecond / 1000.0);
    }
    mVoiceLastRefill = now;
    const double packetBytes = static_cast<double>(packet->Audio().size() + 8);
    if (mVoicePacketTokens < 1.0 || mVoiceByteTokens < packetBytes)
    {
        if (mVoiceLastWarning == 0 || now - mVoiceLastWarning >= 10000)
        {
            warn(L"Voice chat packet limit exceeded; dropping excess audio");
            mVoiceLastWarning = now;
        }
        return;
    }
    mVoicePacketTokens -= 1.0;
    mVoiceByteTokens -= packetBytes;
#endif

    const bool hasVoice = packet->HasVoice();
    const bool talking = hasVoice && packet->IsTalking() && !packet->Audio().empty()
                         && packet->Audio().size() <= 1024;
#if LCE_PLATFORM_PC
    NetworkPlayerLan* lanSender = dynamic_cast<NetworkPlayerLan*>(sender);
    if (lanSender != NULL)
        lanSender->SetVoiceStatus(hasVoice, talking);
#endif

    const unsigned char playerId = sender->GetSmallId();
    boost::shared_ptr<Packet> voice(new ClientboundVoicePacket(
        playerId, hasVoice, talking, talking ? packet->Audio() : std::vector<unsigned char>()));
    const std::vector<boost::shared_ptr<ServerPlayer> >* players = mServer->getPlayers()->getPlayers();
    for (std::vector<boost::shared_ptr<ServerPlayer> >::const_iterator it = players->begin(); it != players->end(); ++it)
    {
        const boost::shared_ptr<ServerPlayer>& target = *it;
        if (target == NULL || target == mPlayer || target->mConnection == NULL
            || target->mConnection->isDisconnected())
            continue;
        target->mConnection->send(voice);
    }
}

void ServerGamePacketListenerImpl::handlePlayerInfo(boost::shared_ptr<PlayerInfoPacket> packet)
{
    INetworkPlayer* sender = getNetworkPlayer();
    if ((sender == 0 || !sender->IsHost()) && !mPlayer->isModerator())
        return;

    boost::shared_ptr<ServerPlayer> target;
    for (std::vector<boost::shared_ptr<ServerPlayer> >::iterator it = mServer->getPlayers()->getPlayers()->begin();
         it != mServer->getPlayers()->getPlayers()->end(); ++it)
    {
        boost::shared_ptr<ServerPlayer> player = *it;
        if (player->mConnection->getNetworkPlayer() != 0
            && player->mConnection->getNetworkPlayer()->GetSmallId() == packet->mPlayerId)
        {
            target = player;
            break;
        }
    }

    if (!target)
        return;

    unsigned int privileges = target->getPlayerGamePrivilege(Player::ePlayerGamePrivilege_All);
    bool allowHostPrivileges = gApp.GetGameHostOption(eGameHostOption_TrustPlayers) != 0;
    bool allowPlayerPrivileges = gApp.GetGameHostOption(eGameHostOption_CheatsEnabled) != 0;

    if (target == mPlayer)
    {
        if (allowPlayerPrivileges)
        {
            if (Player::getPlayerGamePrivilege(privileges, Player::ePlayerGamePrivilege_CanToggleInvisible) != 0)
            {
                target->setPlayerGamePrivilege(
                    Player::ePlayerGamePrivilege_Invisible,
                    Player::getPlayerGamePrivilege(packet->mPrivileges, Player::ePlayerGamePrivilege_Invisible));
                target->setPlayerGamePrivilege(
                    Player::ePlayerGamePrivilege_Invulnerable,
                    Player::getPlayerGamePrivilege(packet->mPrivileges, Player::ePlayerGamePrivilege_Invulnerable));
            }

            if (Player::getPlayerGamePrivilege(privileges, Player::ePlayerGamePrivilege_CreativeMode) == 0)
            {
                if (Player::getPlayerGamePrivilege(privileges, Player::ePlayerGamePrivilege_CanToggleFly) != 0)
                    target->setPlayerGamePrivilege(
                        Player::ePlayerGamePrivilege_CanFly,
                        Player::getPlayerGamePrivilege(packet->mPrivileges, Player::ePlayerGamePrivilege_CanFly));
                if (Player::getPlayerGamePrivilege(privileges, Player::ePlayerGamePrivilege_CanToggleExhaustion) != 0)
                    target->setPlayerGamePrivilege(
                        Player::ePlayerGamePrivilege_ExhaustionDisabled,
                        Player::getPlayerGamePrivilege(packet->mPrivileges,
                                                       Player::ePlayerGamePrivilege_ExhaustionDisabled));
            }
        }
    }
    else
    {
        if (!allowHostPrivileges)
        {
            INetworkPlayer* targetNetworkPlayer = target->mConnection->getNetworkPlayer();
            if (targetNetworkPlayer != 0 && !targetNetworkPlayer->IsHost())
            {
                target->setPlayerGamePrivilege(
                    Player::ePlayerGamePrivilege_CannotMine,
                    Player::getPlayerGamePrivilege(packet->mPrivileges, Player::ePlayerGamePrivilege_CannotMine));
                target->setPlayerGamePrivilege(
                    Player::ePlayerGamePrivilege_CannotBuild,
                    Player::getPlayerGamePrivilege(packet->mPrivileges, Player::ePlayerGamePrivilege_CannotBuild));
                target->setPlayerGamePrivilege(
                    Player::ePlayerGamePrivilege_CannotAttackPlayers,
                    Player::getPlayerGamePrivilege(packet->mPrivileges,
                                                   Player::ePlayerGamePrivilege_CannotAttackPlayers));
                target->setPlayerGamePrivilege(
                    Player::ePlayerGamePrivilege_CannotAttackAnimals,
                    Player::getPlayerGamePrivilege(packet->mPrivileges,
                                                   Player::ePlayerGamePrivilege_CannotAttackAnimals));
                target->setPlayerGamePrivilege(
                    Player::ePlayerGamePrivilege_CanUseDoorsAndSwitches,
                    Player::getPlayerGamePrivilege(packet->mPrivileges,
                                                   Player::ePlayerGamePrivilege_CanUseDoorsAndSwitches));
                target->setPlayerGamePrivilege(
                    Player::ePlayerGamePrivilege_CanUseContainers,
                    Player::getPlayerGamePrivilege(packet->mPrivileges, Player::ePlayerGamePrivilege_CanUseContainers));
            }
        }

        if (sender != 0 && sender->IsHost())
        {
            if (allowPlayerPrivileges)
            {
                target->setPlayerGamePrivilege(
                    Player::ePlayerGamePrivilege_CanToggleInvisible,
                    Player::getPlayerGamePrivilege(packet->mPrivileges,
                                                   Player::ePlayerGamePrivilege_CanToggleInvisible));
                target->setPlayerGamePrivilege(
                    Player::ePlayerGamePrivilege_CanToggleFly,
                    Player::getPlayerGamePrivilege(packet->mPrivileges, Player::ePlayerGamePrivilege_CanToggleFly));
                target->setPlayerGamePrivilege(
                    Player::ePlayerGamePrivilege_CanToggleExhaustion,
                    Player::getPlayerGamePrivilege(packet->mPrivileges,
                                                   Player::ePlayerGamePrivilege_CanToggleExhaustion));
                target->setPlayerGamePrivilege(
                    Player::ePlayerGamePrivilege_CanTeleport,
                    Player::getPlayerGamePrivilege(packet->mPrivileges, Player::ePlayerGamePrivilege_CanTeleport));
            }
            target->setPlayerGamePrivilege(
                Player::ePlayerGamePrivilege_Op,
                Player::getPlayerGamePrivilege(packet->mPrivileges, Player::ePlayerGamePrivilege_Op));
        }
    }

    mServer->getPlayers()->broadcastAll(boost::shared_ptr<Packet>(new PlayerInfoPacket(target)));
}
void ServerGamePacketListenerImpl::handlePlayerAbilities(boost::shared_ptr<ServerboundPlayerAbilitiesPacket> packet)
{
    mPlayer->mAbilities.mFlying = packet->isFlying() && (mPlayer->mAbilities.mMayfly || mPlayer->isAllowedToFly());
}

int ServerGamePacketListenerImpl::getRequestedViewDistance() const
{
    return mRequestedViewDistance;
}

bool ServerGamePacketListenerImpl::usesWideCoordinates()
{
    return mWideCoordinates;
}

void ServerGamePacketListenerImpl::handleCustomPayload(boost::shared_ptr<ServerboundCustomPayloadPacket> packet)
{
    std::wstring identifier = packet->getIdentifier();
    if (identifier == LecternBlock::PageMessage)
    {
        auto data = packet->getData();
        if (data.length != 4 * sizeof(int) || !data.data || mPlayer->isSpectator()
            || !mPlayer->isAllowedToUse(Blocks::lectern))
            return;
        ByteArrayInputStream bytes(data);
        DataInputStream input(&bytes);
        const int x = input.readInt();
        const int y = input.readInt();
        const int z = input.readInt();
        const int page = input.readInt();
        bytes.reset();
        input.close();

        auto* level = mPlayer->getLevel();
        const BlockPos pos(x, y, z);
        if (level && !level->isOutsideBuildHeight(pos) && mPlayer->distanceToSqr(pos) <= 64
            && level->hasChunkAt(pos) && level->mayInteract(mPlayer, pos, Blocks::lectern))
            static_cast<LecternBlock*>(Blocks::lectern)->turnPage(level, pos, page);
        return;
    }
    if (ServerboundCustomPayloadPacket::CUSTOM_BOOK_PACKET == identifier)
    {
        ByteArrayInputStream bytes(packet->getData());
        DataInputStream input(&bytes);
        not_null_ptr<ItemInstance> book = input.readItem();
        if (book->isEmpty())
        {
            bytes.reset();
            input.close();
            return;
        }
        if (!WritableBookItem::makeSureTagIsValid(book->getTag()))
        {
            bytes.reset();
            input.close();
            return;
        }
        not_null_ptr<ItemInstance> held = mPlayer->getMainHandItem();
        if (held->isEmpty())
        {
            bytes.reset();
            input.close();
            return;
        }
        if (book->getItem() == Items::writableBook && book->getItem() == held->getItem())
        {
            CompoundTag* bookTag = book->getTag()->copy();
            held->addTagElement(WrittenBookItem::TAG_PAGES,
                                bookTag->getList(WrittenBookItem::TAG_PAGES, Tag::TAG_STRING));
            held->getTag()->putString(WrittenBookItem::TAG_OWNER_UUID,
                                      bookTag->getString(WrittenBookItem::TAG_OWNER_UUID));
            held->getTag()->putByte(WrittenBookItem::TAG_CREATED_BY_RESTRICTED_PLAYER,
                                    bookTag->getByte(WrittenBookItem::TAG_CREATED_BY_RESTRICTED_PLAYER));
            held->getTag()->putByte(WrittenBookItem::TAG_CREATED_BY_HOST,
                                    bookTag->getByte(WrittenBookItem::TAG_CREATED_BY_HOST));
        }
        bytes.reset();
        input.close();
    }
    else if (ServerboundCustomPayloadPacket::CUSTOM_BOOK_SIGN_PACKET == identifier)
    {
        ByteArrayInputStream bytes(packet->getData());
        DataInputStream input(&bytes);
        {
            not_null_ptr<ItemInstance> book = input.readItem();
            if (book->isEmpty())
            {
                bytes.reset();
                input.close();
                return;
            }
            if (!WrittenBookItem::makeSureTagIsValid(book->getTag()))
            {
                bytes.reset();
                input.close();
                return;
            }
            not_null_ptr<ItemInstance> held = mPlayer->getMainHandItem();
            if (held->isEmpty())
            {
                bytes.reset();
                input.close();
                return;
            }
            if (book->getItem() == Items::writableBook && held->getItem() == Items::writableBook)
            {
                not_null_ptr<ItemInstance> signedBook(new ItemInstance(Items::writtenBook));
                signedBook->addTagElement(WrittenBookItem::TAG_AUTHOR, new StringTag(mPlayer->getName()));
                signedBook->addTagElement(WrittenBookItem::TAG_TITLE,
                                          new StringTag(book->getTag()->getString(WrittenBookItem::TAG_TITLE)));
                Tag* pages = book->getTag()->getList(WrittenBookItem::TAG_PAGES, Tag::TAG_STRING)->copy();
                signedBook->addTagElement(WrittenBookItem::TAG_PAGES, pages);
                mPlayer->setItemInHand(InteractionHand::eInteractionHand_MainHand, signedBook);
                signedBook->getTag()->putString(WrittenBookItem::TAG_OWNER_UUID,
                                                book->getTag()->getString(WrittenBookItem::TAG_OWNER_UUID));
                signedBook->getTag()->putByte(
                    WrittenBookItem::TAG_CREATED_BY_RESTRICTED_PLAYER,
                    book->getTag()->getByte(WrittenBookItem::TAG_CREATED_BY_RESTRICTED_PLAYER));
                signedBook->getTag()->putByte(WrittenBookItem::TAG_CREATED_BY_HOST,
                                              book->getTag()->getByte(WrittenBookItem::TAG_CREATED_BY_HOST));
            }
        }
        bytes.reset();
        input.close();
    }
    else if (ServerboundCustomPayloadPacket::TRADER_SELECTION_PACKET == identifier)
    {
        ByteArrayInputStream bytes(packet->getData());
        DataInputStream input(&bytes);
        int selection = input.readInt();
        bytes.reset();
        input.close();
        AbstractContainerMenu* menu = mPlayer->mContainerMenu;
        if (menu != NULL && dynamic_cast<MerchantMenu*>(menu) != NULL)
            static_cast<MerchantMenu*>(menu)->setSelectionHint(selection);
    }
    else if (ServerboundCustomPayloadPacket::SET_ADVENTURE_COMMAND_PACKET == identifier)
    {
        if (mServer->isCommandBlockEnabled() && mPlayer->hasPermission(eGameCommand_Effect))
            mPlayer.operator->();
    }
    else if (ServerboundCustomPayloadPacket::SET_BEACON_PACKET == identifier)
    {
        AbstractContainerMenu* menu = mPlayer->mContainerMenu;
        if (menu != NULL)
        {
            if (dynamic_cast<BeaconMenu*>(menu) != NULL)
            {
                ByteArrayInputStream bytes(packet->getData());
                DataInputStream input(&bytes);
                int primary = input.readInt();
                int secondary = input.readInt();
                bytes.reset();
                input.close();
                BeaconMenu* beaconMenu = static_cast<BeaconMenu*>(mPlayer->mContainerMenu);
                Slot* payment = beaconMenu->getSlot(0);
                if (payment->hasItem())
                {
                    payment->remove(1);
                    boost::shared_ptr<Container> beacon = beaconMenu->getBeaconContainer();
                    beacon->setContainerData(1, primary);
                    beacon->setContainerData(2, secondary);
                    beacon->setChanged();
                }
            }
        }
    }
    else if (ServerboundCustomPayloadPacket::SET_ITEM_NAME_PACKET == identifier)
    {
        NameItemOnAnvil(packet, false);
    }
    else if (ServerboundCustomPayloadPacket::SET_RENAME_ITEM_PACKET == identifier)
    {
        NameItemOnAnvil(packet, true);
    }
    else if (ServerboundCustomPayloadPacket::VIEW_DISTANCE_PACKET == identifier)
    {
        ByteArrayInputStream bytes(packet->getData());
        DataInputStream input(&bytes);
        mRequestedViewDistance = Mth::clamp(input.readInt(), static_cast<int>(VideoSettings::RENDER_DISTANCE_MIN),
                                            static_cast<int>(VideoSettings::RENDER_DISTANCE_MAX));
        bytes.reset();
        input.close();
        if (mPlayer != NULL && mPlayer->getLevel() != NULL)
            mPlayer->getLevel()->getChunkMap()->updatePlayerViewDistance(mPlayer);
    }
    else if (ServerboundCustomPayloadPacket::PACK_PACKET == identifier)
    {
        mPackSender.handle(packet->getData());
    }
    else if (ServerboundCustomPayloadPacket::LEADERBOARD_PACKET == identifier)
    {
        ByteArrayInputStream bytes(packet->getData());
        DataInputStream input(&bytes);
        const int board = input.readByte();
        const bool aroundMe = input.readByte() != 0;
        const int startRank = input.readInt();
        const int count = Mth::clamp(input.readInt(), 0, LEADERBOARD_MAX_ROWS);
        bytes.reset();
        input.close();
        sendLeaderboard(board, aroundMe, startRank < 1 ? 1u : static_cast<unsigned int>(startRank),
                        static_cast<unsigned int>(count));
    }
    else if (ServerboundCustomPayloadPacket::PICK_ITEM_PACKET == identifier)
    {
        const auto data = packet->getData();
        const unsigned int headerSize = 7; // item ID, count, aux and NBT length
        if (mPlayer->isSpectator() || !data.data || data.length < headerSize)
            return;
        const auto readShortAt = [&](unsigned int index) {
            return static_cast<short>((data.data[index] << 8) | data.data[index + 1]);
        };
        const int id = readShortAt(0);
        const int nbtSize = readShortAt(5);
        const unsigned int count = data.data[2];
        const unsigned int encodedSize = headerSize + static_cast<unsigned int>(std::max(0, nbtSize));
        if (id < 0 || count == 0 || nbtSize < -1 || data.length < encodedSize)
            return;
        // Older LCE clients sent the full zero-filled stream allocation.
        if (std::any_of(data.data + encodedSize, data.data + data.length, [](unsigned char byte) { return byte != 0; }))
            return;
        auto* itemType = Item::byId(id);
        if (itemType == NULL || Item::getId(itemType) != id)
            return;
        not_null_ptr<ItemInstance> item(new ItemInstance(itemType, count, readShortAt(3)));
        if (count > static_cast<unsigned int>(item->getMaxStackSize()))
            return;
        if (nbtSize >= 0)
        {
            CompoundTag* tag = NbtIo::readChecked({data.data + headerSize, static_cast<unsigned int>(nbtSize)});
            if (tag == NULL)
                return;
            if (tag->contains(BlockItem::BLOCK_ENTITY_TAG, Tag::TAG_COMPOUND))
            {
                auto* blockData = tag->getCompound(BlockItem::BLOCK_ENTITY_TAG);
                blockData->remove(L"x");
                blockData->remove(L"y");
                blockData->remove(L"z");
            }
            item->setTag(tag);
        }
        mPlayer->mInventory->setPickedItem(item);
    }
}
void ServerGamePacketListenerImpl::sendLeaderboard(int board, bool aroundMe, unsigned int startRank,
                                                   unsigned int count)
{
    if (mPlayer == NULL)
        return;
    std::vector<LeaderboardSavedData::Ranked> rows;
    unsigned int total = 0;
    boost::shared_ptr<LeaderboardSavedData> data = LeaderboardSavedData::get();
    if (data)
        total = data->query(board, aroundMe, mPlayer->getXuid().toString(), startRank, count, rows);

    ByteArrayOutputStream bytes;
    DataOutputStream output(&bytes);
    output.writeByte(static_cast<unsigned char>(board));
    output.writeInt(static_cast<int>(total));
    output.writeShort(static_cast<short>(rows.size()));
    const int columns = LeaderboardBoards::ColumnCount(board);
    for (size_t i = 0; i < rows.size(); ++i)
    {
        output.writeInt(static_cast<int>(rows[i].rank));
        output.writeUTF(rows[i].row->name);
        output.writeUTF(rows[i].row->id);
        output.writeByte(static_cast<unsigned char>(columns));
        for (int column = 0; column < columns; ++column)
            output.writeInt(static_cast<int>(rows[i].row->values[board][column]));
    }
    send(boost::shared_ptr<Packet>(
        new ClientboundCustomPayloadPacket(ClientboundCustomPayloadPacket::LEADERBOARD_PACKET, bytes.toByteArray())));
}

void ServerGamePacketListenerImpl::handleCraftItem(boost::shared_ptr<CraftItemPacket> packet)
{
    if (packet->mStackedItems.empty() && packet->mItemIds.empty())
        return;

    auto* menu = mPlayer->mContainerMenu;
    if (!menu)
        return;
    if (!menu->stillValid(mPlayer))
    {
        mPlayer->refreshContainer(menu);
        return;
    }
    if (packet->mCraftType >= Recipes::eRecipeCategory_Reserved || packet->mStackedItems.size() > 64
        || packet->mItemIds.size() > 9 || (!packet->mItemIds.empty() && !packet->mStackedItems.empty()))
    {
        mPlayer->refreshContainer(mPlayer->mContainerMenu);
        return;
    }
    const bool atTable = dynamic_cast<CraftingMenu*>(menu) != NULL || dynamic_cast<FireworksMenu*>(menu) != NULL;
    const auto category = static_cast<Recipes::ERecipeCategory>(packet->mCraftType);
    auto* registry = Recipes::getInstance()->getRecipes(category);
    auto* requirements = Recipes::getInstance()->getRecipeIngredientsArray(category);
    for (const auto& request : packet->mStackedItems)
    {
        if (request.first < 0 || static_cast<size_t>(request.first) >= registry->size()
            || (!atTable && requirements[request.first].requiresCraftingTable))
        {
            mPlayer->refreshContainer(menu);
            return;
        }
    }
    if (!atTable && packet->mItemIds.size() > 4)
    {
        mPlayer->refreshContainer(menu);
        return;
    }
    boost::shared_ptr<ItemInstance> craftedItem;
    if (packet->mStackedItems.size() == 1 && packet->mStackedItems[0].second == -1)
    {
        craftedItem = mPlayer->mGameMode->handleCraftItem(packet->mStackedItems[0].first, packet->mCraftType, mPlayer);
    }
    else if (packet->mItemIds.empty())
    {
        craftedItem = mPlayer->mGameMode->handleStackedCraftItem(packet->mStackedItems, packet->mCraftType, mPlayer);
    }
    else
    {
        craftedItem = mPlayer->mGameMode->handleCustomCraftItem(packet->mItemIds, mPlayer);
    }

    if (craftedItem && !craftedItem->isEmpty())
    {
        mPlayer->mIsChangingQuantityOnly = true;
        menu->broadcastChanges();
        mPlayer->mIsChangingQuantityOnly = false;
    }
    // Correct speculative changes even when the server succeeded with a
    // different set of stacks. Changed-slot updates alone would miss slots
    // debited by the prediction but left untouched by the server.
    mPlayer->refreshContainer(menu);
}
void ServerGamePacketListenerImpl::handleTradeItem(boost::shared_ptr<TradeItemPacket> packet)
{
    if (mPlayer->mContainerMenu->m_containerId != packet->containerId)
        return;

    auto* menu = dynamic_cast<MerchantMenu*>(mPlayer->mContainerMenu);
    if (!menu || !menu->stillValid(mPlayer))
        return;

    MerchantRecipeList* offers = menu->getMerchant()->getOffers(mPlayer);
    if (offers == 0)
        return;

    unsigned int itemIndex = packet->itemIndex;
    if (itemIndex >= (unsigned int)offers->size())
        return;

    MerchantRecipe* recipe = offers->at(itemIndex);
    if (offers->isLocked(recipe) || recipe->isDeprecated())
    {
        mPlayer->sendTradeOffers();
        return;
    }

    not_null_ptr<ItemInstance> buyA = recipe->getBuyAItem();
    not_null_ptr<ItemInstance> buyB = recipe->getBuyBItem();
    int buyACount = mPlayer->mInventory->countMatches(buyA);
    int buyBCount = mPlayer->mInventory->countMatches(buyB);
    const int requiredA = buyA->getCount() + (buyA->sameItem(buyB) ? buyB->getCount() : 0);
    if (buyA->isEmpty() || requiredA > buyACount || (!buyB->isEmpty() && buyB->getCount() > buyBCount))
    {
        mPlayer->refreshContainer(menu);
        mPlayer->sendTradeOffers();
        return;
    }

    mPlayer->mInventory->removeResources(buyA);
    mPlayer->mInventory->removeResources(buyB);

    not_null_ptr<ItemInstance> sell = recipe->getSellItem()->copy();
    mPlayer->awardStat(GenericStats::itemsBought(sell->getItem()), GenericStats::param_itemsBought(sell));
    if (!mPlayer->mInventory->add(sell))
        mPlayer->drop(sell, false);
    menu->getMerchant()->notifyTrade(recipe);
    menu->slotsChanged();
    mPlayer->refreshContainer(menu);
    mPlayer->sendTradeOffers();
}
void ServerGamePacketListenerImpl::handleDebugOptions(boost::shared_ptr<DebugOptionsPacket> packet)
{
    mPlayer->mDebugOptions = packet->options;
}
void ServerGamePacketListenerImpl::handleTexture(boost::shared_ptr<TexturePacket> packet)
{
    if (packet->length != 0)
    {
        gApp.AddMemoryTextureFile(packet->textureName, packet->data, packet->length);
        mServer->mConnection->handleTextureReceived(packet->textureName);
        return;
    }

    unsigned char* data = 0;
    unsigned int length = 0;
    gApp.GetMemFileDetails(packet->textureName, &data, &length);
    if (length == 0)
        mNames.push_back(packet->textureName);
    else
        send(boost::shared_ptr<TexturePacket>(new TexturePacket(packet->textureName, data, length)));
}
void ServerGamePacketListenerImpl::handleTextureAndGeometry(boost::shared_ptr<TextureAndGeometryPacket> packet)
{
    if (packet->length == 0)
    {
        unsigned char* data = 0;
        unsigned int length = 0;
        gApp.GetMemFileDetails(packet->textureName, &data, &length);
        DLCSkinFile* skinFile = static_cast<DLCSkinFile*>(gApp.mDLCManager.getSkinFile(packet->textureName));
        if (length != 0)
        {
            if (skinFile != 0)
            {
                send(boost::shared_ptr<TextureAndGeometryPacket>(
                    new TextureAndGeometryPacket(packet->textureName, data, length, skinFile)));
            }
            else
            {
                std::vector<SKIN_BOX*>* boxes = gApp.GetAdditionalSkinBoxes(packet->geometryId);
                _SkinAdjustments adjustments = gApp.GetSkinAdjustments(packet->geometryId);
                send(boost::shared_ptr<TextureAndGeometryPacket>(
                    new TextureAndGeometryPacket(packet->textureName, data, length, boxes, adjustments)));
            }
        }
        else
        {
            mNames.push_back(packet->textureName);
        }
    }
    else
    {
        gApp.AddMemoryTextureFile(packet->textureName, packet->data, packet->length);
        if (packet->additionalBoxCount != 0)
            gApp.SetAdditionalSkinBoxes(packet->geometryId, packet->additionalBoxes, packet->additionalBoxCount,
                                        packet->skinAdjustments);
        gApp.SetSkinAdjustments(packet->geometryId, packet->skinAdjustments);
        mPlayer->setCustomSkin(packet->geometryId);
        mServer->mConnection->handleTextureAndGeometryReceived(packet->textureName);
    }
}
void ServerGamePacketListenerImpl::handleTextureChange(boost::shared_ptr<TextureChangePacket> packet)
{
    if (packet->mChangeType == TextureChangePacket::eTextureChangeType_Skin)
        mPlayer->setCustomSkin(CMinecraftApp::getSkinIdFromPath(packet->mTextureName));
    else if (packet->mChangeType == TextureChangePacket::eTextureChangeType_Cape)
        mPlayer->setCustomCape(Player::getCapeIdFromPath(packet->mTextureName));

    if (!packet->mTextureName.empty() && packet->mTextureName.substr(0, 3).compare(L"def") != 0
        && !gApp.IsFileInMemoryTextures(packet->mTextureName))
    {
        if (mServer->mConnection->addPendingTextureRequest(packet->mTextureName))
            send(boost::shared_ptr<Packet>(new TexturePacket(packet->mTextureName, 0, 0)));
    }
    else if (!packet->mTextureName.empty() && gApp.IsFileInMemoryTextures(packet->mTextureName))
    {
        gApp.AddMemoryTextureFile(packet->mTextureName, 0, 0);
    }

    boost::shared_ptr<Entity> player = mPlayer;
    mServer->getPlayers()->broadcastAll(
        boost::shared_ptr<Packet>(new TextureChangePacket(player, packet->mChangeType, packet->mTextureName)),
        mPlayer->mDimension);
}
void ServerGamePacketListenerImpl::handleTextureAndGeometryChange(
    boost::shared_ptr<TextureAndGeometryChangePacket> packet)
{
    mPlayer->setCustomSkin(CMinecraftApp::getSkinIdFromPath(packet->geometryName));

    bool requestGeometry = !packet->geometryName.empty() && packet->geometryName.substr(0, 3).compare(L"def") != 0
                           && !gApp.IsFileInMemoryTextures(packet->geometryName);
    if (requestGeometry)
    {
        if (mServer->mConnection->addPendingTextureRequest(packet->geometryName))
            send(boost::shared_ptr<TextureAndGeometryPacket>(new TextureAndGeometryPacket(packet->geometryName, 0, 0)));
    }
    else if (!packet->geometryName.empty() && gApp.IsFileInMemoryTextures(packet->geometryName))
    {
        gApp.AddMemoryTextureFile(packet->geometryName, 0, 0);
        mPlayer->setCustomSkin(packet->geometryId);
    }

    boost::shared_ptr<Entity> player = mPlayer;
    mServer->getPlayers()->broadcastAll(
        boost::shared_ptr<Packet>(new TextureAndGeometryChangePacket(player, packet->geometryName)),
        mPlayer->mDimension);
}
void ServerGamePacketListenerImpl::handleServerSettingsChanged(boost::shared_ptr<ServerSettingsChangedPacket> packet)
{
    if (packet->mSetting == 1)
    {
        INetworkPlayer* networkPlayer = getNetworkPlayer();
        if ((networkPlayer != 0 && networkPlayer->IsHost()) || mPlayer->isModerator())
        {
            const eGameHostOption options[] = {eGameHostOption_FireSpreads,         eGameHostOption_TNT,
                                               eGameHostOption_MobGriefing,         eGameHostOption_KeepInventory,
                                               eGameHostOption_DoMobSpawning,       eGameHostOption_DoMobLoot,
                                               eGameHostOption_DoTileDrops,         eGameHostOption_DoDaylightCycle,
                                               eGameHostOption_NaturalRegeneration, eGameHostOption_DoWeatherCycle,
                                               eGameHostOption_ImmediateRespawn};
            for (unsigned int i = 0; i < sizeof(options) / sizeof(options[0]); ++i)
                gApp.SetGameHostOption(options[i], gApp.GetGameHostOption(packet->mValue, options[i]));

            unsigned int value = gApp.GetGameHostOption(eGameHostOption_All);
            mServer->getPlayers()->broadcastAll(boost::shared_ptr<Packet>(new ServerSettingsChangedPacket(1, value)));
            CGameNetworkManager::sInstance.UpdateAndSetGameSessionData(0);
        }
        return;
    }

    INetworkPlayer* networkPlayer = getNetworkPlayer();
    if (networkPlayer == 0 || !networkPlayer->IsHost())
        return;
    if (packet->mSetting == ServerSettingsChangedPacket::eSetting_HostPrivileges)
    {
        const unsigned int enabled = packet->mValue != 0 ? 1 : 0;
        gApp.SetGameHostOption(eGameHostOption_CheatsEnabled, enabled);
        gApp.SetGameHostOption(eGameHostOption_HostCanFly, enabled);
        gApp.SetGameHostOption(eGameHostOption_HostCanChangeHunger, enabled);
        gApp.SetGameHostOption(eGameHostOption_HostCanBeInvisible, enabled);
        if (enabled != 0)
        {
            DisableAchievements();
        }
        else
        {
            gApp.SetGameHostOption(eGameHostOption_KeepInventory, 0);
            gApp.SetGameHostOption(eGameHostOption_ImmediateRespawn, 0);
            gApp.SetGameHostOption(eGameHostOption_MobGriefing, 1);
            gApp.SetGameHostOption(eGameHostOption_DoMobSpawning, 1);
            gApp.SetGameHostOption(eGameHostOption_DoDaylightCycle, 1);
        }
    }
    else if (packet->mSetting == ServerSettingsChangedPacket::eSetting_DefaultGameMode)
    {
        const GameType* gameType = GameType::byId(static_cast<int>(packet->mValue));
        if (gameType == NULL || gameType->getId() > GameType::ADVENTURE->getId())
            return;
        DefaultGameModeCommand::doSetGameType(gameType);
        gApp.SetGameHostOption(eGameHostOption_GameType, gameType->getId());
        if (gameType == GameType::CREATIVE)
            DisableAchievements();
    }
    else
    {
        return;
    }
    mServer->getPlayers()->broadcastAll(boost::shared_ptr<Packet>(new ServerSettingsChangedPacket(
        ServerSettingsChangedPacket::eSetting_HostOptions, gApp.GetGameHostOption(eGameHostOption_All))));
    CGameNetworkManager::sInstance.UpdateAndSetGameSessionData(0);
}

void ServerGamePacketListenerImpl::DisableAchievements()
{
    gApp.SetGameHostOption(eGameHostOption_HasBeenInCreative, 1);
    for (unsigned int index = 0; index < mServer->mLevels.length; ++index)
        if (mServer->mLevels.data[index] != NULL)
            mServer->mLevels.data[index]->getLevelData()->setHasBeenInCreative(true);
}
void ServerGamePacketListenerImpl::handleKickPlayer(boost::shared_ptr<KickPlayerPacket> packet)
{
    INetworkPlayer* networkPlayer = getNetworkPlayer();
    if ((networkPlayer != 0 && networkPlayer->IsHost()) || mPlayer->isModerator())
        mServer->getPlayers()->kickPlayerByShortId(packet->reason);
}
void ServerGamePacketListenerImpl::handleGameCommand(boost::shared_ptr<GameCommandPacket> packet)
{
    gMinecraftServer->getCommandDispatcher()->performCommand(mPlayer, packet->command, packet->data);
}

void ServerGamePacketListenerImpl::handleVote(boost::shared_ptr<VotePacket> packet)
{
    if (packet->voteableId >= -1 && packet->voteableId < 5)
    {
        Voteable* voteable = mServer->mMasterGameMode->mVoteables->getVoteable(packet->voteableId);
        if (voteable != 0)
        {
            voteable->getVote(packet->playerId, packet->voteId);
            voteable->setVoteAndSync(packet->playerId, packet->voteId, packet->vote);
            if (packet->voteableId == 1)
                mServer->mMasterGameMode->OnKickReqested(packet->playerId, packet->voteId);
        }
    }
}
void ServerGamePacketListenerImpl::handlePlayerReady(boost::shared_ptr<PlayerReadyPacket> packet)
{
    mServer->mMasterGameMode->SetPlayerReady(packet->mPlayerId, packet->mReady);
}
void ServerGamePacketListenerImpl::handleDisconnect(boost::shared_ptr<DisconnectPacket> packet)
{
    mServer->getPlayers()->removePlayerFromReceiving(mPlayer, true, 0);
    mConnection->close(DisconnectPacket::eDisconnectReason_Quit);
}
void ServerGamePacketListenerImpl::handleGameMode(boost::shared_ptr<GameModePacket> packet)
{
    switch (packet->GetMessage())
    {
    case GameModePacket::eMessage_Follow:
    {
        GameModePacket::FollowData data;
        packet->ReadPacket(data);
        gMinecraftServer->mMasterGameMode->OnFollow(mPlayer, data.follow, data.teleport);
        break;
    }
    case GameModePacket::eMessage_StartSpectating:
        gMinecraftServer->mMasterGameMode->OnStartSpectating(mPlayer);
        break;
    case GameModePacket::eMessage_FinishedLoadingLocally:
        gMinecraftServer->mMasterGameMode->PlayerFinishedLoadingLocally();
        break;
    }
}
void ServerGamePacketListenerImpl::handleClientboundSetPlayerTeamPacket(
    boost::shared_ptr<ClientboundSetPlayerTeamPacket> packet)
{
}
void ServerGamePacketListenerImpl::handleSoundEvent(boost::shared_ptr<ClientboundSoundPacket> packet)
{
    (gMinecraftServer == NULL ? NULL : gMinecraftServer->mPlayers)
        ->broadcast(mPlayer, packet->getX(), packet->getY(), packet->getZ(), 30.0, mPlayer->mDimension, packet);
}

void ServerGamePacketListenerImpl::onDisconnect(DisconnectPacket::eDisconnectReason, void*)
{
    EnterCriticalSection(&mDisconnectMutex);
    if (!mDisconnected)
    {
        if (!mUseAltLeaveMessage)
        {
            PlayerList* players = gMinecraftServer == NULL ? NULL : gMinecraftServer->mPlayers;
            players->broadcastAll(boost::shared_ptr<ClientboundChatPacket>(new ClientboundChatPacket(
                mPlayer->getName(), ClientboundChatPacket::eChatPacketMessage_PlayerLeft, -1)));
        }
        else
        {
            PlayerList* players = gMinecraftServer == NULL ? NULL : gMinecraftServer->mPlayers;
            players->broadcastAll(boost::shared_ptr<ClientboundChatPacket>(new ClientboundChatPacket(
                mPlayer->getName(), ClientboundChatPacket::eChatPacketMessage_PlayerKicked, -1)));
        }
        mPlayer->disconnect();
        PlayerList* players = gMinecraftServer == NULL ? NULL : gMinecraftServer->mPlayers;
        players->remove(mPlayer);
        mDisconnected = true;
    }
    LeaveCriticalSection(&mDisconnectMutex);
}

uint64_t ServerGamePacketListenerImpl::getMilliseconds()
{
    return System::processTimeInMilliSecs();
}

void ServerGamePacketListenerImpl::NameItemOnAnvil(const boost::shared_ptr<ServerboundCustomPayloadPacket>& packet,
                                                   bool censored)
{
    AnvilMenu* menu = dynamic_cast<AnvilMenu*>(mPlayer->mContainerMenu);
    if (menu != 0)
    {
        arrayWithLength<unsigned char> data = packet->getData();
        if (data.length != 0 && data.data != 0)
        {
            ByteArrayInputStream bytes(data);
            DataInputStream input(&bytes);
            std::wstring name = input.readUTF();
            input.close();
            if (name.length() < 31)
                menu->setItemName(name, censored);
            bytes.mBuffer.data = NULL;
            bytes.mBuffer.length = 0;
            bytes.mCount = 0;
            bytes.mMark = 0;
            bytes.mPosition = 0;
        }
        else
        {
            menu->setItemName(L"", false);
        }
    }
}

void ServerGamePacketListenerImpl::handleTextureReceived(const std::wstring& name)
{
    std::vector<std::wstring>::iterator request = std::find(mNames.begin(), mNames.end(), name);
    if (request == mNames.end())
        return;

    unsigned char* data = 0;
    unsigned int length = 0;
    gApp.GetMemFileDetails(name, &data, &length);
    if (length != 0)
    {
        send(boost::shared_ptr<Packet>(new TexturePacket(name, data, length)));
        mNames.erase(request);
    }
}

void ServerGamePacketListenerImpl::handleTextureAndGeometryReceived(const std::wstring& name)
{
    std::vector<std::wstring>::iterator request = std::find(mNames.begin(), mNames.end(), name);
    if (request == mNames.end())
        return;

    unsigned char* data = 0;
    unsigned int length = 0;
    gApp.GetMemFileDetails(name, &data, &length);
    DLCSkinFile* skinFile = static_cast<DLCSkinFile*>(gApp.mDLCManager.getSkinFile(name));
    if (length == 0)
        return;

    if (skinFile != 0)
    {
        send(boost::shared_ptr<TextureAndGeometryPacket>(new TextureAndGeometryPacket(name, data, length, skinFile)));
    }
    else
    {
        unsigned int skinId = CMinecraftApp::getSkinIdFromPath(name);
        std::vector<SKIN_BOX*>* boxes = gApp.GetAdditionalSkinBoxes(skinId);
        _SkinAdjustments adjustments = gApp.GetSkinAdjustments(skinId);
        send(boost::shared_ptr<TextureAndGeometryPacket>(
            new TextureAndGeometryPacket(name, data, length, boxes, adjustments)));
    }
    mNames.erase(request);
}

bool ServerGamePacketListenerImpl::isDisconnected()
{
    return mDisconnected;
}

bool ServerGamePacketListenerImpl::isGuest()
{
    if (mConnection->m_socket == 0)
        return false;

    INetworkPlayer* networkPlayer = mConnection->m_socket->getPlayer();
    return networkPlayer != 0 && networkPlayer->IsGuest();
}

Connection* ServerGamePacketListenerImpl::getConnection()
{
    return mConnection;
}

INetworkPlayer* getNetworkPlayerFromIndex(int index)
{
    PlayerList* playerList = gMinecraftServer == 0 ? 0 : gMinecraftServer->mPlayers;
    std::vector<boost::shared_ptr<ServerPlayer> >* players = playerList->getPlayers();
    std::vector<boost::shared_ptr<ServerPlayer> >::iterator it = players->begin();
    while (it != players->end())
    {
        boost::shared_ptr<ServerPlayer>& player = *it;
        if (player->mPlayerIndex == index)
            return player->mConnection->getNetworkPlayer();
        ++it;
    }
    return 0;
}
