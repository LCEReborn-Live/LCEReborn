#include "game/core/GameMode.hpp"

#include "game/core/CMinecraftApp.hpp"
#include "game/core/CConsoleMinecraftApp.hpp"
#include "game/core/DyeColor.hpp"
#include "game/core/Minecraft.hpp"
#include "game/item/BannerItem.hpp"
#include "game/item/BannerRecipes.hpp"
#include "game/item/CraftingContainer.hpp"
#include "game/item/Inventory.hpp"
#include "game/item/Item.hpp"
#include "game/item/ItemInstance.hpp"
#include "game/item/Items.hpp"
#include "game/item/Recipes.hpp"
#include "game/item/SwordItem.hpp"
#include "game/item/TridentItem.hpp"
#include "game/minigame/GrantPermissionsRuleDefinition.hpp"
#include "game/minigame/MiniGameDef.hpp"
#include "game/world/Level.hpp"
#include "game/world/LevelGenerationOptions.hpp"
#include "game/world/LevelRuleset.hpp"
#include "game/world/block/BannerBlockEntity.hpp"
#include "game/world/block/Block.hpp"
#include "game/world/block/BlockItem.hpp"
#include "game/world/block/Blocks.hpp"
#include "game/world/block/Material.hpp"
#include "game/world/generation/Player.hpp"

GameMode::GameMode() : mGameType(NULL)
{
    mMinecraft = Minecraft::GetInstance();
}

bool GameMode::isSurvival()
{
    return mGameType->isSurvival();
}

bool GameMode::isCreative()
{
    return mGameType->isCreative()
           || (Minecraft::InMiniGame(eMiniGameId_Any, true) && GetPlayer()->mAbilities.mInstabuild);
}

bool GameMode::isAdventure()
{
    return mGameType == GameType::ADVENTURE;
}

bool GameMode::isSpectator()
{
    return mGameType == GameType::SPECTATOR;
}

bool GameMode::isLobby()
{
    return mGameType == GameType::LOBBY;
}

bool GameMode::CanRecordStatsAndAchievements()
{
    return mGameType != GameType::CREATIVE && !isSpectator();
}

bool GameMode::MayDestroy(const BlockPos& pos)
{
    if (GetPlayer()->isCameraOperator())
        return false;
    if (isSpectator() && !Minecraft::GetInstance()->GetMiniGame()->HasSpectatorParticipation())
        return false;

    if (isCreative())
    {
        if (dynamic_cast<SwordItem*>(GetPlayer()->getMainHandItem()->getItem()) != NULL
            || dynamic_cast<TridentItem*>(GetPlayer()->getMainHandItem()->getItem()) != NULL)
            return false;
    }

    if (Minecraft::InMiniGame(eMiniGameId_Any, true))
    {
        LevelGenerationOptions* options = gApp.getLevelGenerationOptions();
        LevelRuleset* ruleset;
        GrantPermissionsRuleDefinition* permissions;
        const MiniGameDef* miniGame;
        if (options != NULL && (ruleset = options->getRequiredGameRules()) != NULL)
        {
            permissions = static_cast<GrantPermissionsRuleDefinition*>(
                ruleset->getRuleByType(ConsoleGameRules::eGameRuleType_GrantPermissions));
            miniGame = GetMiniGame();
            if (permissions != NULL)
            {
                if (permissions->canDestroy(GetPlayer(), GetLevel(),
                                            gApp.getLevelGenerationOptions()->getRequiredGameRules(), pos))
                    return !miniGame->EditActionsDisabled();
            }
            return miniGame->MayDestroy(Block::getId(GetLevel()->getBlock(pos)));
        }
        miniGame = GetMiniGame();
        return miniGame->MayDestroy(Block::getId(GetLevel()->getBlock(pos)));
    }

    boost::shared_ptr<Player> player = GetPlayer();
    if (!mGameType->isBlockPlacingRestricted())
        return true;
    if (mGameType == GameType::SPECTATOR)
        return false;
    if (player->mayBuild())
        return true;

    Block* block = GetLevel()->getBlock(pos);
    not_null_ptr<ItemInstance> selected = player->getMainHandItem();
    if (!selected->isEmpty())
    {
        if (selected->hasAdventureModeBreakTagForBlock(block))
            return true;
    }
    else if (!isAdventure() || (block != Blocks::chorus_flower && block != Blocks::chorus_plant))
    {
        return block->mMaterial->isDestroyedByHand();
    }
    return false;
}

