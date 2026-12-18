#include "game/command/chat/CameraChatCommand.hpp"

#include "game/command/CommandArguments.hpp"
#include "game/core/GameType.hpp"
#include "game/core/Minecraft.hpp"
#include "game/core/MasterGameMode.hpp"
#include "game/network/INetworkPlayer.hpp"
#include "game/network/ServerGamePacketListenerImpl.hpp"
#include "game/server/MinecraftServer.hpp"
#include "game/server/ServerPlayer.hpp"

CameraChatCommand::CameraChatCommand()
    : ChatCommand(L"camera", L"<on|off> [player] | <save|load> <1-9> | <speed|fov|smooth|looksmooth> <value> | <follow|pov> <player|off>",
                  L"on|off|save|load|speed|fov|smooth|looksmooth|follow|pov targets", ePermission_Everyone)
{
}

bool CameraChatCommand::run(const CommandSource& source, const Words& words)
{
    if (words.size() >= 2)
    {
        const std::wstring action = CommandArguments::Lower(words[1]);
        if (action == L"save" || action == L"load")
        {
            if (!source.player || !source.player->isCameraOperator())
            {
                Fail(source, L"Enable camera mode before saving or loading a view.");
                return true;
            }
            int slot;
            if (words.size() != 3 || !CommandArguments::ParseInt(words[2], 1, 9, &slot))
                return false;
            ServerPlayer::CameraView& view = source.player->mCameraViews[slot - 1];
            if (action == L"save")
            {
                view.valid = true;
                view.dimension = source.player->mDimension;
                view.x = source.player->mX;
                view.y = source.player->mY;
                view.z = source.player->mZ;
                view.yaw = source.player->mYRot;
                view.pitch = source.player->mXRot;
                Tell(source, L"Camera view saved: " + words[2]);
            }
            else if (!view.valid || view.dimension != source.player->mDimension)
                Fail(source, L"No camera view in this slot for the current map/dimension.");
            else
            {
                // Preserve yaw/pitch order; ServerPlayer::teleportTo swaps these arguments.
                source.player->mConnection->teleport(view.x, view.y, view.z, view.yaw, view.pitch, true, true);
                Tell(source, L"Camera view loaded: " + words[2]);
            }
            return true;
        }
    }
    // Filming is host/moderator controlled, also in minigames with cheats disabled.
    INetworkPlayer* network = source.player && source.player->mConnection
                                 ? source.player->mConnection->getNetworkPlayer() : NULL;
    if (!source.console && source.permission < ePermission_Operator
        && (!source.player || (!source.player->isModerator() && (network == NULL || !network->IsHost()))))
    {
        Fail(source, L"Only the host or an operator can enable camera mode.");
        return true;
    }
    if (words.size() < 2 || words.size() > 3)
        return false;
    const std::wstring value = CommandArguments::Lower(words[1]);
    if (value != L"on" && value != L"off")
        return false;
    PlayerVector targets;
    if (!ResolvePlayers(source, words, 2, targets))
        return true;
    for (size_t index = 0; index < targets.size(); ++index)
    {
        boost::shared_ptr<ServerPlayer> player = targets[index];
        if (player->isCameraOperator() == (value == L"on"))
            continue;
        player->setCameraOperator(value == L"on");
        if (value == L"on" && gMinecraftServer->mMasterGameMode != NULL)
            gMinecraftServer->mMasterGameMode->RemoveCameraParticipant(player);
        player->StopSpectatingPlayer();
        player->updateClientsCameras();
        // Leaving filming mode during a minigame stays spectator until the next round.
        player->setGameMode(value == L"on" || Minecraft::InMiniGame(eMiniGameId_Any, true)
                                ? GameType::SPECTATOR : GameType::SURVIVAL);
        player->mFallDistance = 0.0f;
    }
    Tell(source, value == L"on" ? L"Camera mode enabled." : L"Camera mode disabled.");
    return true;
}
