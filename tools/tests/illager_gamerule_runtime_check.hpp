#include "pillager_runtime_check.hpp"
#include "game/command/chat/GameRuleChatCommand.hpp"
#include "game/core/CConsoleMinecraftApp.hpp"
#include "game/core/CMinecraftApp.hpp"
#include "game/core/GameRules.hpp"
#include "game/world/generation/Raids.hpp"
#include <cmath>

static int RunIllagerGameRuleRegression()
{
    std::setvbuf(stdout, NULL, _IONBF, 0);
    const int existing = RunPillagerRegression();
    if (existing) return existing;
    auto* level = gMinecraftServer->getLevel(0);
    auto pillager = boost::shared_ptr<Pillager>(new Pillager(level));
    pillager->setItemSlot(EquipmentSlot::MAINHAND, not_null_ptr<ItemInstance>(new ItemInstance(Items::crossbow)));
    const auto* definition = TexturePackRepository::defaultTexturePack->GetCustomModel(L"pillager");
    for (bool custom : {false, true})
    {
        IllagerModel model(0, 0, 64, 64, custom ? *definition : ModelDefinition());
        model.setupAnim(2, 1, 0, 20, 10, .0625f, pillager, _SkinAdjustments());
        const float aim = model.mRightArm->mXRot;
        model.mRiding = true;
        model.setupAnim(2, 1, 0, 20, 10, .0625f, pillager, _SkinAdjustments());
        if (model.mLeg0->mXRot > -1.3f || model.mLeg1->mXRot > -1.3f
            || model.mLeg0->mYRot <= 0 || model.mLeg1->mYRot >= 0
            || std::abs(model.mRightArm->mXRot - aim) > .001f) return 20;
        model.mRiding = false;
        model.setupAnim(0, 0, 0, 20, 10, .0625f, pillager, _SkinAdjustments());
        if (model.mLeg0->mXRot != 0 || model.mLeg1->mXRot != 0
            || model.mLeg0->mYRot != 0 || model.mLeg1->mYRot != 0
            || model.mLeg0->mZRot != 0 || model.mLeg1->mZRot != 0) return 21;
    }
    std::puts("PASS: default and TU80 illagers sit while aiming and reset their legs after dismount");

    GameRuleChatCommand command;
    CommandSource source = {};
    source.level = level;
    source.console = true;
    if (command.canUse(ChatCommand::ePermission_Everyone)
        || !command.canUse(ChatCommand::ePermission_Operator)) return 30;
    struct Rule { const wchar_t* name; int id; };
    const Rule rules[] = {
        {L"doFireTick", GameRules::RULE_DOFIRETICK},
        {L"mobGriefing", GameRules::RULE_MOBGRIEFING},
        {L"keepInventory", GameRules::RULE_KEEPINVENTORY},
        {L"doMobSpawning", GameRules::RULE_DOMOBSPAWNING},
        {L"doMobLoot", GameRules::RULE_DOMOBLOOT},
        {L"doTileDrops", GameRules::RULE_DOBLOCKDROPS},
        {L"naturalRegeneration", GameRules::RULE_NATURAL_REGENERATION},
        {L"doDaylightCycle", GameRules::RULE_DAYLIGHT},
        {L"doWeatherCycle", GameRules::RULE_WEATHER_CYCLE},
    };
    const unsigned int original = gApp.GetGameHostOption(eGameHostOption_All);
    gApp.SetGameHostOption(eGameHostOption_MiniGame, 0);
    for (const auto& rule : rules)
    {
        if (command.getArguments().find(rule.name) == std::wstring::npos) return 31;
        for (bool enabled : {false, true})
        {
            if (!command.run(source, {L"gamerule", rule.name, enabled ? L"true" : L"false"})
                || level->getGameRules()->getBoolean(rule.id) != enabled) return 32;
            const auto before = gApp.GetGameHostOption(eGameHostOption_All);
            if (!command.run(source, {L"gamerule", rule.name})
                || gApp.GetGameHostOption(eGameHostOption_All) != before) return 33;
            if (command.run(source, {L"gamerule", rule.name, L"invalid"})
                || gApp.GetGameHostOption(eGameHostOption_All) != before) return 34;
        }
    }
    if (!command.run(source, {L"gamerule", L"KEEPINVENTORY", L"FALSE"})
        || level->getGameRules()->getBoolean(GameRules::RULE_KEEPINVENTORY)) return 35;
    const auto before = gApp.GetGameHostOption(eGameHostOption_All);
    if (!command.run(source, {L"gamerule"})
        || !command.run(source, {L"gamerule", L"unknown", L"true"})
        || gApp.GetGameHostOption(eGameHostOption_All) != before) return 36;
    const bool disabled = level->getRaids()->isDisabled();
    for (bool value : {true, false})
        if (!command.run(source, {L"gamerule", L"disableRaids", value ? L"true" : L"false"})
            || level->getRaids()->isDisabled() != value) return 37;
    level->getRaids()->setDisabled(disabled);
    gApp.SetGameHostOption(eGameHostOption_All, original);
    std::puts("PASS: illager riding and gamerule regression");
    return 0;
}
