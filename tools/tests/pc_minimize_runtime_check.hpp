#include "game/world/generation/MultiplayerLocalPlayer.hpp"

// Run with run_texture_pack_regression.py --poll and a copied --world save.
static int CheckPcMinimizeRegression()
{
    enum class Stage { Menu, MenuMinimized, MenuRestored, World, WorldMinimized, WorldRestored };
    static Stage stage = Stage::Menu;
    static int ticksBefore = 0;
    static Uint64 minimizedAt = 0;
    static int cycles = 0;
    static bool drawableWhileMinimized = false;

    SDL_Window* window = PcWindowHandle();
    Minecraft* minecraft = Minecraft::GetInstance();
    const bool minimized = (SDL_GetWindowFlags(window) & SDL_WINDOW_MINIMIZED) != 0;
    int width = 0;
    int height = 0;
    PcWindowGetDrawableSize(&width, &height);

    switch (stage)
    {
    case Stage::Menu:
    case Stage::World:
        if (stage == Stage::World)
        {
            PcStartWorldTick();
            if (!PcInWorld() || !minecraft->mPlayer->mOnGround)
                return -1;
        }
        if (width <= 0 || height <= 0 || (SDL_GetWindowFlags(window) & SDL_WINDOW_HIDDEN) != 0)
            return -1;
        ticksBefore = minecraft->mTicks;
        if (!SDL_MinimizeWindow(window) || !SDL_SyncWindow(window))
        {
            std::printf("FAIL: SDL could not minimize the window: %s\n", SDL_GetError());
            return 1;
        }
        minimizedAt = SDL_GetTicks();
        stage = stage == Stage::Menu ? Stage::MenuMinimized : Stage::WorldMinimized;
        return -1;

    case Stage::MenuMinimized:
    case Stage::WorldMinimized:
        if (!minimized)
        {
            std::printf("FAIL: SDL did not enter the minimized state\n");
            return 2;
        }
        if (!drawableWhileMinimized && (width != 0 || height != 0))
        {
            drawableWhileMinimized = true;
            std::printf("FAIL: minimized window still reports a %dx%d drawable\n", width, height);
        }
        if (SDL_GetTicks() - minimizedAt < 500)
            return -1;
        if (stage == Stage::WorldMinimized && minecraft->mTicks <= ticksBefore)
        {
            std::printf("FAIL: world stopped ticking while minimized\n");
            return 3;
        }
        if (!SDL_RestoreWindow(window) || !SDL_SyncWindow(window))
        {
            std::printf("FAIL: SDL could not restore the window: %s\n", SDL_GetError());
            return 4;
        }
        stage = stage == Stage::MenuMinimized ? Stage::MenuRestored : Stage::WorldRestored;
        return -1;

    case Stage::MenuRestored:
    case Stage::WorldRestored:
        if (minimized || width <= 0 || height <= 0)
        {
            std::printf("FAIL: restored window has no drawable\n");
            return 5;
        }
        if (stage == Stage::WorldRestored && ++cycles == 5)
        {
            if (drawableWhileMinimized)
                return 6;
            std::printf("PASS: PC minimize and restore in menu and five times in world\n");
            return 0;
        }
        stage = Stage::World;
        return -1;
    }
    return 7;
}

static int PollPcMinimizeRegression()
{
    if (CheckPcMinimizeRegression() >= 0)
    {
        std::fflush(stdout);
        PcRequestExit();
    }
    return -1;
}