bool GameMode::MayPlace(const BlockPos& pos, Block* block)
{
    BlockItem item(block);
    return MayPlace(pos, &item);
}

bool GameMode::MayPlace(const BlockPos& pos, BlockItem* item)
{
    if (isSpectator())
        return false;
    if (Minecraft::InMiniGame(eMiniGameId_Any, true))
    {
        LevelRuleset* ruleset;
        GrantPermissionsRuleDefinition* permissions;
        bool canPlace = false;
        LevelGenerationOptions* options = gApp.getLevelGenerationOptions();
        if (options != NULL && (ruleset = options->getRequiredGameRules()) != NULL
            && (permissions = static_cast<GrantPermissionsRuleDefinition*>(
                    ruleset->getRuleByType(ConsoleGameRules::eGameRuleType_GrantPermissions)))
                   != NULL)
        {
            canPlace = permissions->canPlace(GetPlayer(), GetLevel(),
                                             gApp.getLevelGenerationOptions()->getRequiredGameRules(), pos);
        }
        if (!canPlace)
        {
            const MiniGameDef* miniGame = GetMiniGame();
            return miniGame->MayPlace(Block::getId(item->getBlock()));
        }
    }
    return true;
}

bool GameMode::MayUse(const BlockPos& pos, Item* item)
{
    if (isSpectator())
        return false;
    if (Minecraft::InMiniGame(eMiniGameId_Any, true))
    {
        LevelRuleset* ruleset;
        GrantPermissionsRuleDefinition* permissions;
        bool canUse = false;
        LevelGenerationOptions* options = gApp.getLevelGenerationOptions();
        if (options != NULL && (ruleset = options->getRequiredGameRules()) != NULL
            && (permissions = static_cast<GrantPermissionsRuleDefinition*>(
                    ruleset->getRuleByType(ConsoleGameRules::eGameRuleType_GrantPermissions)))
                   != NULL)
        {
            canUse = permissions->canUse(GetPlayer(), GetLevel(),
                                         gApp.getLevelGenerationOptions()->getRequiredGameRules(), pos);
        }
        if (!canUse)
        {
            const MiniGameDef* miniGame = GetMiniGame();
            return miniGame->MayUse(Item::getId(item));
        }
    }
    return true;
}

bool GameMode::AutoEquipEnabled()
{
    return Minecraft::InMiniGame(eMiniGameId_Any, true);
}

void GameMode::RecordDamage(boost::shared_ptr<Entity> entity, CombatEntry* entry,
                            boost::shared_ptr<ClientboundChatPacket> packet)
{
}

void GameMode::RecordDeath(boost::shared_ptr<Entity> entity)
{
}

void GameMode::RecordItem(not_null_ptr<ItemInstance> item)
{
}

void GameMode::RecordContainer(int type, int slot, int count, int data)
{
}

void GameMode::RecordWalk(int distance, bool sprinting, bool sneaking)
{
}

void GameMode::RecordSwim(int distance, bool sprinting)
{
}

void GameMode::RecordClimb(int distance)
{
}

void GameMode::RecordUseItem(not_null_ptr<ItemInstance> item)
{
}

void GameMode::RecordJump()
{
}

void GameMode::RecordGainPoints(int points)
{
}

void GameMode::ResetTempPoints()
{
}

bool GameMode::RecordSecondaryTargetReached(const std::wstring& name, int target,
                                            GlideRingGenerator::eGlideRingSize size)
{
    return false;
}

bool GameMode::RecordLastCheckpoint(int checkpoint, int lap, bool first, bool second, bool third)
{
    return false;
}

bool GameMode::RecordLapCompleted()
{
    return false;
}

void GameMode::RecordThermalEntered()
{
}

bool GameMode::RecordProgress(double first, double second, double third, double fourth)
{
    return false;
}

void GameMode::RecordSpawnedAtCheckpoint(int checkpoint)
{
}

void GameMode::RecordBlockPlaced(const BlockPos& pos, int blockId)
{
}

void GameMode::RecordBlockDestroyed(const BlockPos& pos, int blockId)
{
}

void GameMode::RecordBlockPresent(const BlockPos& pos, int blockId)
{
}

void GameMode::RecordLayerTime()
{
}

void GameMode::RecordSnowballHit()
{
}

void GameMode::RecordHitBySnowball()
{
}

void GameMode::RecordLanding(const BlockPos& pos)
{
}

