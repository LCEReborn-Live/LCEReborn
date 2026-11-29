#include "game/command/chat/GameRuleChatCommand.hpp"

#include "game/command/CommandArguments.hpp"
#include "game/core/CConsoleMinecraftApp.hpp"
#include "game/core/CMinecraftApp.hpp"
#include "game/network/CGameNetworkManager.hpp"
#include "game/network/ServerSettingsChangedPacket.hpp"
#include "game/server/MinecraftServer.hpp"
#include "game/server/ServerLevel.hpp"
#include "game/world/generation/PlayerList.hpp"
#include "game/world/generation/Raids.hpp"

namespace
{
struct HostRule
{
    const wchar_t* name;
    eGameHostOption option;
};
const HostRule hostRules[] = {
    {L"doFireTick", eGameHostOption_FireSpreads},
    {L"mobGriefing", eGameHostOption_MobGriefing},
    {L"keepInventory", eGameHostOption_KeepInventory},
    {L"doMobSpawning", eGameHostOption_DoMobSpawning},
    {L"doMobLoot", eGameHostOption_DoMobLoot},
    {L"doTileDrops", eGameHostOption_DoTileDrops},
    {L"naturalRegeneration", eGameHostOption_NaturalRegeneration},
    {L"doDaylightCycle", eGameHostOption_DoDaylightCycle},
    {L"doWeatherCycle", eGameHostOption_DoWeatherCycle},
};

std::wstring ruleNames(const wchar_t* separator)
{
    std::wstring names = L"disableRaids";
    for (const auto& rule : hostRules)
        names += std::wstring(separator) + rule.name;
    return names;
}
}

GameRuleChatCommand::GameRuleChatCommand()
    : ChatCommand(L"gamerule", L"[rule] [true|false]", ruleNames(L"|") + L" true|false", ePermission_Operator)
{
}

bool GameRuleChatCommand::run(const CommandSource& source, const Words& words)
{
    if (words.empty() || words.size() > 3)
        return false;
    if (words.size() == 1)
    {
        Tell(source, ruleNames(L", "));
        return true;
    }
    const auto name = CommandArguments::Lower(words[1]);
    bool value = false;
    if (words.size() == 3)
    {
        const auto text = CommandArguments::Lower(words[2]);
        if (text != L"true" && text != L"false")
            return false;
        value = text == L"true";
    }

    if (name == L"disableraids")
    {
        auto* level = gMinecraftServer ? gMinecraftServer->getLevel(0) : nullptr;
        auto* raids = level ? level->getRaids() : nullptr;
        if (!raids)
            return false;
        if (words.size() == 3)
            raids->setDisabled(value);
        Tell(source, raids->isDisabled() ? L"disableRaids = true" : L"disableRaids = false");
        return true;
    }

    for (const auto& rule : hostRules)
    {
        if (name != CommandArguments::Lower(rule.name))
            continue;
        if (words.size() == 3)
        {
            gApp.SetGameHostOption(rule.option, value ? 1 : 0);
            // Use the same saved settings and client update as the host-options menu.
            if (gMinecraftServer && gMinecraftServer->getPlayers())
                gMinecraftServer->getPlayers()->broadcastAll(boost::shared_ptr<Packet>(
                    new ServerSettingsChangedPacket(ServerSettingsChangedPacket::eSetting_HostOptions,
                                                   gApp.GetGameHostOption(eGameHostOption_All))));
            CGameNetworkManager::sInstance.UpdateAndSetGameSessionData(nullptr);
        }
        Tell(source, std::wstring(rule.name) + (gApp.GetGameHostOption(rule.option) ? L" = true" : L" = false"));
        return true;
    }
    Fail(source, L"Unknown game rule: " + words[1]);
    return true;
}
