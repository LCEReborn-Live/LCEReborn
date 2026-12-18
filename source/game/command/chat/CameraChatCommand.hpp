#pragma once
#include "game/command/ChatCommand.hpp"

class CameraChatCommand : public ChatCommand
{
public:
    CameraChatCommand();
    bool run(const CommandSource& source, const Words& words) override;
};