void GameMode::OnMouseDown()
{
}

void GameMode::RemoveRecipeItemsFromInventory(Recipe::INGREDIENTS_REQUIRED& ingredients, Inventory* inventory,
                                              not_null_ptr<ItemInstance> result, bool removeResult)
{
    std::vector<ItemInstance*> items;
    for (int slot = 0; slot < Inventory::INVENTORY_SIZE; ++slot) items.push_back(inventory->getItem(slot).get());
    const auto plan = Recipe::allocate(ingredients.units, items);
    if (!plan.complete) return;
    std::vector<Item*> remainders;
    for (int slot : plan.slots)
        if (items[slot]->getItem()->hasCraftingRemainingItem())
            remainders.push_back(items[slot]->getItem()->getCraftingRemainingItem());
    for (int slot : plan.slots) inventory->removeItem(slot, 1);
    for (Item* item : remainders) inventory->add(not_null_ptr<ItemInstance>(new ItemInstance(item)));

}

void GameMode::RemoveRecipeItemsFromInventory(Recipe::INGREDIENTS_REQUIRED& ingredients,
                                              boost::shared_ptr<Inventory> inventory, not_null_ptr<ItemInstance> result,
                                              bool removeResult)
{
    RemoveRecipeItemsFromInventory(ingredients, inventory.get(), result, removeResult);
}

void GameMode::UpdateCraftAchievements(boost::shared_ptr<Player> player, not_null_ptr<ItemInstance> item, eAward award)
{
    switch (Item::VALIDgetId(item->getItem()))
    {
    case 0x3a:
        player->awardStat(GenericStats::buildWorkbench(), GenericStats::param_buildWorkbench());
        break;
    case 0x10e:
        player->awardStat(GenericStats::buildPickaxe(), GenericStats::param_buildPickaxe());
        break;
    case 0x3d:
        player->awardStat(GenericStats::buildFurnace(), GenericStats::param_buildFurnace());
        break;
    case 0x122:
    case 0x123:
    case 0x124:
    case 0x125:
    case 0x126:
        player->awardStat(GenericStats::buildHoe(), GenericStats::param_buildHoe());
        break;
    case 0x129:
        player->awardStat(GenericStats::makeBread(), GenericStats::param_makeBread());
        break;
    case 0x162:
        player->awardStat(GenericStats::bakeCake(), GenericStats::param_bakeCake());
        break;
    case 0x112:
        player->awardStat(GenericStats::buildBetterPickaxe(), GenericStats::param_buildBetterPickaxe());
        break;
    case 0x10c:
        player->awardStat(GenericStats::buildSword(), GenericStats::param_buildSword());
        break;
    case 0x17:
        player->awardStat(GenericStats::dispenseWithThis(), GenericStats::param_dispenseWithThis());
        break;
    case 0x74:
        player->awardStat(GenericStats::enchantments(), GenericStats::param_enchantments());
        break;
    case 0x2f:
        player->awardStat(GenericStats::bookcase(), GenericStats::param_bookcase());
        break;
    }

    if (award == eAward_FruitOnTheLoom)
        player->awardStat(GenericStats::achievement(award), GenericStats::param_noArgs());
    if (award != eAward_ChangeOfSheets)
        return;

    player->awardStat(GenericStats::changeOfSheets(), GenericStats::param_changeOfSheets());
}

