// Run with run_texture_pack_regression.py and the game client's real FUI assets.
#include "inventory_equipment_runtime_check.hpp"
#include "game/core/DataInputStream.hpp"
#include "game/core/HitResult.hpp"
#include "game/world/block/BlockItem.hpp"
#include "game/world/block/SignBlockEntity.hpp"
#include "game/world/chunk/ChunkSource.hpp"
#include "game/ui/UIScene_CreativeMenu.hpp"
#include "game/ui/ChestMenu.hpp"
#include "game/ui/HopperMenu.hpp"
#include "game/ui/FurnaceMenu.hpp"
#include "game/ui/BrewingStandMenu.hpp"
#include "game/ui/EnchantmentMenu.hpp"
#include "game/ui/AnvilMenu.hpp"
#include "game/ui/HorseInventoryMenu.hpp"
#include "game/ui/BeaconMenu.hpp"
#include "game/entity/mob/Horse.hpp"
#include "game/core/DyeColor.hpp"
#include "game/item/SimpleContainer.hpp"
#include "platform/pc/PcCreativeHotbars.hpp"
#include "game/core/Settings.hpp"
#include "game/core/Socket.hpp"
#include "game/data/MockedLevelStorage.hpp"
#include "game/entity/mob/ItemEntity.hpp"
#include "game/network/CGameNetworkManager.hpp"
#include "game/network/ClientboundContainerSetSlotPacket.hpp"
#include "game/network/ClientPacketListener.hpp"
#include "game/network/Connection.hpp"
#include "game/network/ServerboundContainerClickPacket.hpp"
#include "game/network/ServerboundKeepAlivePacket.hpp"
#include "game/network/ServerGamePacketListenerImpl.hpp"
#include "game/server/MinecraftServer.hpp"
#include "game/server/ServerLevel.hpp"
#include "game/server/ServerPlayer.hpp"
#include "game/server/ServerPlayerGameMode.hpp"
#include "game/ui/AbstractContainerMenu.hpp"
#include "game/ui/CraftingMenu.hpp"
#include "game/ui/UIScene_ClassicCraftingMenu.hpp"
#include "game/ui/fuiRenderNodeStage.hpp"
#include "game/world/LevelData.hpp"
#include "game/world/block/Blocks.hpp"
#include "game/world/generation/PlayerList.hpp"
#include "platform/pc/PcInputEvents.hpp"
#include "platform/pc/PcWindow.hpp"

extern C4JCriticalSection gLocalMutexes[2];
extern std::queue<unsigned char> gLocalQueues[2];
extern Socket::SocketInputStreamLocal* gLocalInputStreams[2];

class ContainerMouseCheckPlayer : public InventoryCheckPlayer
{
public:
    using InventoryCheckPlayer::InventoryCheckPlayer;
    void closeContainer() override { Player::closeContainer(); }
    not_null_ptr<ItemInstance> dropped = ItemInstance::EMPTY;
    not_null_ptr<ItemInstance> reallyDrop(boost::shared_ptr<ItemEntity> entity) override
    {
        dropped = entity->getItem()->copy();
        return dropped;
    }
};

