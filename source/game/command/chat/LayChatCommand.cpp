#include "game/command/chat/LayChatCommand.hpp"
#include "game/server/ServerPlayer.hpp"

LayChatCommand::LayChatCommand() : ChatCommand(L"lay", L"", L"", ePermission_Everyone) {}

bool LayChatCommand::run(const CommandSource& source, const Words& words)
{
    if (words.size() != 1)
        return false;
    if (!source.player)
        Fail(source, L"Only a player can lie down.");
    else if (source.player->isLyingDown())
    {
        source.player->setLyingDown(false);
        Tell(source, L"You stood up.");
    }
    else if (source.player->canRest())
    {
        source.player->setLyingDown(true);
        Tell(source, L"You are lying down. Move, jump, sneak or use /lay to stand up.");
    }
    else
        Fail(source, L"Stand on solid ground before lying down.");
    return true;
}