not_null_ptr<ItemInstance> GameMode::handleCraftItem(int recipe, int category, boost::shared_ptr<Player> player)
{
    Recipes* recipes = Recipes::getInstance();
    if (category < 0 || category >= Recipes::eRecipeCategory_Count) return ItemInstance::EMPTY;
    const auto type = static_cast<Recipes::ERecipeCategory>(category);
    if (recipe < 0 || recipe >= static_cast<int>(recipes->getRecipes(type)->size())) return ItemInstance::EMPTY;
    Recipe::INGREDIENTS_REQUIRED& ingredients = recipes->getRecipeIngredientsArray(type)[recipe];
    if (ingredients.units.empty()) return ItemInstance::EMPTY;
    std::vector<ItemInstance*> inventory;
    for (int slot = 0; slot < Inventory::INVENTORY_SIZE; ++slot)
        inventory.push_back(player->mInventory->getItem(slot).get());
    const Recipe::Allocation plan = Recipe::allocate(ingredients.units, inventory);
    const bool creativeDebug = gApp.DebugSettingsOn() && (player->mDebugOptions & 0x4000) != 0;
    if (!plan.complete && !creativeDebug) return ItemInstance::EMPTY;
    auto grid = ingredients.recipe->generateExpectedCraftSlots();
    if (plan.complete)
        for (unsigned int unit = 0; unit < plan.slots.size(); ++unit)
        {
            auto input = inventory[plan.slots[unit]]->copy();
            input->setCount(1);
            grid->setItem(ingredients.units[unit].gridSlot, input);
        }
    auto result = ingredients.recipe->assemble(grid);
    if (result->isEmpty()) return ItemInstance::EMPTY;
    // Allocation is complete before the first mutation. No recipe can create a
    // result from a stale UI availability flag or partially consume inventory.
    if (!creativeDebug)
    {
        for (int slot : plan.slots) player->mInventory->removeItem(slot, 1);
        auto remains = ingredients.recipe->getRemainingItems(grid);
        for (unsigned int slot = 0; slot < remains.size(); ++slot)
            if (!remains[slot]->isEmpty() && !player->mInventory->add(remains[slot]))
                player->drop(remains[slot], false);
    }
    result->onCraftedBy(player->mLevel, player, result->getCount());
    UpdateCraftAchievements(player, result, eAward_None);
    auto reported = result->copy();
    if (!player->mInventory->add(result)) player->drop(result, false);
    return reported;
}

boost::shared_ptr<ItemInstance> GameMode::handleStackedCraftItem(std::vector<std::pair<int, int> >& recipeStack,
                                                                 int category, boost::shared_ptr<Player> player)
{
    if (category != Recipes::eRecipeCategory_Banners || recipeStack.empty()
        || recipeStack.size() > 64) return ItemInstance::EMPTY;
    const auto type = static_cast<Recipes::ERecipeCategory>(category);
    auto* registry = Recipes::getInstance()->getRecipes(type);
    auto* ingredients = Recipes::getInstance()->getRecipeIngredientsArray(type);
    boost::shared_ptr<Inventory> staged(new Inventory(player.get()));
    staged->replaceWith_NONRECURSIVE(player->mInventory);
    not_null_ptr<ItemInstance> result = ItemInstance::EMPTY;
    const bool creativeDebug = gApp.DebugSettingsOn() && (player->mDebugOptions & 0x4000) != 0;
    bool first = true;
    for (const auto& request : recipeStack)
    {
        if (request.first < 0 || request.first >= static_cast<int>(registry->size())
            || request.second < -1 || request.second >= Inventory::INVENTORY_SIZE) return ItemInstance::EMPTY;
        auto& required = ingredients[request.first];
        if (required.units.empty()) return ItemInstance::EMPTY;
        auto source = first && request.second >= 0 ? staged->getItem(request.second)->copy() : result;
        if (first && request.second >= 0 && source->isEmpty()) return ItemInstance::EMPTY;
        if (!source->isEmpty()) source->setCount(1);
        auto grid = required.recipe->generateExpectedCraftSlots();
        auto units = required.units;
        int supplied = -1;
        bool duplicate = false;
        if (!source->isEmpty())
        {
            int bannerUnits = 0;
            for (const auto& unit : units)
                if (!unit.choices.empty() && unit.choices[0].id == Item::getId(Items::banner)) ++bannerUnits;
            duplicate = source->getItem() == Items::banner && bannerUnits == 2;
            for (unsigned int i = 0; i < units.size(); ++i)
                if (!units[i].choices.empty() && units[i].choices[0].id == Item::getId(source->getItem()))
                { supplied = i; break; }
            if (supplied < 0) return ItemInstance::EMPTY;
            grid->setItem(units[supplied].gridSlot, source);
            units.erase(units.begin() + supplied);
            if (duplicate)
            {
                // A copy consumes a blank banner of the same base colour and
                // preserves the patterned source, including all its NBT.
                for (auto& unit : units)
                    if (unit.choices[0].id == Item::getId(Items::banner))
                        unit.choices = {Recipe::Choice(Item::getId(Items::banner), source->getAuxValue())};
            }
            if (first && request.second >= 0 && !creativeDebug)
                staged->removeItem(request.second, 1);
        }
        std::vector<ItemInstance*> items;
        for (int slot = 0; slot < Inventory::INVENTORY_SIZE; ++slot) items.push_back(staged->getItem(slot).get());
        auto plan = Recipe::allocate(units, items);
        if (!plan.complete && !creativeDebug) return ItemInstance::EMPTY;
        if (plan.complete)
            for (unsigned int unit = 0; unit < units.size(); ++unit)
            {
                auto input = items[plan.slots[unit]]->copy();
                input->setCount(1);
                grid->setItem(units[unit].gridSlot, input);
            }
        if (!source->isEmpty() && source->getItem() == Items::banner)
        {
            Recipe* operation = duplicate ? static_cast<Recipe*>(BannerRecipes::mDuplicateRecipe)
                                          : static_cast<Recipe*>(BannerRecipes::mAddPatternRecipe);
            if (!operation->matches(grid, player->mLevel)) return ItemInstance::EMPTY;
            result = operation->assemble(grid);
        }
        else result = required.recipe->assemble(grid);
        if (result->isEmpty()) return ItemInstance::EMPTY;
        if (!creativeDebug)
        {
            for (int slot : plan.slots) staged->removeItem(slot, 1);
            if (duplicate && !staged->add(source->copy())) return ItemInstance::EMPTY;
            auto remains = required.recipe->getRemainingItems(grid);
            for (unsigned int slot = 0; slot < remains.size(); ++slot)
                if (!remains[slot]->isEmpty() && !staged->add(remains[slot])) return ItemInstance::EMPTY;
        }
        first = false;
    }
    // Commit only after the entire chain has been validated on copies.
    if (!creativeDebug) player->mInventory->replaceWith_NONRECURSIVE(staged);
    result->onCraftedBy(player->mLevel, player, result->getCount());
    UpdateCraftAchievements(player, result, eAward_None);
    auto reported = result->copy();
    if (!player->mInventory->add(result)) player->drop(result, false);
    return reported;

}

