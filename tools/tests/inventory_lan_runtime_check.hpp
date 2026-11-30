// Run the PC game loop against a dedicated server with two client processes.
#include "game/core/ConsoleUIController.hpp"
#include "game/core/Direction.hpp"
#include "game/core/Minecraft.hpp"
#include "game/item/Inventory.hpp"
#include "game/item/ItemInstance.hpp"
#include "game/item/Items.hpp"
#include "game/network/CGameNetworkManager.hpp"
#include "game/ui/UIScene_ContainerMenu.hpp"
#include "game/ui/fuiRenderNodeStage.hpp"
#include "game/util/Vec3.hpp"
#include "game/world/Level.hpp"
#include "game/world/block/BlockState.hpp"
#include "game/world/block/Blocks.hpp"
#include "game/world/generation/MultiPlayerGameMode.hpp"
#include "game/world/generation/MultiplayerLocalPlayer.hpp"
#include "platform/pc/PcInputEvents.hpp"
#include "platform/pc/PcLaunchOptions.hpp"
#include "platform/pc/PcWindow.hpp"

#include <cstdio>
#include <cstdlib>
#include <fstream>

static int PollInventoryLan()
{
    static int phase = 0;
    static int frames = 0;
    static Uint64 sentAt = 0;
    const bool first = std::getenv("LCE_INVENTORY_TEST_DEPOSITOR") != NULL;
    if (++frames >= 20 && std::ifstream("race-abort"))
        return 4;
    if (frames == 20)
    {
        std::setvbuf(stdout, NULL, _IONBF, 0);
        gProfile->SetPrimaryPad(0);
        if (CGameNetworkManager::sInstance.JoinServerAddress(PcGetLaunchOptions().join) != 0)
            return 1;
    }
    auto* minecraft = Minecraft::GetInstance();
    if (!gApp.GetGameStarted() || !minecraft->mPlayer || !minecraft->mLevel || !minecraft->mGameMode)
        return -1;

    auto player = minecraft->mPlayer;
    const auto inventory = player->mInventory;
    const auto sticks = [&] {
        int total = 0;
        for (int i = 0; i < Inventory::INVENTORY_SIZE; ++i)
            if (inventory->getItem(i)->getItem() == Items::stick)
                total += inventory->getItem(i)->getCount();
        return total;
    };
    if (phase == 0 && (!first || sticks() == 64))
    {
        const BlockPos origin(player->mX, player->mY, player->mZ);
        for (int x = -2; x <= 2 && phase == 0; ++x)
        for (int z = -2; z <= 2 && phase == 0; ++z)
        for (int y = -1; y <= 1 && phase == 0; ++y)
        {
            const BlockPos chest = origin.offset(x, y, z);
            if (minecraft->mLevel->getBlockState(chest)->getBlock() != Blocks::chest)
                continue;
            bool used = false;
            minecraft->mGameMode->useItemOn(player, minecraft->mLevel, chest, Direction::UP,
                Vec3::newTemp(chest.x + 0.5, chest.y + 0.8, chest.z + 0.5),
                InteractionHand::eInteractionHand_MainHand, false, &used);
            phase = 1;
        }
    }
    auto* scene = dynamic_cast<UIScene_ContainerMenu*>(gConsoleUIController.FindScene(EUIScene_ContainerMenu));
    if (phase < 1 || !scene)
        return -1;

    using UI = IUIScene_AbstractContainerMenu;
    const auto section = UI::ESceneSection_ContainerChest;
    auto* chestSlot = scene->getSlot(section, 0);
    const auto sendInput = [&](bool deposit) {
        auto* window = PcWindowHandle();
        const auto id = SDL_GetWindowID(window);
        SDL_Event event = {};
        event.type = SDL_EVENT_WINDOW_FOCUS_GAINED;
        event.window.windowID = id;
        PcInputHandleEvent(event);
        auto* node = scene->getSection(section)->getFuiRenderNode();
        auto* panel = node->getRoot()->findNode("MainPanel");
        auto* stage = node->getStage();
        _UIVec2D pos{}, local{}, size{};
        scene->GetPositionOfSection(section, &pos);
        scene->GetItemScreenData(section, 0, &local, &size);
        float left, top, width, height;
        gRenderer->GetInterfaceArea(&left, &top, &width, &height);
        int windowWidth, windowHeight;
        SDL_GetWindowSize(window, &windowWidth, &windowHeight);
        const float x = (left + width * (panel->getX() + pos.x + local.x + size.x / 2) / stage->getStageWidth()) * windowWidth;
        const float y = (top + height * (panel->getY() + pos.y + local.y + size.y / 2) / stage->getStageHeight()) * windowHeight;
        const auto key = [&](Uint32 type, SDL_Scancode scancode) {
            SDL_Event keyEvent = {};
            keyEvent.type = type;
            keyEvent.key.windowID = id;
            keyEvent.key.scancode = scancode;
            keyEvent.key.timestamp = SDL_GetTicksNS();
            PcInputHandleEvent(keyEvent);
        };
        event = {};
        event.type = SDL_EVENT_MOUSE_MOTION;
        event.motion.windowID = id;
        event.motion.x = x;
        event.motion.y = y;
        event.motion.xrel = 3;
        event.motion.timestamp = SDL_GetTicksNS();
        PcInputHandleEvent(event);
        if (deposit)
        {
            key(SDL_EVENT_KEY_DOWN, SDL_SCANCODE_1);
            key(SDL_EVENT_KEY_UP, SDL_SCANCODE_1);
        }
        else
        {
            key(SDL_EVENT_KEY_DOWN, SDL_SCANCODE_LSHIFT);
            for (Uint32 type : {SDL_EVENT_MOUSE_BUTTON_DOWN, SDL_EVENT_MOUSE_BUTTON_UP})
            {
                event = {};
                event.type = type;
                event.button.windowID = id;
                event.button.button = SDL_BUTTON_RIGHT;
                event.button.x = x;
                event.button.y = y;
                event.button.timestamp = SDL_GetTicksNS();
                PcInputHandleEvent(event);
            }
            key(SDL_EVENT_KEY_UP, SDL_SCANCODE_LSHIFT);
        }
    };

    if (phase == 1 && scene->hasFocus(0))
    {
        g_pInput->UnlockPad(0);
        g_pInput->LockPad(4, 0);
        g_pInput->SetMenuDisplayed(0, true);
        for (int i = 0; i < 2; ++i)
        {
            g_pInput->Tick();
            gConsoleUIController.tickInput();
            scene->tick();
        }
        if (first)
        {
            if (inventory->getItem(0)->getCount() != 64)
                return 2;
            sendInput(true);
        }
        phase = 2;
    }
    if (phase == 2 && chestSlot->getItem()->getCount() == 64 && sticks() == 0)
    {
        std::puts("READY shared chest has 64 sticks");
        phase = 3;
    }
    if (phase == 3 && std::ifstream("race-go"))
    {
        sendInput(false);
        g_pInput->Tick();
        gConsoleUIController.tickInput();
        std::printf("PREDICTED %d sticks\n", sticks());
        sentAt = SDL_GetTicks();
        phase = 4;
    }
    if (phase == 4 && SDL_GetTicks() - sentAt >= 3000 && chestSlot->getItem()->isEmpty())
    {
        if (sticks() != 0 && sticks() != 64)
            return 3;
        std::printf("PASS: LAN shared chest empty, client inventory has %d sticks\n", sticks());
        phase = 5;
    }
    if (phase == 5 && std::ifstream("race-finish"))
        return 0;
    return -1;
}
