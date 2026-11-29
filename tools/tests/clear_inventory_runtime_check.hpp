#include "inventory_equipment_runtime_check.hpp"

static int RunClearInventoryRegression()
{
    std::setvbuf(stdout, NULL, _IONBF, 0);
    Minecraft* mc = Minecraft::GetInstance();
    mc->mLevel = new MultiPlayerLevel(NULL, new LevelSettings(1, GameType::SURVIVAL, false, false, false,
        LevelType::DEFAULT, 54, 3, 128, false, 0, 0, 0), 0, Difficulty::NORMAL, 63);
    User user(L"ClearInventoryCheck", L"");
    mc->mPlayer.reset(new InventoryCheckPlayer(mc, mc->mLevel, &user, NULL));
    mc->mLocalPlayers[0] = mc->mPlayer;
    mc->mPlayer->mUserIndex = 0;
    mc->mGameModes[0] = mc->mGameMode = new MultiPlayerGameMode(0, NULL, 0, false, false);
    auto inventory = mc->mPlayer->mInventory;
    const auto stack = [](Item* item, int count, int data = 0) {
        return not_null_ptr<ItemInstance>(new ItemInstance(item, count, data));
    };

    // Exercise every logical slot, especially armor (36-39) and offhand (40).
    for (unsigned int slot = 0; slot < inventory->getContainerSize(); ++slot)
    {
        inventory->setItem(slot, stack(Items::apple, 3));
        if (inventory->clearInventory(NULL, -1, 0, NULL) != 3
            || inventory->getItem(slot)->getCount() != 3) return 2;
        std::printf("CLEAR slot %u\n", slot);
        if (inventory->clearInventory(NULL, -1, -1, NULL) != 3
            || !inventory->getItem(slot)->isEmpty()) return 3;
    }
    std::puts("PASS: clear removes all 41 inventory slots; count-only preserves them");

    inventory->setItem(0, stack(Items::apple, 3));
    inventory->setItem(39, stack(Items::apple, 4));
    inventory->setItem(40, stack(Items::apple, 5));
    inventory->setCarried(stack(Items::apple, 6));
    if (inventory->clearInventory(Items::apple, -1, 5, NULL) != 5
        || !inventory->getItem(0)->isEmpty() || inventory->getItem(39)->getCount() != 2
        || inventory->getItem(40)->getCount() != 5 || inventory->getCarried()->getCount() != 6) return 4;
    if (inventory->clearInventory(NULL, -1, -1, NULL) != 13
        || !inventory->isEmpty() || !inventory->getCarried()->isEmpty()) return 5;

    inventory->setCarried(stack(Items::arrow, 7));
    if (inventory->clearInventory(Items::apple, -1, -1, NULL) != 0
        || inventory->getCarried()->getCount() != 7) return 6;
    if (inventory->clearInventory(Items::arrow, -1, 0, NULL) != 7
        || inventory->getCarried()->getCount() != 7) return 7;
    if (inventory->clearInventory(Items::arrow, -1, 2, NULL) != 2
        || inventory->getCarried()->getCount() != 5) return 8;
    if (inventory->clearInventory(NULL, -1, -1, NULL) != 5) return 9;

    inventory->setItem(40, stack(Items::dye, 3, 2));
    inventory->setCarried(stack(Items::dye, 4, 3));
    if (inventory->clearInventory(Items::dye, 2, -1, NULL) != 3
        || !inventory->getItem(40)->isEmpty() || inventory->getCarried()->getCount() != 4) return 10;
    if (inventory->clearInventory(Items::dye, 3, -1, NULL) != 4
        || !inventory->getCarried()->isEmpty()) return 11;
    if (inventory->clearInventory(NULL, -1, -1, NULL) != 0) return 12;
    std::puts("PASS: clear inventory regression");
    return 0;
}
