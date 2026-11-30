#include "assisted_crafting_runtime_check.hpp"
#include "game/core/GameMode.hpp"
#include "game/item/CraftingContainer.hpp"
#include "game/item/ShapedRecipe.hpp"
#include "game/item/ShapelessRecipe.hpp"
#include "game/item/LegacyCraftingLayout.hpp"
#include "game/item/BannerItem.hpp"
#include "game/world/block/BannerBlockEntity.hpp"
#include "game/core/DyeColor.hpp"
#include "game/core/ByteArrayInputStream.hpp"
#include "game/core/ByteArrayOutputStream.hpp"
#include "game/core/DataInputStream.hpp"
#include "game/core/DataOutputStream.hpp"
#include "game/network/CraftItemPacket.hpp"
#include "game/entity/mob/ItemEntity.hpp"
#include <fstream>
#include "platform/pc/PcWindow.hpp"
#include <SDL3/SDL.h>

class LegacyCraftingCheckPlayer : public InventoryCheckPlayer
{
public:
    using InventoryCheckPlayer::InventoryCheckPlayer;
    // This fixture has no socket. Keep the real local container transition.
    void closeContainer() override { Player::closeContainer(); }
    not_null_ptr<ItemInstance> dropped = ItemInstance::EMPTY;
    not_null_ptr<ItemInstance> reallyDrop(boost::shared_ptr<ItemEntity> item) override
    {
        dropped = item->getItem()->copy();
        return dropped;
    }
};

class LegacyCraftingCheckMode : public MultiPlayerGameMode
{
public:
    using MultiPlayerGameMode::MultiPlayerGameMode;
    not_null_ptr<ItemInstance> handleCraftItem(int recipe, int category, boost::shared_ptr<Player> player) override
    {
        // The real scene calls this entry point. The fixture executes the same
        // common handler as the client prediction and authoritative server.
        return GameMode::handleCraftItem(recipe, category, player);
    }
};