void GameMode::RemoveCustomRecipeItemsFromInventory(int slot, Inventory* inventory)
{
    if (slot >= 0)
        inventory->removeItem(slot, 1);
}

void GameMode::RemoveCustomRecipeItemsFromInventory(int slot, boost::shared_ptr<Inventory> inventory)
{
    RemoveCustomRecipeItemsFromInventory(slot, inventory.get());
}

boost::shared_ptr<ItemInstance> GameMode::handleCustomCraftItem(std::vector<int>& slots,
                                                                boost::shared_ptr<Player> player)
{
    if (slots.empty() || slots.size() > 9) return ItemInstance::EMPTY;
    boost::shared_ptr<CraftingContainer> crafting(new CraftingContainer(NULL, 3, 3));
    std::vector<int> used(Inventory::INVENTORY_SIZE, 0);
    for (unsigned int cell = 0; cell < slots.size(); ++cell)
    {
        int slot = slots[cell];
        if (slot == -1) continue;
        if (slot < 0 || slot >= Inventory::INVENTORY_SIZE) return ItemInstance::EMPTY;
        auto input = player->mInventory->getItem(slot);
        if (input->isEmpty() || ++used[slot] > input->getCount()) return ItemInstance::EMPTY;
        auto unit = input->copy();
        unit->setCount(1);
        crafting->setItem(cell, unit);
    }
    auto* recipes = Recipes::getInstance();
    auto result = recipes->getItemFor(crafting, player->mLevel, NULL, Recipes::eRecipeCategory_Crafting);
    if (result->isEmpty()) return ItemInstance::EMPTY;
    auto remains = recipes->getRemainingItemsFor(crafting, player->mLevel, Recipes::eRecipeCategory_Crafting);
    const auto award = recipes->hasAchievementAttachedToRecipe(crafting, player->mLevel, NULL,
                                                               Recipes::eRecipeCategory_Crafting);
    const bool creativeDebug = gApp.DebugSettingsOn() && (player->mDebugOptions & 0x4000) != 0;
    if (!creativeDebug)
    {
        for (int slot = 0; slot < Inventory::INVENTORY_SIZE; ++slot)
            if (used[slot]) player->mInventory->removeItem(slot, used[slot]);
        for (unsigned int slot = 0; slot < remains.size(); ++slot)
            if (!remains[slot]->isEmpty() && !player->mInventory->add(remains[slot]))
                player->drop(remains[slot], false);
    }
    result->onCraftedBy(player->mLevel, player, result->getCount());
    UpdateCraftAchievements(player, result, award);
    auto reported = result->copy();
    if (!player->mInventory->add(result)) player->drop(result, false);
    return reported;

}
