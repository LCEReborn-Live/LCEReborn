#include "game/world/generation/MultiplayerLocalPlayer.hpp"
#include "platform/pc/PcInputEvents.hpp"

// Run with run_texture_pack_regression.py --poll and a copied flat --world save.
static int CheckPcSprintRegression()
{
    enum class Stage { EnterWorld, Forward, Left, Right, Backward, Restart, Release };
    static Stage stage = Stage::EnterWorld;
    static int checkAtTick = 0;
    static int settledAtTick = -1;
    static int sprintRestartDeadline = 0;

    PcStartWorldTick();
    Minecraft* minecraft = Minecraft::GetInstance();
    if (!PcInWorld())
        return -1;
    const auto& player = minecraft->mPlayer;
    const int pad = player->mUserIndex;
    // The fixture may have loaded with a first-run prompt.
    g_pInput->SetMenuDisplayed(pad, false);
    if (minecraft->mTicks < checkAtTick)
        return -1;

    auto key = [](SDL_Scancode scancode, bool down) {
        SDL_Event event = {};
        event.type = down ? SDL_EVENT_KEY_DOWN : SDL_EVENT_KEY_UP;
        event.key.scancode = scancode;
        event.key.down = down;
        PcInputHandleEvent(event);
    };
    // Allow the game loop to consume the input and run its movement tick.
    checkAtTick = minecraft->mTicks + 2;
    switch (stage)
    {
    case Stage::EnterWorld:
        if (settledAtTick < 0)
        {
            gConsoleUIController.CloseAllPlayersScenes(true);
            settledAtTick = minecraft->mTicks + 10;
        }
        if (minecraft->mTicks < settledAtTick)
            return -1;
        if (!player->mOnGround)
            return -1;
        {
            SDL_Event focus = {};
            focus.type = SDL_EVENT_WINDOW_FOCUS_GAINED;
            focus.window.windowID = SDL_GetWindowID(PcWindowHandle());
            PcInputHandleEvent(focus);
        }
        key(SDL_SCANCODE_W, true);
        key(SDL_SCANCODE_LCTRL, true);
        stage = Stage::Forward;
        return -1;
    case Stage::Forward:
        if (!player->isSprinting())
        {
            std::printf("FAIL: W + Ctrl did not start a sprint (keyboard=%d, forward=%f, sprint input=%d, menu=%d)\n",
                        g_pInput->UsesKeyboard(pad), g_pInput->GetJoypadStick_LY(pad, true),
                        g_pInput->ButtonDown(pad, EControllerActions_Sprint), gConsoleUIController.GetMenuDisplayed(pad));
            return 1;
        }
        key(SDL_SCANCODE_LCTRL, false);
        key(SDL_SCANCODE_A, true);
        stage = Stage::Left;
        return -1;
    case Stage::Left:
        if (!player->isSprinting())
        {
            std::printf("FAIL: W + A canceled a sprint\n");
            return 2;
        }
        key(SDL_SCANCODE_A, false);
        key(SDL_SCANCODE_D, true);
        stage = Stage::Right;
        return -1;
    case Stage::Right:
        if (!player->isSprinting())
        {
            std::printf("FAIL: W + D canceled a sprint\n");
            return 3;
        }
        key(SDL_SCANCODE_D, false);
        key(SDL_SCANCODE_S, true);
        stage = Stage::Backward;
        return -1;
    case Stage::Backward:
        if (player->isSprinting())
        {
            std::printf("FAIL: pressing S did not stop the sprint\n");
            return 4;
        }
        key(SDL_SCANCODE_S, false);
        key(SDL_SCANCODE_LCTRL, true);
        sprintRestartDeadline = minecraft->mTicks + 30;
        stage = Stage::Restart;
        return -1;
    case Stage::Restart:
        if (!player->isSprinting())
        {
            if (minecraft->mTicks < sprintRestartDeadline)
                return -1;
            std::printf("FAIL: the sprint did not restart\n");
            return 5;
        }
        key(SDL_SCANCODE_LCTRL, false);
        key(SDL_SCANCODE_W, false);
        stage = Stage::Release;
        return -1;
    case Stage::Release:
        if (player->isSprinting())
        {
            std::printf("FAIL: releasing W did not stop the sprint\n");
            return 6;
        }
        std::printf("PASS: PC sprint with W + A/D, S, and W release\n");
        return 0;
    }
    return 7;
}

static int PollPcSprintRegression()
{
    if (CheckPcSprintRegression() >= 0)
    {
        std::fflush(stdout);
        PcRequestExit();
    }
    return -1;
}
