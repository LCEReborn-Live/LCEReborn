#include "game/command/chat/SitChatCommand.hpp"
#include "game/server/ServerPlayer.hpp"

SitChatCommand::SitChatCommand() : ChatCommand(L"sit", L"", L"", ePermission_Everyone) {}

bool SitChatCommand::run(const CommandSource& source, const Words& words)
{
    if (words.size() != 1)
        return false;
    if (!source.player)
    {
        Fail(source, L"Only a player can sit.");
        return true;
    }
    if (source.player->isSeated())
    {
        source.player->setSeated(false);
        Tell(source, L"You stood up.");
    }
    else if (source.player->canRest())
    {
        source.player->setSeated(true);
        Tell(source, L"You are sitting. Move, jump, sneak or use /sit to stand up.");
    }
    else
        Fail(source, L"Stand on solid ground before sitting.");
    return true;
}
