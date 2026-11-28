#pragma once
#include "game/command/ChatCommand.hpp"

class SitChatCommand : public ChatCommand
{
public:
    SitChatCommand();
    bool run(const CommandSource& source, const Words& words) override;
};
