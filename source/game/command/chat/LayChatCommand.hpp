#pragma once

#include "game/command/ChatCommand.hpp"

class LayChatCommand : public ChatCommand
{
public:
    LayChatCommand();
    bool run(const CommandSource& source, const Words& words) override;
};
