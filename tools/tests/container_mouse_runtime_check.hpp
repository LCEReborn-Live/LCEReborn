// Run with run_texture_pack_regression.py and the game client's real FUI assets.
#include "inventory_equipment_runtime_check.hpp"
#include "game/core/DataInputStream.hpp"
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
    auto* tableScene = dynamic_cast<UIScene_ClassicCraftingMenu*>(scene);
    auto* inventoryScene = dynamic_cast<UIScene_InventoryMenu*>(scene);
    const auto slotIndex = [&](UI::ESceneSection section, int index) {
        return scene->getSlot(section, index)->mIndex;
    };
    const auto point = [&](UI::ESceneSection section, int index) {
        auto* node = scene->getSection(section)->getFuiRenderNode();
        auto* panel = node->getRoot()->findNode("MainPanel");
        auto* stage = node->getStage();
        _UIVec2D pos{}, local{}, size{};
        if (table)
        {
            tableScene->GetPositionOfSection(section, &pos);
            tableScene->GetItemScreenData(section, index, &local, &size);
        }
        else
        {
            inventoryScene->GetPositionOfSection(section, &pos);
            inventoryScene->GetItemScreenData(section, index, &local, &size);
        }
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
        server->mSettings = new Settings();
        server->mLevels = arrayWithLength<ServerLevel*>(3, true);
        server->mPlayers = new PlayerList(server, NULL);
        auto* serverSettings = new LevelSettings(1, GameType::ADVENTURE, false, false, false, LevelType::DEFAULT,
                                                 54, 3, 128, false, 0, 0, 0);
        auto* serverLevel = new ServerLevel(server, boost::shared_ptr<LevelStorage>(new MockedLevelStorage()),
                                            new LevelData(serverSettings, L"Container test"), 0);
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
        std::puts("PASS: loopback client/server commits, server slot update, and rejected Creative prediction");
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
