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
    : ChatCommand(L"camera", L"<on|off> [player]", L"on|off targets", ePermission_Everyone)
{
}

bool CameraChatCommand::run(const CommandSource& source, const Words& words)
{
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