static int RunContainerMouseRegression()
{
#define CHECK_MOUSE(condition) do { if (!(condition)) { std::printf("FAIL line %d: %s\n", __LINE__, #condition); return 1; } } while (false)
    std::setvbuf(stdout, NULL, _IONBF, 0);
    const bool table = std::getenv("LCE_MOUSE_TEST_TABLE") != NULL;
    auto* window = PcWindowHandle();
    const bool smallWindow = std::getenv("LCE_MOUSE_TEST_SMALL") != NULL;
    const int windowWidth = smallWindow ? 1100 : 1600;
    const int windowHeight = smallWindow ? 800 : 900;
    SDL_SetWindowSize(window, windowWidth, windowHeight);
    SDL_PumpEvents();
    gRenderer->StartFrame();
    gConsoleUIController.SetupFont();

    auto* minecraft = Minecraft::GetInstance();
    auto* settings = new LevelSettings(1, GameType::SURVIVAL, false, false, false, LevelType::DEFAULT,
                                       54, 3, 128, false, 0, 0, 0);
    minecraft->mLevel = new MultiPlayerLevel(NULL, settings, 0, Difficulty::NORMAL, 63);
    CGameNetworkManager::sInstance.Initialise();
    Socket::Initialise(NULL);
    auto* listener = new ClientPacketListener(minecraft, new Socket(true), 0);
    CHECK_MOUSE(listener->getConnection() != NULL);
    User user(L"ContainerMouseCheck", L"");
    auto player = boost::shared_ptr<ContainerMouseCheckPlayer>(
        new ContainerMouseCheckPlayer(minecraft, minecraft->mLevel, &user, listener));
    minecraft->mPlayer = player;
    minecraft->mLocalPlayers[0] = player;
    player->mUserIndex = 0;
    minecraft->mGameModes[0] = minecraft->mGameMode = new MultiPlayerGameMode(0, listener, 0, false, false);
    GameSettings::SetGameSettings(0, eGameSetting_ClassicCrafting, true);
    gApp.SetGameStarted(true);
    gConsoleUIController.CloseAllPlayersScenes(true);
    for (int tick = 0; tick < 12; ++tick)
        gConsoleUIController.CheckMenuDisplayed();
    CHECK_MOUSE(table ? gApp.LoadCrafting3x3Menu(0, player, 0, 72, 0) : gApp.LoadInventoryMenu(0, player, false));
    auto* scene = dynamic_cast<UIScene_AbstractContainerMenu*>(gConsoleUIController.FindScene(
        table ? EUIScene_ClassicCraftingMenu : EUIScene_InventoryMenu));
    CHECK_MOUSE(scene != NULL);
    auto* menu = player->mContainerMenu;
    auto inventory = player->mInventory;

    using UI = IUIScene_AbstractContainerMenu;
    const auto grid = table ? UI::ESceneSection_ClassicCraftingGrid : UI::ESceneSection_InventoryCrafting;
    const auto output = table ? UI::ESceneSection_ClassicCraftingResult : UI::ESceneSection_InventoryResult;
    const auto bag = table ? UI::ESceneSection_ClassicCraftingInventory : UI::ESceneSection_InventoryInventory;
    const auto bar = table ? UI::ESceneSection_ClassicCraftingHotbar : UI::ESceneSection_InventoryHotbar;
    const auto slotIndex = [&](UI::ESceneSection section, int index) {
        return scene->getSlot(section, index)->mIndex;
    };
    const auto point = [&](UI::ESceneSection section, int index) {
        auto* node = scene->getSection(section)->getFuiRenderNode();
        auto* panel = node->getRoot()->findNode("MainPanel");
        auto* stage = node->getStage();
        _UIVec2D pos{}, local{}, size{};
        auto* containerScene = static_cast<UI*>(scene);
        containerScene->GetPositionOfSection(section, &pos);
        containerScene->GetItemScreenData(section, index, &local, &size);
        float left, top, width, height;
        gRenderer->GetInterfaceArea(&left, &top, &width, &height);
        int w, h;
        SDL_GetWindowSize(window, &w, &h);
        return _UIVec2D{
            (left + width * (panel->getX() + pos.x + local.x + size.x * 0.5f) / stage->getStageWidth()) * w,
            (top + height * (panel->getY() + pos.y + local.y + size.y * 0.5f) / stage->getStageHeight()) * h};
    };

    SDL_Event focus = {};
    const auto setFocus = [&](bool focused) {
        focus.type = focused ? SDL_EVENT_WINDOW_FOCUS_GAINED : SDL_EVENT_WINDOW_FOCUS_LOST;
        focus.window.windowID = SDL_GetWindowID(window);
        PcInputHandleEvent(focus);
    };
    g_pInput->UnlockPad(0);
    g_pInput->LockPad(4, 0);
    g_pInput->SetMenuDisplayed(0, true);
    setFocus(true);
    const auto tick = [&] {
        g_pInput->Tick();
        gConsoleUIController.tickInput();
        scene->tick();
    };
    scene->tick();
    tick();
    std::printf("input: connected %d locked %d, scene focus %d\n", g_pInput->IsPadConnected(0),
                g_pInput->IsPadLocked(0), scene->hasFocus(0));
    CHECK_MOUSE(g_pInput->UsesKeyboard(0));
    unsigned long long stamp = 1000000000ULL;
    const auto input = [&](Uint32 type, _UIVec2D pos, Uint8 button = SDL_BUTTON_LEFT) {
        SDL_Event event = {};
        event.type = type;
        stamp += 10000000ULL;
        if (type == SDL_EVENT_MOUSE_MOTION)
        {
            event.motion.timestamp = stamp;
            event.motion.windowID = SDL_GetWindowID(window);
            event.motion.x = pos.x;
            event.motion.y = pos.y;
            event.motion.xrel = 3;
        }
        else
        {
            event.button.timestamp = stamp;
            event.button.windowID = SDL_GetWindowID(window);
            event.button.button = button;
            event.button.x = pos.x;
            event.button.y = pos.y;
        }
        PcInputHandleEvent(event);
    };
    const auto down = [&](auto pos, Uint8 button) { input(SDL_EVENT_MOUSE_BUTTON_DOWN, pos, button); };
    const auto move = [&](auto pos) { input(SDL_EVENT_MOUSE_MOTION, pos); };
    const auto up = [&](auto pos, Uint8 button) { input(SDL_EVENT_MOUSE_BUTTON_UP, pos, button); };
    const auto key = [&](SDL_Scancode scancode, bool pressed) {
        SDL_Event event = {};
        event.type = pressed ? SDL_EVENT_KEY_DOWN : SDL_EVENT_KEY_UP;
        event.key.windowID = SDL_GetWindowID(window);
        event.key.scancode = scancode;
        event.key.down = pressed;
        PcInputHandleEvent(event);
    };
    const auto capture = [&](const char* name) {
        int width, height;
        gConsoleUIController.getRenderDimensions(C4JRender::eViewportType_FullScreen, width, height);
        gRenderer->StartFrame();
        const float background[] = {0.17f, 0.19f, 0.22f, 1.0f};
        gRenderer->SetClearColour(background);
        gRenderer->Clear(3);
        scene->render(width, height, C4JRender::eViewportType_FullScreen);
        SaveUiImage(std::string(name) + ".png");
    };
    const auto stack = [](Item* item, int count, int aux = 0) {
        return not_null_ptr<ItemInstance>(new ItemInstance(item, count, aux));
    };
    const auto count = [&](int index) { return menu->getSlot(index)->getItem()->getCount(); };
    const auto set = [&](int index, not_null_ptr<ItemInstance> item) { menu->getSlot(index)->set(item); };
    const auto reset = [&](int count, bool creative = false, Item* item = Items::stick) {
        stamp += 300000000ULL;
        for (int index = 1; index < static_cast<int>(menu->m_slots.size()); ++index)
            set(index, ItemInstance::EMPTY);
        inventory->setCarried(count ? stack(item, count) : ItemInstance::EMPTY);
        player->mAbilities.mInstabuild = creative;
        player->dropped = ItemInstance::EMPTY;
    };
    const auto cursor = [&] { return inventory->getCarried()->getCount(); };
    const auto x = point(grid, 0), y = point(grid, 1), z = point(grid, 2), w = point(grid, 3);
    const auto hot = point(bar, 0), inv = point(bag, 0), result = point(output, 0);
    const _UIVec2D outside{0, 0};
    const int a = slotIndex(grid, 0), b = slotIndex(grid, 1), c = slotIndex(grid, 2), d = slotIndex(grid, 3);
    const int hotbar = slotIndex(bar, 0), storage = slotIndex(bag, 0);
    const auto gesture = [&](Uint8 button, std::initializer_list<_UIVec2D> targets, _UIVec2D release) {
        down(x, button);
        for (auto position : targets)
            move(position);
        up(release, button);
        tick();
    };
    const auto readWire = [&]() {
        // Read through an ordered marker. The send-queue counter can reach zero
        // before the writer thread flushes the packet bytes.
        listener->send(boost::shared_ptr<Packet>(new ServerboundKeepAlivePacket()));
        listener->getConnection()->flush();
        DataInputStream wire(gLocalInputStreams[0]);
        std::vector<boost::shared_ptr<ServerboundContainerClickPacket>> clicks;
        unsigned int packets = 0;
        bool protocolError = false;
        const auto deadline = SDL_GetTicks() + 1000;
        while (SDL_GetTicks() < deadline)
        {
            EnterCriticalSection(&gLocalMutexes[0]);
            const bool ready = !gLocalQueues[0].empty();
            LeaveCriticalSection(&gLocalMutexes[0]);
            if (!ready)
            {
                SDL_Delay(1);
                continue;
            }
            auto packet = Packet::readPacket(&wire, true, packets, protocolError);
            if (packet == NULL || protocolError)
                break;
            if (boost::dynamic_pointer_cast<ServerboundKeepAlivePacket>(packet) != NULL)
                return clicks;
            auto click = boost::dynamic_pointer_cast<ServerboundContainerClickPacket>(packet);
            if (click != NULL)
                clicks.push_back(click);
        }
        std::puts("FAIL: packet capture did not reach the ordered marker");
        std::abort();
    };

    reset(0);
    set(hotbar, stack(Items::stick, 5));
    down(hot, SDL_BUTTON_RIGHT);
    move(x);
    up(x, SDL_BUTTON_RIGHT);
    tick();
    if (cursor() != 3)
    {
        std::printf("right pickup: cursor %d, hotbar %d, slot %d at (%.1f,%.1f), grid (%.1f,%.1f)\n",
                    cursor(), count(hotbar), hotbar, hot.x, hot.y, x.x, x.y);
        capture("failed-pickup");
    }
    CHECK_MOUSE(cursor() == 3 && count(hotbar) == 2 && count(a) == 0);
    CHECK_MOUSE(readWire().size() == 1);

    reset(0);
    set(hotbar, stack(Items::stick, 64));
    down(hot, SDL_BUTTON_LEFT);
    up(hot, SDL_BUTTON_LEFT);
    tick();
    CHECK_MOUSE(cursor() == 64 && count(hotbar) == 0);
    capture("01-picked-up");
    CHECK_MOUSE(readWire().size() == 1);
    down(x, SDL_BUTTON_LEFT);
    move(x);
    tick();
    CHECK_MOUSE(!menu->HasQuickCraftPreview(a) && !menu->HasQuickCraftPreview(-1));
    move(y);
    move(z);
    move(w);
    tick();
    CHECK_MOUSE(cursor() == 64 && count(a) == 0 && menu->HasQuickCraftPreview(a)
                && menu->GetQuickCraftItem(0, a)->getCount() == 16 && menu->GetQuickCraftItem(0, -1)->isEmpty());
    CHECK_MOUSE(readWire().empty());
    capture("02-left-preview");
    up(outside, SDL_BUTTON_LEFT);
    tick();
    CHECK_MOUSE(count(a) == 16 && count(b) == 16 && count(c) == 16 && count(d) == 16 && cursor() == 0);
    CHECK_MOUSE(player->dropped->isEmpty());
    const auto left = readWire();
    CHECK_MOUSE(left.size() == 6 && left.front()->getSlotNum() == -999 && left.front()->getButtonNum() == 0
                && left.back()->getSlotNum() == -999 && left.back()->getButtonNum() == 2);
    for (int index = 1; index <= 4; ++index)
    {
        CHECK_MOUSE(left[index]->getClickType() == ClickType::eClickType_QuickCraft && left[index]->getButtonNum() == 1);
        CHECK_MOUSE(left[index]->getSlotNum() >= a && left[index]->getSlotNum() <= d);
    }
    capture("03-left-final");

    reset(10);
    gesture(SDL_BUTTON_LEFT, {x, y, z}, w);
    CHECK_MOUSE(count(a) == 3 && count(b) == 3 && count(c) == 3 && count(d) == 0 && cursor() == 1);
    for (const int initial : {63, 64})
    {
        reset(10);
        set(a, stack(Items::stick, initial));
        gesture(SDL_BUTTON_LEFT, {x, y}, y);
        CHECK_MOUSE(count(a) == 64 && count(b) == 5 && cursor() == initial - 59);
        reset(10);
        set(a, stack(Items::stick, initial));
        gesture(SDL_BUTTON_RIGHT, {x, y}, y);
        CHECK_MOUSE(count(a) == 64 && count(b) == 1 && cursor() == initial - 55);
    }
    readWire();
    reset(10);
    down(x, SDL_BUTTON_RIGHT);
    move(x);
    move(y);
    move(x);
    move(z);
    tick();
    tick();
    CHECK_MOUSE(count(a) == 0 && cursor() == 10 && menu->GetQuickCraftItem(0, -1)->getCount() == 7);
    capture("04-right-preview");
    up(outside, SDL_BUTTON_RIGHT);
    tick();
    CHECK_MOUSE(count(a) == 1 && count(b) == 1 && count(c) == 1 && cursor() == 7 && player->dropped->isEmpty());
    const auto right = readWire();
    CHECK_MOUSE(right.size() == 5 && right.front()->getButtonNum() == 4 && right.back()->getButtonNum() == 6);
    for (int index = 1; index <= 3; ++index)
        CHECK_MOUSE(right[index]->getButtonNum() == 5);
    capture("05-right-final");

    reset(2);
    gesture(SDL_BUTTON_RIGHT, {x, y, z, inv, hot}, hot);
    CHECK_MOUSE(count(a) == 1 && count(b) == 1 && count(c) == 0 && count(storage) == 0 && count(hotbar) == 0
                && cursor() == 0);
    for (const Uint8 button : {SDL_BUTTON_LEFT, SDL_BUTTON_RIGHT})
    {
        reset(1);
        gesture(button, {x, y}, y);
        CHECK_MOUSE(count(a) == 1 && count(b) == 0 && cursor() == 0);
        reset(1);
        set(a, stack(Items::stick, 64));
        gesture(button, {x, y}, y);
        CHECK_MOUSE(count(a) == 64 && count(b) == 0 && cursor() == 1);
    }

    reset(10);
    gesture(SDL_BUTTON_RIGHT, {}, y);
    CHECK_MOUSE(count(a) == 0 && count(b) == 1 && cursor() == 9);
    set(b, stack(Items::apple, 3));
    gesture(SDL_BUTTON_RIGHT, {}, y);
    CHECK_MOUSE(count(b) == 9 && inventory->getCarried()->getItem() == Items::apple && cursor() == 3);
    gesture(SDL_BUTTON_RIGHT, {}, outside);
    CHECK_MOUSE(cursor() == 2 && player->dropped->getCount() == 1);

    reset(10);
    down(x, SDL_BUTTON_LEFT);
    move(x);
    down(y, SDL_BUTTON_RIGHT);
    move(y);
    up(y, SDL_BUTTON_RIGHT);
    up(y, SDL_BUTTON_LEFT);
    tick();
    CHECK_MOUSE(cursor() == 10 && count(a) == 0 && count(b) == 0 && !menu->HasQuickCraftPreview(-1));
    gesture(SDL_BUTTON_RIGHT, {inv, hot}, z);
    CHECK_MOUSE(count(storage) == 1 && count(hotbar) == 1 && cursor() == 8);

    reset(1, true);
    readWire();
    down(x, SDL_BUTTON_MIDDLE);
    move(x);
    tick();
    CHECK_MOUSE(!menu->HasQuickCraftPreview(-1));
    move(y);
    tick();
    CHECK_MOUSE(menu->GetQuickCraftItem(0, a)->getCount() == 64 && menu->GetQuickCraftItem(0, -1)->getCount() == 64);
    capture("06-creative-preview");
    up(outside, SDL_BUTTON_MIDDLE);
    tick();
    CHECK_MOUSE(count(a) == 64 && count(b) == 64 && cursor() == 0);
    const auto middle = readWire();
    CHECK_MOUSE(middle.size() == 4 && middle.front()->getButtonNum() == 8 && middle.back()->getButtonNum() == 10
                && middle[1]->getButtonNum() == 9 && middle[2]->getButtonNum() == 9);
    capture("07-creative-final");
    reset(64, true);
    set(a, stack(Items::stick, 63));
    set(b, stack(Items::stick, 63));
    gesture(SDL_BUTTON_MIDDLE, {x, y}, y);
    CHECK_MOUSE(count(a) == 64 && count(b) == 64 && cursor() == 62);
    reset(1, true);
    gesture(SDL_BUTTON_MIDDLE, {x}, x);
    CHECK_MOUSE(count(a) == 0 && cursor() == 1);
    reset(0, true);
    set(a, stack(Items::stick, 3));
    gesture(SDL_BUTTON_MIDDLE, {}, x);
    CHECK_MOUSE(count(a) == 3 && cursor() == 64);
    reset(1);
    gesture(SDL_BUTTON_MIDDLE, {x, y}, y);
    CHECK_MOUSE(count(a) == 0 && count(b) == 0 && cursor() == 1);

    reset(3, false, Items::egg);
    set(a, stack(Items::egg, 15));
    gesture(SDL_BUTTON_LEFT, {x, y}, y);
    CHECK_MOUSE(count(a) == 16 && count(b) == 1 && cursor() == 1);
    reset(1, true, Items::ironSword);
    gesture(SDL_BUTTON_MIDDLE, {x, y}, y);
    CHECK_MOUSE(count(a) == 1 && count(b) == 1 && cursor() == 0);
    reset(4, false, Items::coal);
    set(a, stack(Items::coal, 1, 1));
    auto named = stack(Items::coal, 1);
    named->setHoverName(L"Named coal");
    set(b, named);
    gesture(SDL_BUTTON_RIGHT, {x, y, z, inv}, result);
    CHECK_MOUSE(count(a) == 1 && count(b) == 1 && count(c) == 1 && count(storage) == 1 && cursor() == 2);

    reset(2, false, Item::byBlock(Blocks::planks));
    const auto belowX = point(grid, table ? 3 : 2);
    gesture(SDL_BUTTON_RIGHT, {x, belowX, result}, result);
    CHECK_MOUSE(menu->getSlot(0)->getItem()->getItem() == Items::stick);
    down(result, SDL_BUTTON_RIGHT);
    up(result, SDL_BUTTON_RIGHT);
    tick();
    CHECK_MOUSE(inventory->getCarried()->getItem() == Items::stick && cursor() == 4 && count(0) == 0);

    reset(10);
    down(x, SDL_BUTTON_LEFT);
    move(x);
    move(y);
    tick();
    CHECK_MOUSE(menu->HasQuickCraftPreview(-1));
    listener->handleContainerSetSlot(boost::shared_ptr<ClientboundContainerSetSlotPacket>(
        new ClientboundContainerSetSlotPacket(menu->m_containerId, a, stack(Items::apple, 1))));
    up(y, SDL_BUTTON_LEFT);
    tick();
    CHECK_MOUSE(count(a) == 1 && count(b) == 0 && cursor() == 10 && !menu->HasQuickCraftPreview(-1));
    set(a, ItemInstance::EMPTY);
    down(x, SDL_BUTTON_LEFT);
    move(x);
    move(y);
    tick();
    setFocus(false);
    up(y, SDL_BUTTON_LEFT);
    tick();
    setFocus(true);
    tick();
    CHECK_MOUSE(count(a) == 0 && count(b) == 0 && cursor() == 10 && !menu->HasQuickCraftPreview(-1));
    gesture(SDL_BUTTON_RIGHT, {}, y);
    CHECK_MOUSE(count(b) == 1 && cursor() == 9);

    reset(0);
    set(hotbar, stack(Items::stick, 5));
    set(storage, stack(Items::stick, 4));
    gesture(SDL_BUTTON_LEFT, {}, hot);
    down(hot, SDL_BUTTON_LEFT);
    up(hot, SDL_BUTTON_LEFT);
    tick();
    CHECK_MOUSE(cursor() == 5); // a pickup always uses the position of the down event
    reset(0);
    set(hotbar, stack(Items::stick, 5));
    set(storage, stack(Items::stick, 4));
    down(hot, SDL_BUTTON_LEFT);
    up(hot, SDL_BUTTON_LEFT);
    down(hot, SDL_BUTTON_LEFT);
    up(hot, SDL_BUTTON_LEFT);
    tick();
    CHECK_MOUSE(cursor() == 9 && count(storage) == 0);
    reset(0);
    set(hotbar, stack(Items::stick, 5));
    key(SDL_SCANCODE_LSHIFT, true);
    down(hot, SDL_BUTTON_LEFT);
    up(hot, SDL_BUTTON_LEFT);
    key(SDL_SCANCODE_LSHIFT, false);
    tick();
    CHECK_MOUSE(cursor() == 0 && count(hotbar) == 0);
    reset(0);
    set(hotbar, stack(Items::stick, 5));
    set(hotbar + 1, stack(Items::stick, 4));
    key(SDL_SCANCODE_LSHIFT, true);
    down(hot, SDL_BUTTON_LEFT);
    up(hot, SDL_BUTTON_LEFT);
    down(hot, SDL_BUTTON_LEFT);
    up(hot, SDL_BUTTON_LEFT);
    key(SDL_SCANCODE_LSHIFT, false);
    tick();
    CHECK_MOUSE(cursor() == 0 && count(hotbar) == 0 && count(hotbar + 1) == 0);
    reset(0);
    set(storage, stack(Items::stick, 3));
    move(inv);
    key(SDL_SCANCODE_1, true);
    key(SDL_SCANCODE_1, false);
    tick();
    CHECK_MOUSE(cursor() == 0 && count(hotbar) == 3 && count(storage) == 0);
    capture("08-number-swap");

    const auto click = [&](auto position, Uint8 button = SDL_BUTTON_LEFT) {
        down(position, button);
        up(position, button);
    };
    const auto tap = [&](SDL_Scancode code) {
        key(code, true);
        key(code, false);
    };
    const auto swapOrDrop = [&](auto position, SDL_Scancode code) {
        move(position);
        tap(code);
        tick();
    };
    reset(0);
    set(storage, stack(Items::stick, 7));
    swapOrDrop(inv, SDL_SCANCODE_Q);
    CHECK_MOUSE(count(storage) == 6 && player->dropped->getCount() == 1 && cursor() == 0);
    capture("09-drop-one");
    key(SDL_SCANCODE_RCTRL, true);
    tap(SDL_SCANCODE_Q);
    key(SDL_SCANCODE_RCTRL, false);
    tick();
    CHECK_MOUSE(count(storage) == 0 && player->dropped->getCount() == 6 && cursor() == 0);
    capture("10-drop-stack");

    set(storage, stack(Items::stick, 5));
    g_pInput->BeginTextCapture(0);
    swapOrDrop(inv, SDL_SCANCODE_Q);
    g_pInput->EndTextCapture();
    CHECK_MOUSE(count(storage) == 5);
    g_pInput->SetKeyBinding(EControllerActions_Drop, SDL_SCANCODE_G);
    swapOrDrop(inv, SDL_SCANCODE_Q);
    CHECK_MOUSE(count(storage) == 5);
    key(SDL_SCANCODE_LCTRL, true);
    swapOrDrop(inv, SDL_SCANCODE_G);
    key(SDL_SCANCODE_LCTRL, false);
    tick();
    CHECK_MOUSE(count(storage) == 0 && player->dropped->getCount() == 5);
    g_pInput->SetKeyBinding(EControllerActions_Drop, SDL_SCANCODE_Q);

    reset(0, true);
    set(storage, stack(Items::stick, 2));
    g_pInput->SetKeyBinding(EControllerActions_PickBlock, SDL_SCANCODE_G);
    move(inv);
    tap(SDL_SCANCODE_G);
    tick();
    CHECK_MOUSE(cursor() == 64 && count(storage) == 2);
    g_pInput->ResetKeyBindings();

    reset(0);
    set(storage, stack(Item::byId(442), 1));
    swapOrDrop(inv, SDL_SCANCODE_F);
    CHECK_MOUSE(count(storage) == 0 && inventory->getItem(Inventory::OFFHAND_SLOT)->getItem() == Item::byId(442));
    swapOrDrop(inv, SDL_SCANCODE_F);
    CHECK_MOUSE(count(storage) == 1 && inventory->getItem(Inventory::OFFHAND_SLOT)->isEmpty());
    set(storage, stack(Items::stick, 1));
    swapOrDrop(inv, SDL_SCANCODE_F);
    CHECK_MOUSE(count(storage) == 1 && inventory->getItem(Inventory::OFFHAND_SLOT)->isEmpty());
    set(storage, stack(Item::byId(442), 1));
    g_pInput->SetKeyBinding(EControllerActions_SwapOffhand, SDL_SCANCODE_G);
    swapOrDrop(inv, SDL_SCANCODE_F);
    CHECK_MOUSE(count(storage) == 1);
    swapOrDrop(inv, SDL_SCANCODE_G);
    CHECK_MOUSE(count(storage) == 0 && inventory->getItem(Inventory::OFFHAND_SLOT)->getItem() == Item::byId(442));
    g_pInput->SetKeyBinding(EControllerActions_SwapOffhand, SDL_SCANCODE_F);

    reset(0);
    auto planks = [](int size) { return not_null_ptr<ItemInstance>(new ItemInstance(Blocks::planks, size, 0)); };
    const int outputIndex = slotIndex(output, 0);
    set(a, planks(3));
    set(table ? d : c, planks(3)); // two adjacent vertical cells
    CHECK_MOUSE(count(outputIndex) == 4);
    for (int i = 0; i < Inventory::INVENTORY_SIZE; ++i)
        inventory->setItem(i, stack(Items::apple, 64));
    set(hotbar, stack(Items::stick, 61));
    key(SDL_SCANCODE_RSHIFT, true);
    click(result, SDL_BUTTON_RIGHT);
    key(SDL_SCANCODE_RSHIFT, false);
    tick();
    CHECK_MOUSE(count(hotbar) == 61 && count(a) == 3 && count(outputIndex) == 4 && cursor() == 0);
    set(hotbar, ItemInstance::EMPTY);
    swapOrDrop(result, SDL_SCANCODE_1);
    CHECK_MOUSE(count(hotbar) == 4 && count(a) == 2 && count(outputIndex) == 4 && cursor() == 0);
    set(a, planks(3));
    set(table ? d : c, planks(3));
    set(hotbar, stack(Items::stick, 56));
    key(SDL_SCANCODE_RSHIFT, true);
    click(result, SDL_BUTTON_RIGHT);
    key(SDL_SCANCODE_RSHIFT, false);
    tick();
    CHECK_MOUSE(count(hotbar) == 64 && count(a) == 1 && count(outputIndex) == 4 && cursor() == 0);

    reset(0);
    set(hotbar, stack(Items::stick, 10));
    set(storage, stack(Items::stick, 25));
    set(storage + 1, stack(Items::stick, 25));
    auto namedShortcut = stack(Items::stick, 7);
    namedShortcut->setHoverName(L"Do not collect");
    set(storage + 2, namedShortcut);
    set(storage + 3, stack(Items::stick, 25));
    click(hot);
    click(hot);
    tick();
    CHECK_MOUSE(cursor() == 64 && count(hotbar) == 0 && count(storage) == 0
                && count(storage + 1) == 0 && count(storage + 2) == 7 && count(storage + 3) == 21);
    capture("11-double-click");

    reset(0);
    set(hotbar, stack(Items::stick, 5));
    set(hotbar + 1, stack(Items::stick, 4));
    set(hotbar + 2, namedShortcut->copy());
    set(storage, stack(Items::stick, 50));
    key(SDL_SCANCODE_RSHIFT, true);
    click(hot);
    click(hot);
    key(SDL_SCANCODE_RSHIFT, false);
    tick();
    CHECK_MOUSE(cursor() == 0 && count(hotbar) == 0 && count(hotbar + 1) == 0
                && count(hotbar + 2) == 7 && count(storage) == 59);
    capture("12-shift-double-click");

    reset(0, true);
    set(hotbar, namedShortcut->copy());
    set(hotbar + 3, stack(Items::egg, 11));
    CHECK_MOUSE(PcCreativeHotbars::save(0, 7, *inventory));
    set(hotbar, ItemInstance::EMPTY);
    set(hotbar + 3, ItemInstance::EMPTY);
    PcCreativeHotbars::Hotbar preset;
    CHECK_MOUSE(PcCreativeHotbars::load(0, 7, preset));
    CHECK_MOUSE(ItemInstance::matches(preset[0], namedShortcut, true) && preset[1]->isEmpty()
                && preset[3]->getItem() == Items::egg && preset[3]->getCount() == 11);
    CHECK_MOUSE(PcCreativeHotbars::save(0, 7, *inventory));
    CHECK_MOUSE(PcCreativeHotbars::load(0, 7, preset) && preset[0]->isEmpty() && preset[3]->isEmpty());
    std::puts("PASS: shortcuts, NBT collection, full-result shift movement and profile hotbar persistence");

    if (table)
    {
        reset(0);
        set(a, stack(Items::milkBucket, 1));
        set(b, stack(Items::milkBucket, 1));
        set(c, stack(Items::milkBucket, 1));
        set(d, stack(Items::sugar, 1));
        set(d + 1, stack(Items::egg, 1));
        set(d + 2, stack(Items::sugar, 1));
        for (int i = d + 3; i < d + 6; ++i)
            set(i, stack(Items::wheat, 1));
        CHECK_MOUSE(count(outputIndex) == 1);
        key(SDL_SCANCODE_LSHIFT, true);
        click(result);
        key(SDL_SCANCODE_LSHIFT, false);
        tick();
        CHECK_MOUSE(menu->getSlot(a)->getItem()->getItem() == Items::bucket
                    && menu->getSlot(b)->getItem()->getItem() == Items::bucket
                    && menu->getSlot(c)->getItem()->getItem() == Items::bucket
                    && count(outputIndex) == 0 && cursor() == 0 && inventory->getItem(8)->getCount() == 1);
    }
    reset(0);
    auto chestContents = boost::shared_ptr<SimpleContainer>(new SimpleContainer(0, L"Chest test", false, 27));
    ChestMenu chest(inventory, chestContents, player);
    chest.getSlot(0)->set(stack(Items::stick, 10));
    inventory->setItem(9, stack(Items::stick, 61));
    chest.clicked(0, 1, ClickType::eClickType_QuickMove, player);
    CHECK_MOUSE(inventory->getItem(9)->getCount() == 64 && inventory->getItem(8)->getCount() == 7
                && chest.getSlot(0)->getItem()->isEmpty());
    chest.getSlot(2)->set(stack(Items::stick, 61));
    chest.clicked(62, 0, ClickType::eClickType_QuickMove, player);
    CHECK_MOUSE(chest.getSlot(2)->getItem()->getCount() == 64 && chest.getSlot(0)->getItem()->getCount() == 4
                && inventory->getItem(8)->isEmpty());
    chest.clicked(32767, 0, ClickType::eClickType_QuickMove, player);
    CHECK_MOUSE(chest.getSlot(2)->getItem()->getCount() == 64);
    auto hopperContents = boost::shared_ptr<SimpleContainer>(new SimpleContainer(0, L"Hopper test", false, 5));
    HopperMenu hopper(inventory, hopperContents, player);
    inventory->setItem(9, stack(Items::stick, 61));
    hopper.getSlot(0)->set(stack(Items::stick, 10));
    hopper.clicked(0, 0, ClickType::eClickType_QuickMove, player);
    CHECK_MOUSE(inventory->getItem(8)->getCount() == 7 && inventory->getItem(9)->getCount() == 64);
    auto furnaceContents = boost::shared_ptr<SimpleContainer>(new SimpleContainer(0, L"Furnace test", false, 3));
    FurnaceMenu furnace(inventory, furnaceContents);
    inventory->setItem(0, stack(Items::coal, 5));
    furnace.clicked(30, 0, ClickType::eClickType_QuickMove, player);
    CHECK_MOUSE(furnace.getSlot(1)->getItem()->getItem() == Items::coal
                && furnace.getSlot(1)->getItem()->getCount() == 5 && inventory->getItem(0)->isEmpty());
    inventory->setCarried(stack(Items::stick, 7));
    CHECK_MOUSE(!furnace.canQuickCraftInto(furnace.getSlot(2), inventory->getCarried()));
    inventory->setCarried(ItemInstance::EMPTY);
    auto brewingContents = boost::shared_ptr<SimpleContainer>(new SimpleContainer(0, L"Brewing test", false, 5));
    BrewingStandMenu brewing(inventory, brewingContents);
    brewing.getSlot(4)->set(stack(Items::blazePowder, 61));
    inventory->setItem(0, stack(Items::blazePowder, 3));
    brewing.clicked(32, 1, ClickType::eClickType_QuickMove, player);
    CHECK_MOUSE(brewing.getSlot(4)->getItem()->getCount() == 64 && inventory->getItem(0)->isEmpty());
    brewing.getSlot(3)->set(stack(Items::netherWart, 61));
    inventory->setItem(0, stack(Items::netherWart, 2));
    brewing.clicked(32, 0, ClickType::eClickType_QuickMove, player);
    CHECK_MOUSE(brewing.getSlot(3)->getItem()->getCount() == 63 && inventory->getItem(0)->isEmpty());
    CHECK_MOUSE(!brewing.canQuickCraftInto(brewing.getSlot(0), stack(Items::netherWart, 2)));
    EnchantmentMenu enchant(inventory, minecraft->mLevel, BlockPos::ZERO);
    inventory->setItem(0, stack(Items::stick, 3));
    enchant.clicked(29, 0, ClickType::eClickType_QuickMove, player);
    CHECK_MOUSE(enchant.getSlot(0)->getItem()->getCount() == 1 && inventory->getItem(0)->getCount() == 2);
    inventory->setItem(0, stack(Items::dye, 14, DyeColor::BLUE->getItemData()));
    enchant.clicked(29, 1, ClickType::eClickType_QuickMove, player);
    CHECK_MOUSE(enchant.getSlot(1)->getItem()->getCount() == 14 && inventory->getItem(0)->isEmpty());
    auto horse = boost::shared_ptr<Horse>(new Horse(minecraft->mLevel));
    horse->setTamed(true);
    auto horseContents = boost::shared_ptr<SimpleContainer>(new SimpleContainer(0, L"Horse test", false, 2));
    HorseInventoryMenu horseMenu(inventory, horseContents, horse, player);
    inventory->setItem(0, stack(Items::saddle, 1));
    inventory->setItem(8, ItemInstance::EMPTY);
    horseMenu.clicked(29, 1, ClickType::eClickType_QuickMove, player);
    CHECK_MOUSE(horseMenu.getSlot(0)->getItem()->getItem() == Items::saddle && inventory->getItem(0)->isEmpty());
    horseMenu.clicked(0, 0, ClickType::eClickType_QuickMove, player);
    CHECK_MOUSE(horseMenu.getSlot(0)->getItem()->isEmpty() && inventory->getItem(0)->isEmpty()
                && inventory->getItem(8)->getItem() == Items::saddle);
    auto beaconContents = boost::shared_ptr<SimpleContainer>(new SimpleContainer(0, L"Beacon test", false, 1));
    BeaconMenu beacon(inventory, beaconContents);
    inventory->setItem(0, stack(Items::diamond, 1));
    beacon.clicked(28, 0, ClickType::eClickType_QuickMove, player);
    CHECK_MOUSE(beacon.getSlot(0)->getItem()->getItem() == Items::diamond && inventory->getItem(0)->isEmpty());
    CHECK_MOUSE(!beacon.canQuickCraftInto(beacon.getSlot(0), stack(Items::stick, 1)));

    AnvilMenu anvil(inventory, minecraft->mLevel, player);
    player->mExperienceLevel = 20;
    anvil.getSlot(0)->set(stack(Items::apple, 4));
    anvil.setItemName(L"Named anvil stack", false);
    auto renamed = anvil.getSlot(2)->getItem()->copy();
    CHECK_MOUSE(renamed->hasCustomHoverName() && renamed->getCount() == 4
                && anvil.getSlot(2)->mayPickup(player));
    for (int i = 0; i < Inventory::INVENTORY_SIZE; ++i)
        inventory->setItem(i, stack(Items::stick, 64));
    renamed->setCount(61);
    inventory->setItem(8, renamed);
    anvil.clicked(2, 0, ClickType::eClickType_QuickMove, player);
    CHECK_MOUSE(anvil.getSlot(0)->getItem()->getCount() == 4 && inventory->getItem(8)->getCount() == 61
                && player->mExperienceLevel == 20);
    renamed->setCount(60);
    anvil.clicked(2, 0, ClickType::eClickType_QuickMove, player);
    CHECK_MOUSE(anvil.getSlot(0)->getItem()->isEmpty() && inventory->getItem(8)->getCount() == 64
                && player->mExperienceLevel == 19);
    std::puts("PASS: chest, hopper, furnace, brewing, enchanting, horse, beacon and anvil routes");
    if (!table)
    {
        const auto head = point(UI::ESceneSection_InventoryArmor, 0);
        const int headSlot = slotIndex(UI::ESceneSection_InventoryArmor, 0);
        reset(1, true, Items::ironHelmet);
        gesture(SDL_BUTTON_MIDDLE, {head, inv}, inv);
        CHECK_MOUSE(count(headSlot) == 1 && count(storage) == 1 && cursor() == 0);
        reset(3);
        gesture(SDL_BUTTON_RIGHT, {head, inv, hot}, outside);
        CHECK_MOUSE(count(headSlot) == 0 && count(storage) == 1 && count(hotbar) == 1 && cursor() == 1);
    }

    reset(10);
    const auto stage = [&](int slot, int mask) {
        menu->clicked(slot, mask, ClickType::eClickType_QuickCraft, player);
    };
    stage(a, 1); // add without start
    stage(-999, 0);
    stage(a, 1);
    stage(32767, 1);
    stage(-999, 2);
    stage(-999, 0);
    stage(a, 1);
    stage(-999, 6); // changing modes after start invalidates the sequence
    CHECK_MOUSE(count(a) == 0 && cursor() == 10);

    reset(8);
    move(x);
    tick();
    bool handled = false;
    scene->handleInput(0, EControllerActions_MenuPageUp, false, true, false, handled);
    CHECK_MOUSE(handled);
    scene->tick();
    move(y);
    tick();
    CHECK_MOUSE(menu->HasQuickCraftPreview(-1) && menu->GetQuickCraftItem(0, a)->getCount() == 4);
    scene->handleInput(0, EControllerActions_MenuPageUp, false, true, false, handled);
    CHECK_MOUSE(count(a) == 4 && count(b) == 4 && cursor() == 0);

    if (!table)
    {
        auto& network = CGameNetworkManager::sInstance;
        network.HostGame(0, false, true, GameType::SURVIVAL->getId(), eMiniGameId_Any, 0, NULL);
        CHECK_MOUSE(network.IsInSession() && network.GetHostPlayer() != NULL);
        auto* server = new MinecraftServer();
        gMinecraftServer = server;
        server->mSettings = new Settings();
        server->mLevels = arrayWithLength<ServerLevel*>(3, true);
        server->mPlayers = new PlayerList(server, NULL);
        auto* serverSettings = new LevelSettings(1, GameType::ADVENTURE, false, false, false, LevelType::DEFAULT,
                                                 54, 3, 128, false, 0, 0, 0);
        auto* serverLevel = new ServerLevel(server, boost::shared_ptr<LevelStorage>(new MockedLevelStorage()),
                                            new LevelData(serverSettings, L"Container test"), 0);
        server->setLevel(0, serverLevel);
        auto serverPlayer = boost::shared_ptr<ServerPlayer>(new ServerPlayer(
            server, serverLevel, L"ContainerMouseCheck", new ServerPlayerGameMode(serverLevel, NULL)));
        auto* socket = new Socket(network.GetHostPlayer(), false, true);
        auto* connectedClient = new ClientPacketListener(minecraft, socket, 0);
        ServerGamePacketListener serverEndpoint;
        auto* serverConnection = new Connection(socket, L"Container test server", &serverEndpoint);
        serverPlayer->mConnection.reset(new ServerGamePacketListenerImpl(server, serverConnection, serverPlayer));
        minecraft->mGameModes[0] = minecraft->mGameMode = new MultiPlayerGameMode(0, connectedClient, 0, false, false);
        auto* serverMenu = serverPlayer->mContainerMenu;
        inventory->setCarried(stack(Items::apple, 1));
        serverPlayer->initMenu();

        const auto pump = [&](const auto& complete) {
            for (int attempt = 0; attempt < 500; ++attempt)
            {
                serverConnection->tick();
                connectedClient->getConnection()->tick();
                serverConnection->flush();
                connectedClient->getConnection()->flush();
                if (complete())
                    return true;
                SDL_Delay(2);
            }
            return false;
        };
        CHECK_MOUSE(pump([&] { return cursor() == 0; }));
        reset(7);
        serverPlayer->mInventory->setCarried(stack(Items::stick, 7));
        gesture(SDL_BUTTON_RIGHT, {x, y}, outside);
        CHECK_MOUSE(pump([&] {
            return serverMenu->getSlot(a)->getItem()->getCount() == 1
                && serverMenu->getSlot(b)->getItem()->getCount() == 1
                && serverPlayer->mInventory->getCarried()->getCount() == 5;
        }));
        CHECK_MOUSE(cursor() == 5 && count(a) == 1 && count(b) == 1);

        down(x, SDL_BUTTON_LEFT);
        move(x);
        move(y);
        tick();
        CHECK_MOUSE(menu->HasQuickCraftPreview(-1));
        serverMenu->getSlot(a)->set(stack(Items::apple, 1));
        serverMenu->broadcastChanges();
        CHECK_MOUSE(pump([&] { return menu->getSlot(a)->getItem()->getItem() == Items::apple; }));
        up(y, SDL_BUTTON_LEFT);
        tick();
        CHECK_MOUSE(cursor() == 5 && count(a) == 1 && count(b) == 1 && !menu->HasQuickCraftPreview(-1));

        reset(1, true);
        serverMenu->getSlot(a)->set(ItemInstance::EMPTY);
        serverMenu->getSlot(b)->set(ItemInstance::EMPTY);
        serverPlayer->mInventory->setCarried(stack(Items::stick, 1));
        serverPlayer->mAbilities.mInstabuild = false;
        gesture(SDL_BUTTON_MIDDLE, {x, y}, outside);
        CHECK_MOUSE(cursor() == 0 && count(a) == 64 && count(b) == 64); // rejected prediction
        CHECK_MOUSE(pump([&] { return cursor() == 1 && count(a) == 0 && count(b) == 0
                                     && serverMenu->isSynched(serverPlayer); }));
        CHECK_MOUSE(serverPlayer->mInventory->getCarried()->getCount() == 1);
        serverPlayer->mAbilities.mInstabuild = true;
        gesture(SDL_BUTTON_MIDDLE, {x, y}, outside);
        CHECK_MOUSE(pump([&] {
            return serverMenu->getSlot(a)->getItem()->getCount() == 64
                && serverMenu->getSlot(b)->getItem()->getCount() == 64
                && serverPlayer->mInventory->getCarried()->isEmpty();
        }));
        CHECK_MOUSE(cursor() == 0 && count(a) == 64 && count(b) == 64);

        serverMenu->getSlot(storage)->set(stack(Item::byId(442), 1));
        serverMenu->broadcastChanges();
        CHECK_MOUSE(pump([&] { return menu->getSlot(storage)->getItem()->getItem() == Item::byId(442); }));
        swapOrDrop(inv, SDL_SCANCODE_F);
        CHECK_MOUSE(pump([&] {
            return serverMenu->getSlot(storage)->getItem()->isEmpty() && count(storage) == 0
                && serverPlayer->mInventory->getItem(Inventory::OFFHAND_SLOT)->getItem() == Item::byId(442)
                && inventory->getItem(Inventory::OFFHAND_SLOT)->getItem() == Item::byId(442);
        }));
        serverMenu->getSlot(storage)->set(stack(Items::stick, 5));
        serverMenu->broadcastChanges();
        CHECK_MOUSE(pump([&] { return count(storage) == 5; }));
        swapOrDrop(inv, SDL_SCANCODE_Q);
        CHECK_MOUSE(pump([&] { return count(storage) == 4 && serverMenu->getSlot(storage)->getItem()->getCount() == 4; }));
        key(SDL_SCANCODE_RCTRL, true);
        swapOrDrop(inv, SDL_SCANCODE_Q);
        key(SDL_SCANCODE_RCTRL, false);
        CHECK_MOUSE(pump([&] {
            return count(storage) == 0 && serverMenu->getSlot(storage)->getItem()->isEmpty();
        }));

        serverMenu->getSlot(a)->set(planks(3));
        serverMenu->getSlot(b)->set(ItemInstance::EMPTY);
        serverMenu->getSlot(c)->set(planks(3));
        serverMenu->getSlot(hotbar)->set(stack(Items::stick, 52));
        serverMenu->broadcastChanges();
        CHECK_MOUSE(pump([&] { return count(a) == 3 && count(c) == 3 && count(outputIndex) == 4; }));
        key(SDL_SCANCODE_LSHIFT, true);
        click(result);
        key(SDL_SCANCODE_LSHIFT, false);
        tick();
        CHECK_MOUSE(pump([&] {
            return count(hotbar) == 64 && count(a) == 0 && count(c) == 0 && count(outputIndex) == 0
                && serverMenu->getSlot(hotbar)->getItem()->getCount() == 64
                && serverMenu->getSlot(a)->getItem()->isEmpty() && serverMenu->getSlot(c)->getItem()->isEmpty()
                && serverMenu->getSlot(outputIndex)->getItem()->isEmpty() && serverMenu->isSynched(serverPlayer);
        }));
        std::puts("PASS: loopback server counts after QuickCraft, slot updates, offhand, drop and repeat crafting");

        const BlockPos signPos(1, 75, 1);
        serverLevel->getChunkSource()->create(0, 0);
        CHECK_MOUSE(serverLevel->setBlockAndUpdate(signPos.below(), Blocks::stone->defaultBlockState()));
        CHECK_MOUSE(serverLevel->setBlockAndUpdate(signPos, Blocks::standing_sign->defaultBlockState()));
        minecraft->mLevel->setChunkVisible(0, 0, true, false);
        CHECK_MOUSE(minecraft->mLevel->getBlockState(signPos)->getBlock() == Blocks::standing_sign);
        const auto sign = boost::shared_ptr<SignBlockEntity>(new SignBlockEntity());
        minecraft->mLevel->setBlockEntity(signPos, sign);
        CHECK_MOUSE(minecraft->mLevel->getBlockEntity(signPos) == sign);
        sign->mMessages[0] = L"Public text line with excess characters";
        sign->setCreatedPlayer(L"Private test UUID");
        HitResult hit(Vec3::newTemp(1.5, 75.5, 1.5), Direction::UP, signPos);
        auto* oldHit = minecraft->mHitResult;
        minecraft->mHitResult = &hit;
        CHECK_MOUSE(player->pickBlock(false, true));
        minecraft->mHitResult = oldHit;
        const auto plainSignData = [&](Inventory& target) {
            const auto item = target.getSelected();
            if (item->getItem() != Items::sign || !item->hasTag()
                || !item->getTag()->contains(BlockItem::BLOCK_ENTITY_TAG, Tag::TAG_COMPOUND))
                return false;
            return true;
        };
        CHECK_MOUSE(plainSignData(*inventory));
        CHECK_MOUSE(pump([&] { return plainSignData(*serverPlayer->mInventory); }));
        serverPlayer->mContainerMenu->broadcastChanges();
        CHECK_MOUSE(pump([&] { return plainSignData(*inventory); }));
        for (auto target : {inventory, serverPlayer->mInventory})
        {
            CHECK_MOUSE(plainSignData(*target));
            auto* tag = target->getSelected()->getTag()->getCompound(BlockItem::BLOCK_ENTITY_TAG);
            CHECK_MOUSE(tag->size() == 4 && tag->getString(L"Text1") == L"Public text lin"
                        && !tag->contains(L"uuid") && !tag->contains(L"x"));
        }
        gMinecraftServer = NULL;
        std::puts("PASS: sign Pick Block preserves public text and excludes private data on the server");
    }

    reset(10);
    down(x, SDL_BUTTON_LEFT);
    move(x);
    move(y);
    tick();
    CHECK_MOUSE(menu->HasQuickCraftPreview(-1));
    key(SDL_SCANCODE_ESCAPE, true);
    up(y, SDL_BUTTON_LEFT);
    g_pInput->Tick();
    gConsoleUIController.tickInput();
    CHECK_MOUSE(!menu->HasQuickCraftPreview(-1) && count(a) == 0 && count(b) == 0);
    key(SDL_SCANCODE_ESCAPE, false);
    gConsoleUIController.CloseAllPlayersScenes(true);
    gConsoleUIController.SetMenuDisplayed(0, false);
    g_introRunning = 0;
    for (int frame = 0; frame < 12; ++frame)
    {
        g_pInput->Tick();
        gConsoleUIController.tick();
        gConsoleUIController.CheckMenuDisplayed();
    }
    CHECK_MOUSE(gApp.LoadInventoryMenu(0, player, false));
    scene = dynamic_cast<UIScene_AbstractContainerMenu*>(gConsoleUIController.FindScene(EUIScene_InventoryMenu));
    CHECK_MOUSE(scene != NULL);
    menu = player->mContainerMenu;
    inventory->setCarried(stack(Items::stick, 10));
    g_pInput->SetMenuDisplayed(0, true);
    scene->tick();
    tick();
    up(outside, SDL_BUTTON_RIGHT);
    tick();
    CHECK_MOUSE(cursor() == 10);
    gesture(SDL_BUTTON_RIGHT, {}, outside);
    CHECK_MOUSE(cursor() == 9 && player->dropped->getCount() == 1);
    if (table)
    {
        gConsoleUIController.CloseAllPlayersScenes(true);
        for (int frame = 0; frame < 12; ++frame)
        {
            g_pInput->Tick();
            gConsoleUIController.tick();
            gConsoleUIController.CheckMenuDisplayed();
        }
        minecraft->mGameModes[0]->setLocalMode(GameType::CREATIVE);
        player->mAbilities.mInstabuild = true;
        inventory->setCarried(ItemInstance::EMPTY);
        CHECK_MOUSE(gApp.LoadCreativeMenu(0, player, true));
        scene = dynamic_cast<UIScene_CreativeMenu*>(gConsoleUIController.FindScene(EUIScene_CreativeMenu));
        CHECK_MOUSE(scene != NULL);
        menu = player->mContainerMenu;
        scene->tick();
        tick();
        const auto source = point(UI::ESceneSection_CreativeSelector, 0);
        const int selector = slotIndex(UI::ESceneSection_CreativeSelector, 0);
        const auto sample = menu->getSlot(selector)->getItem()->copy();
        CHECK_MOUSE(!sample->isEmpty());
        swapOrDrop(source, SDL_SCANCODE_1);
        CHECK_MOUSE(inventory->getItem(0)->sameItem(sample)
                    && inventory->getItem(0)->getCount() == sample->getMaxStackSize());
        capture("13-creative-number");
        key(SDL_SCANCODE_C, true);
        tap(SDL_SCANCODE_2);
        key(SDL_SCANCODE_C, false);
        tick();
        inventory->setItem(0, ItemInstance::EMPTY);
        key(SDL_SCANCODE_X, true);
        tap(SDL_SCANCODE_2);
        key(SDL_SCANCODE_X, false);
        tick();
        CHECK_MOUSE(inventory->getItem(0)->sameItem(sample)
                    && inventory->getItem(0)->getCount() == sample->getMaxStackSize());
        capture("14-creative-hotbar-restored");
        const auto creativeHotbar = point(UI::ESceneSection_CreativeHotbar, 0);
        swapOrDrop(creativeHotbar, SDL_SCANCODE_Q);
        CHECK_MOUSE(inventory->getItem(0)->getCount() == sample->getMaxStackSize() - 1);
        std::puts("PASS: Creative catalog number key, hotbar save/load and drop");

        gConsoleUIController.CloseAllPlayersScenes(true);
        g_pInput->SetMenuDisplayed(0, false);
        g_pInput->SetContainerPointerTarget(NULL);
        setFocus(true);
        key(SDL_SCANCODE_C, true);
        g_pInput->Tick();
        CHECK_MOUSE(!g_pInput->ConsumeCreativeCraftingPress(0));
        tap(SDL_SCANCODE_3);
        g_pInput->Tick();
        int slot = -1;
        int wheel = 0;
        C_4JInput::ContainerPointerEvent::Phase action;
        CHECK_MOUSE(g_pInput->ConsumeHotbarInput(0, &slot, &wheel, &action) && slot == 2 && wheel == 0
                    && action == C_4JInput::ContainerPointerEvent::SaveHotbar);
        key(SDL_SCANCODE_C, false);
        g_pInput->Tick();
        CHECK_MOUSE(!g_pInput->ConsumeCreativeCraftingPress(0));
        tap(SDL_SCANCODE_C);
        g_pInput->Tick();
        CHECK_MOUSE(g_pInput->ConsumeCreativeCraftingPress(0));
        std::puts("PASS: Creative world chord waits for digit without opening the catalogue");
    }
    if (!table)
    {
        inventory->setCarried(stack(Items::stick, 10));
        down(x, SDL_BUTTON_LEFT);
        move(x);
        move(y);
        tick();
        CHECK_MOUSE(menu->HasQuickCraftPreview(-1));
        listener->onDisconnect(DisconnectPacket::eDisconnectReason_ConnectionClosed, NULL);
        up(outside, SDL_BUTTON_LEFT);
        tick();
        CHECK_MOUSE(!menu->HasQuickCraftPreview(-1) && cursor() == 10);
    }
    std::puts("PASS: gamepad quick-craft toggle and Escape cancellation with a queued release");

    std::printf("PASS: %s SDL container gestures, real FUI preview, and serialized click packets\n",
                table ? "3x3" : "2x2");
    return 0;
#undef CHECK_MOUSE
}