static int RunLegacyCraftingRegressionImpl()
{
    std::setvbuf(stdout, NULL, _IONBF, 0);
    SDL_SetWindowSize(PcWindowHandle(), 1920, 1080);
    SDL_PumpEvents();
    gRenderer->StartFrame();
    gConsoleUIController.preInit(1920,1080);
    Minecraft* mc = Minecraft::GetInstance();
    mc->mLevel = new MultiPlayerLevel(NULL, new LevelSettings(1, GameType::SURVIVAL, false, false, false,
        LevelType::DEFAULT, 54, 3, 128, false, 0, 0, 0), 0, Difficulty::NORMAL, 63);
    User user(L"LegacyCraftingCheck", L"");
    mc->mPlayer.reset(new LegacyCraftingCheckPlayer(mc, mc->mLevel, &user, NULL));
    mc->mLocalPlayers[0] = mc->mPlayer;
    mc->mPlayer->mUserIndex = 0;
    mc->mGameModes[0] = mc->mGameMode = new LegacyCraftingCheckMode(0, NULL, 0, false, false);
    GameSettings::SetGameSettings(0, eGameSetting_ClassicCrafting, 0);
    gApp.SetGameStarted(true);
    gConsoleUIController.CloseAllPlayersScenes(true);
    gConsoleUIController.SetupFont();
    for (int tick = 0; tick < 12; ++tick) gConsoleUIController.CheckMenuDisplayed();
    if (!gApp.LoadCrafting3x3Menu(0, mc->mPlayer, 0, 72, 0)) return 1;
    auto* scene = dynamic_cast<UIScene_CraftingMenu*>(gConsoleUIController.FindScene(EUIScene_CraftingMenu));
    if (!scene) return 2;
    auto recipes = Recipes::getInstance()->getRecipes(Recipes::eRecipeCategory_Crafting);
    auto required = Recipes::getInstance()->getRecipeIngredientsArray(Recipes::eRecipeCategory_Crafting);
    std::ofstream dump("registered-crafting.tsv");
    dump << "index\tid\taux\tcount\ttable\ttab\tbase\tvisible\tname\n";
    for (unsigned int i = 0; i < recipes->size(); ++i)
    {
        Recipe* recipe = (*recipes)[i];
        ItemInstance* output = recipe->getResultItem();
        if (!output || output->isEmpty()) continue;
        const int id = Item::getId(output->getItem());
        const int base = id >= 256 && id < 1024 ? output->getItem()->getBaseItemType()
            : Block::byItem(output->getItem())->getBaseItemType();
        std::wstring wide = output->copy()->getHoverNameUnfiltered();
        // Default block-state orientation can vary between runs and does
        // not identify a different inventory item.
        const int variant = output->getItem()->isStackedByData() ? output->getAuxValue() : 0;
        dump << i << '\t' << id << '\t' << variant << '\t' << output->getCount() << '\t'
             << required[i].requiresCraftingTable << '\t' << recipe->getGroup() << '\t' << base << '\t' << recipe->displayInSimpleCrafting()
             << '\t' << std::string(wide.begin(), wide.end()) << '\n';
    }
    dump.close();
    auto inventory = mc->mPlayer->mInventory;
    const auto count = [&](Item* item) {
        int total = 0;
        for (int slot = 0; slot < Inventory::INVENTORY_SIZE; ++slot)
            if (inventory->getItem(slot)->getItem() == item) total += inventory->getItem(slot)->getCount();
        return total;
    };
    const auto find = [&](Item* item, int aux = 0) {
        for (unsigned int i = 0; i < recipes->size(); ++i)
            if ((*recipes)[i]->displayInSimpleCrafting() && (*recipes)[i]->getResultItem()->getItem() == item
                && (*recipes)[i]->getResultItem()->getAuxValue() == aux) return static_cast<int>(i);
        return -1;
    };
    const auto put = [&](int slot, Item* item, int count = 1, int aux = 0) {
        inventory->setItem(slot, not_null_ptr<ItemInstance>(new ItemInstance(item, count, aux)));
    };
    const int smoker = find(Item::byBlock(Blocks::smoker));
    if (smoker < 0) return 3;
    inventory->clearContent();
    put(0, Item::byBlock(Blocks::furnace));
    put(1, Item::byBlock(Blocks::log), 1, 0);
    put(2, Item::byBlock(Blocks::log), 1, 2);
    put(3, Item::byBlock(Blocks::log2), 1, 0);
    put(4, Item::byBlock(Blocks::log2), 1, 1);
    scene->CheckRecipesAvailable();
    if (!required[smoker].available[0]) return 4;
    auto result = mc->mGameMode->GameMode::handleCraftItem(smoker, 0, mc->mPlayer);
    if (result->getItem() != Item::byBlock(Blocks::smoker)
        || count(Item::byBlock(Blocks::smoker)) != 1
        || count(Item::byBlock(Blocks::log)) != 0
        || count(Item::byBlock(Blocks::log2)) != 0
        || count(Item::byBlock(Blocks::furnace)) != 0) return 5;
    std::puts("PASS: assisted mixed smoker availability and exact consumption");
    // Every configured wood form, split and stacked supplies, and both fuels.
    for (Item* output : {Item::byBlock(Blocks::smoker), Item::byBlock(Blocks::campfire)})
    {
        const int id = find(output);
        int woodUnit = -1;
        for (unsigned int unit = 0; unit < required[id].units.size(); ++unit)
            if (required[id].units[unit].choices.size() > 2) { woodUnit = unit; break; }
        if (woodUnit < 0) return 20;
        const auto& woods = required[id].units[woodUnit].choices;
        for (unsigned int form = 0; form < woods.size(); ++form)
            for (int fuel = 0; fuel < 2; ++fuel)
            {
                inventory->clearContent();
                auto grid = (*recipes)[id]->generateExpectedCraftSlots();
                for (unsigned int unit = 0; unit < required[id].units.size(); ++unit)
                {
                    const auto& ingredient = required[id].units[unit];
                    auto choice = ingredient.choices.size() > 2 ? woods[form] : ingredient.choices[0];
                    int aux = choice.aux < 0 ? 0 : choice.aux;
                    if (choice.id == Item::getId(Items::coal)) aux = fuel;
                    auto input = not_null_ptr<ItemInstance>(new ItemInstance(Item::byId(choice.id), 1, aux));
                    grid->setItem(ingredient.gridSlot, input->copy());
                    // add() merges equal inputs; the all-registry test below
                    // deliberately uses separate inventory slots instead.
                    inventory->add(input);
                }
                if (!(*recipes)[id]->matches(grid, mc->mLevel)) return 21;
                if (mc->mGameMode->GameMode::handleCraftItem(id, 0, mc->mPlayer)->getItem() != output) return 22;
            }
    }
    std::puts("PASS: all smoker/campfire wood forms, merged stacks, coal and charcoal");
    // Overlapping broad/narrow requirements must be rematched, not double-counted.
    const int plankId = Item::getId(Item::byBlock(Blocks::planks));
    Recipe::Ingredient broad{{Recipe::Choice(plankId, -1)},0}, oak{{Recipe::Choice(plankId,0)},1};
    auto oakItem = not_null_ptr<ItemInstance>(new ItemInstance(Blocks::planks,1,0));
    auto birchItem = not_null_ptr<ItemInstance>(new ItemInstance(Blocks::planks,1,2));
    auto plan = Recipe::allocate({broad,oak},{oakItem.get(),birchItem.get()});
    if (!plan.complete || plan.slots[0] != 1 || plan.slots[1] != 0) return 23;
    if (Recipe::allocate({broad,oak},{oakItem.get()}).complete) return 24;
    std::puts("PASS: overlapping alternatives and no reuse of a single unit");
    for (int species = 0; species < 6; ++species)
    {
        const int id = find(Item::byBlock(Blocks::planks), species);
        if (id < 0 || required[id].units.size() != 1 || required[id].units[0].choices.size() != 4)
            return 41;
        for (const auto& choice : required[id].units[0].choices)
        {
            inventory->clearContent();
            put(0, Item::byId(choice.id), 1, std::max(0, choice.aux));
            auto grid = boost::shared_ptr<CraftingContainer>(new CraftingContainer(NULL, 2, 2));
            grid->setItem(0, inventory->getItem(0)->copy());
            auto classic = Recipes::getInstance()->getItemFor(grid, mc->mLevel, NULL, Recipes::eRecipeCategory_Crafting);
            auto assisted = mc->mGameMode->GameMode::handleCraftItem(id, 0, mc->mPlayer);
            if (classic->getItem() != Item::byBlock(Blocks::planks) || classic->getAuxValue() != species
                || classic->getCount() != 4 || !assisted->sameItem(classic) || assisted->getCount() != 4)
                return 42;
        }
    }
    const int oakFence = find(Item::byBlock(Blocks::fence));
    inventory->clearContent();
    put(0, Item::byBlock(Blocks::planks), 4, 2);
    put(1, Items::stick, 2);
    if (!mc->mGameMode->GameMode::handleCraftItem(oakFence, 0, mc->mPlayer)->isEmpty()
        || inventory->getItem(0)->getCount() != 4 || inventory->getItem(1)->getCount() != 2)
        return 43;
    std::puts("PASS: four input forms for all six plank outputs, wrong fence species rejected");
    inventory->clearContent();
    for (int slot = 0; slot < 3; ++slot) put(slot, Items::milkBucket);
    put(3, Items::sugar, 2);
    put(4, Items::egg);
    put(5, Items::wheat, 3);
    const int cake = find(Item::byBlock(Blocks::cake));
    const int cakeRecipe = cake >= 0 ? cake : find(Items::cake);
    const auto baked = mc->mGameMode->GameMode::handleCraftItem(cakeRecipe, 0, mc->mPlayer);
    if (baked->isEmpty() || count(Items::bucket) != 3 || count(Items::milkBucket) != 0) return 48;
    inventory->clearContent();
    for (int slot = 0; slot < Inventory::INVENTORY_SIZE; ++slot)
        put(slot, Item::byBlock(Blocks::planks), 64, slot % 6);
    auto* fixturePlayer = static_cast<LegacyCraftingCheckPlayer*>(mc->mPlayer.get());
    const auto sticks = mc->mGameMode->GameMode::handleCraftItem(find(Items::stick), 0, mc->mPlayer);
    if (sticks->getItem() != Items::stick || sticks->getCount() != 4 || count(Items::stick) != 0
        || fixturePlayer->dropped->getItem() != Items::stick || fixturePlayer->dropped->getCount() != 4
        || count(Item::byBlock(Blocks::planks)) != Inventory::INVENTORY_SIZE * 64 - 2)
        return 49;
    std::puts("PASS: three cake bucket remainders and one result dropped when inventory is full");
    // Exercise every registered visible recipe through Classic matching, the
    // assisted handler and a stale/missing-inventory request. No text matching.
    int exercised = 0;
    for (unsigned int id = 0; id < recipes->size(); ++id)
    {
        Recipe* recipe = (*recipes)[id];
        if (!recipe->displayInSimpleCrafting() || recipe->getGroup() == Recipe::eGroupType_Excluded) continue;
        if (recipe->getGroup() < 0 || !recipe->getResultItem() || recipe->getResultItem()->isEmpty()) continue;
        auto& needs = required[id];
        if (needs.units.empty()) { std::printf("FAIL empty ingredients %u\n", id); return 10; }
        const auto* layout = LegacyCraftingLayout::find(id);
        if (!layout || layout->item != Item::getId(recipe->getResultItem()->getItem())
            || (recipe->getResultItem()->getItem()->isStackedByData() && layout->aux != recipe->getResultItem()->getAuxValue())) { std::printf("FAIL layout identity %u: %d expected %d\n",id,recipe->getResultItem()->getAuxValue(),layout ? layout->aux : -999); return 11; }
        inventory->clearContent();
        boost::shared_ptr<CraftingContainer> grid(new CraftingContainer(NULL, 3, 3));
        for (unsigned int unit = 0; unit < needs.units.size(); ++unit)
        {
            const auto& choices = needs.units[unit].choices;
            const auto& choice = choices[unit % choices.size()];
            int aux = choice.aux < 0 ? 0 : choice.aux;
            if (choice.id == Item::getId(Item::byBlock(Blocks::planks)) && choice.aux < 0) aux = unit % 6;
            auto input = not_null_ptr<ItemInstance>(new ItemInstance(Item::byId(choice.id), 1, aux));
            if (choice.tag) input->setTag(choice.tag->copy());
            inventory->setItem(unit, input);
            grid->setItem(needs.units[unit].gridSlot, input->copy());
        }
        if (!recipe->matches(grid, mc->mLevel))
        { std::printf("FAIL classic registered recipe %u\n", id); return 12; }
        auto expected = recipe->assemble(grid);
        auto crafted = mc->mGameMode->GameMode::handleCraftItem(id, 0, mc->mPlayer);
        if (crafted->isEmpty() || !crafted->sameItem(expected) || crafted->getCount() != expected->getCount())
        { std::printf("FAIL assisted registered recipe %u\n", id); return 13; }
        inventory->clearContent();
        for (unsigned int unit = 0; unit + 1 < needs.units.size(); ++unit)
            inventory->setItem(unit, grid->getItem(needs.units[unit].gridSlot)->copy());
        const auto missing = mc->mGameMode->GameMode::handleCraftItem(id, 0, mc->mPlayer);
        if (!missing->isEmpty()) { std::printf("FAIL stale recipe %u\n", id); return 14; }
        for (unsigned int unit = 0; unit + 1 < needs.units.size(); ++unit)
            if (inventory->getItem(unit)->getCount() != 1) return 15;
        ++exercised;
    }
    std::printf("PASS: %d registered recipes: Classic, assisted, missing unit without partial debit\n", exercised);
    // All tabs must be accessible without paging or a fixed vertical capacity.
    inventory->clearContent();
    std::set<int> displayed;
    const int expectedFamilies[] = {12,12,12,5,12,7,12};
    for (int tab = 0; tab < 7; ++tab)
    {
        CraftingSelectionAccess::Group(*scene, tab);
        if (CraftingSelectionAccess::FamilyCount(*scene) != expectedFamilies[tab]) return 16;
        for (int column = 0; column < expectedFamilies[tab]; ++column)
            for (int row = 0; row < scene->GetRecipeCount(column); ++row)
            {
                const int id = scene->GetRecipeId(column, row);
                const auto* layout = LegacyCraftingLayout::find(id);
                if (!layout || layout->tab != tab || layout->family != column || !displayed.insert(id).second) return 17;
            }
        std::string name = "tab-" + std::to_string(tab) + ".png";
        CaptureCraftingPage(*scene, name.c_str());
    }
    if (static_cast<int>(displayed.size()) != exercised) return 18;
    CraftingSelectionAccess::Group(*scene, 0);
    for (int column : {0,4,7,10,11})
    {
        CraftingSelectionAccess::Select(*scene, column, scene->GetRecipeCount(column)-1);
        std::string name = "structures-family-" + std::to_string(column) + ".png";
        CaptureCraftingPage(*scene, name.c_str());
        std::set<int> reached;
        for (int step = 0; step < scene->GetRecipeCount(column) + 4; ++step)
        {
            reached.insert(CraftingSelectionAccess::SelectedRecipe(*scene));
            scene->ItemScrollDown();
        }
        if (reached.size() != static_cast<size_t>(scene->GetRecipeCount(column))) return 19;
    }
    std::puts("PASS: all seven tabs match manifest, all variants reachable, no extra pages");
    // Selection survives availability refresh and filtering while it is valid.
    inventory->clearContent();
    put(0, Item::byBlock(Blocks::furnace), 2);
    put(1, Item::byBlock(Blocks::log), 2, 0);
    put(2, Item::byBlock(Blocks::log), 2, 2);
    put(3, Item::byBlock(Blocks::log2), 2, 0);
    put(4, Item::byBlock(Blocks::log2), 2, 1);
    CraftingSelectionAccess::Group(*scene,0);
    int smokerRow=-1;
    for (int row=0;row<scene->GetRecipeCount(4);++row) if(scene->GetRecipeId(4,row)==smoker) smokerRow=row;
    if(smokerRow<0) return 25;
    CraftingSelectionAccess::Select(*scene,4,smokerRow);
    CaptureCraftingPage(*scene,"smoker-mixed.png");
    for(int tick=0;tick<12;++tick) scene->tick();
    scene->handleKeyDown(0,EControllerActions_MenuY,false);
    if(CraftingSelectionAccess::SelectedRecipe(*scene)!=smoker || !required[smoker].available[0]) return 26;
    CaptureCraftingPage(*scene,"smoker-only-craftable.png");
    for(int repeat=0;repeat<2;++repeat)
    {
        scene->handleKeyDown(0,EControllerActions_MenuA,false);
        if (count(Item::byBlock(Blocks::smoker)) != repeat + 1) return 27;
    }
    if(!mc->mGameMode->GameMode::handleCraftItem(smoker,0,mc->mPlayer)->isEmpty() || count(Item::byBlock(Blocks::smoker))!=2) return 28;
    scene->handleKeyDown(0,EControllerActions_MenuY,false);
    if(!mc->mGameMode->GameMode::handleCraftItem(-1,0,mc->mPlayer)->isEmpty()
        || !mc->mGameMode->GameMode::handleCraftItem(smoker,99,mc->mPlayer)->isEmpty()) return 29;
    std::puts("PASS: craftable filter, stable selection, repeated crafting and invalid request rejection");
    // Existing wire format contains the same recipe index, independent of
    // the new display order. Inspect the serialized fields.
    ByteArrayOutputStream bytes;
    DataOutputStream output(&bytes);
    CraftItemPacket wire(smoker, Recipes::eRecipeCategory_Crafting, 42);
    wire.write(&output);
    ByteArrayInputStream packetBuffer(bytes.toByteArray());
    DataInputStream packet(&packetBuffer);
    if (packet.readShort() != 42 || packet.read() != 0 || !packet.readBoolean()
        || packet.readInt() != 1 || packet.readInt() != smoker || packet.readInt() != -1)
        return 47;
    std::puts("PASS: CraftItemPacket preserves the registered wire recipe index");
    auto bannerRecipes=Recipes::getInstance()->getRecipes(Recipes::eRecipeCategory_Banners);
    auto bannerNeeds=Recipes::getInstance()->getRecipeIngredientsArray(Recipes::eRecipeCategory_Banners);
    int pattern=-1,duplicate=-1;
    for(unsigned int id=0;id<bannerRecipes->size();++id)
    {
        int banners=0,dyes=0;
        for(const auto& unit:bannerNeeds[id].units)
        {
            if(unit.choices[0].id==Item::getId(Items::banner)) ++banners;
            if(unit.choices[0].id==Item::getId(Items::dye)) ++dyes;
        }
        if(pattern<0 && banners==1 && dyes>0) pattern=id;
        if(banners==2 && bannerNeeds[id].units[0].choices[0].aux==DyeColor::BLUE->getItemData()) duplicate=id;
    }
    if(pattern<0 || duplicate<0) return 34;
    const auto seedPattern=[&](int copies) {
        inventory->clearContent();
        inventory->setItem(0,not_null_ptr<ItemInstance>(BannerItem::makeBanner(DyeColor::BLUE,NULL)));
        int slot=1;
        for(const auto& unit:bannerNeeds[pattern].units)
            if(unit.choices[0].id!=Item::getId(Items::banner))
                put(slot++,Item::byId(unit.choices[0].id),copies,std::max(0,unit.choices[0].aux));
    };
    std::vector<std::pair<int,int>> chain{{pattern,0},{pattern,0}};
    seedPattern(1);
    if(!mc->mGameMode->GameMode::handleStackedCraftItem(chain,1,mc->mPlayer)->isEmpty()
        || BannerBlockEntity::getPatternCount(inventory->getItem(0))!=0 || inventory->getItem(1)->getCount()!=1) return 35;
    seedPattern(2);
    auto patterned=mc->mGameMode->GameMode::handleStackedCraftItem(chain,1,mc->mPlayer);
    if(patterned->isEmpty() || BannerBlockEntity::getPatternCount(not_null_ptr<ItemInstance>(patterned))!=2
        || BannerBlockEntity::getBaseColor(not_null_ptr<ItemInstance>(patterned))!=DyeColor::BLUE) return 36;
    inventory->clearContent();
    inventory->setItem(0,patterned->copy());
    inventory->setItem(1,not_null_ptr<ItemInstance>(BannerItem::makeBanner(DyeColor::BLUE,NULL)));
    std::vector<std::pair<int,int>> copyBanner{{duplicate,0}};
    auto copied=mc->mGameMode->GameMode::handleStackedCraftItem(copyBanner,1,mc->mPlayer);
    if(copied->isEmpty() || BannerBlockEntity::getPatternCount(not_null_ptr<ItemInstance>(copied))!=2 || count(Items::banner)!=2) return 37;
    inventory->clearContent();
    put(0,Items::leatherChestplate,1,12); put(1,Items::dye,1,1);
    std::vector<int> custom{0,1};
    auto dyed=mc->mGameMode->GameMode::handleCustomCraftItem(custom,mc->mPlayer);
    if(dyed->getItem()!=Items::leatherChestplate || !dyed->hasTag() || dyed->getAuxValue()!=12) return 38;
    inventory->clearContent(); put(0,Items::paper); put(1,Items::gunpowder);
    auto rocket=mc->mGameMode->GameMode::handleCustomCraftItem(custom,mc->mPlayer);
    if(rocket->getItem()!=Items::fireworks || rocket->getCount()!=3 || !rocket->hasTag()) return 39;
    inventory->clearContent(); put(0,Items::paper); put(1,Items::gunpowder);
    std::vector<int> reused{0,0,1};
    if(!mc->mGameMode->GameMode::handleCustomCraftItem(reused,mc->mPlayer)->isEmpty() || count(Items::paper)!=1) return 40;
    std::puts("PASS: atomic banner chains/copies with NBT, leather damage/dye and fireworks, custom slot overdraw rejected");
    for(int mode=1;mode<4;++mode)
    {
        scene->NavTabDown();
        std::string name="special-mode-"+std::to_string(mode)+".png";
        CaptureCraftingPage(*scene,name.c_str());
    }
    // Fresh 2x2 menu: every eligible entry and no 3x3-only entry.
    gConsoleUIController.CloseAllPlayersScenes(true);
    for(int tick=0;tick<12;++tick) gConsoleUIController.CheckMenuDisplayed();
    if(!gApp.LoadCrafting2x2Menu(0,mc->mPlayer)) return 30;
    scene=dynamic_cast<UIScene_CraftingMenu*>(gConsoleUIController.FindScene(EUIScene_CraftingMenu2x2));
    if(!scene) return 31;
    displayed.clear();
    for(int tab=0;tab<6;++tab)
    {
        CraftingSelectionAccess::Group(*scene,tab);
        for(int col=0;col<CraftingSelectionAccess::FamilyCount(*scene);++col)
            for(int row=0;row<scene->GetRecipeCount(col);++row)
            {
                int id=scene->GetRecipeId(col,row);
                if(required[id].requiresCraftingTable) return 32;
                displayed.insert(id);
            }
        std::string name="2x2-tab-"+std::to_string(tab)+".png";
        CaptureCraftingPage(*scene,name.c_str());
    }
    for(unsigned int id=0;id<recipes->size();++id)
        if((*recipes)[id]->displayInSimpleCrafting() && LegacyCraftingLayout::find(id)
            && !required[id].requiresCraftingTable && !displayed.count(id)) return 33;
    CraftingSelectionAccess::Group(*scene, 0);
    if (scene->GetRecipeCount(1) != 2) return 44;
    CraftingSelectionAccess::Select(*scene, 1, 0);
    CaptureCraftingPage(*scene, "2x2-sticks.png");
    scene->ItemScrollDown();
    if ((*recipes)[CraftingSelectionAccess::SelectedRecipe(*scene)]->getResultItem()->getCount() != 1) return 45;
    CaptureCraftingPage(*scene, "2x2-sticks-bamboo.png");
    scene->ItemScrollUp();
    if ((*recipes)[CraftingSelectionAccess::SelectedRecipe(*scene)]->getResultItem()->getCount() != 4) return 46;
    std::puts("PASS: 2x2 eligibility and all six inventory crafting tabs");
    std::puts("PASS: legacy crafting regression");
    return 0;
}



static int RunLegacyCraftingRegression() { int code = RunLegacyCraftingRegressionImpl(); std::printf("Legacy regression exit: %d\n",code); return code; }
