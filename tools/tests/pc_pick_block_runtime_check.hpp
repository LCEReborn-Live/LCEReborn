#include "game/client/render/TexturePackRepository.hpp"
#include "game/core/DLCPack.hpp"
#include "platform/pc/KeyboardMouse.hpp"

static int CheckPcPickBlockAndOldTextures()
{
    PcKeyboardMouse input;
    input.SetDefaultBindings();
    SDL_Event mouse = {};
    mouse.button.button = SDL_BUTTON_MIDDLE;
    const auto click = [&] {
        mouse.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
        input.HandleEvent(mouse, EPcInputContext_Game, true);
        mouse.type = SDL_EVENT_MOUSE_BUTTON_UP;
        input.HandleEvent(mouse, EPcInputContext_Game, true);
    };
    const auto update = [&](EPcInputContext context) { input.Update(context, 0.5f, 0.1f); };

    click();
    update(EPcInputContext_Game);
    if (!input.ActionPressed(EControllerActions_PickBlock))
        return 1;
    for (int frame = 0; frame < 4; ++frame)
        update(EPcInputContext_Game);
    bool includeData = true;
    if (input.ActionPressed(EControllerActions_PickBlock) || !input.ConsumePickBlock(includeData)
        || includeData || input.ConsumePickBlock(includeData))
        return 2;

    SDL_Event control = {};
    control.key.scancode = SDL_SCANCODE_LCTRL;
    control.type = SDL_EVENT_KEY_DOWN;
    input.HandleEvent(control, EPcInputContext_Game, true);
    click();
    control.type = SDL_EVENT_KEY_UP;
    input.HandleEvent(control, EPcInputContext_Game, true);
    update(EPcInputContext_Game);
    update(EPcInputContext_Game);
    if (!input.ConsumePickBlock(includeData) || !includeData)
        return 3;

    input.SetBindings(EPcInputContext_Game, EControllerActions_PickBlock, {SDL_SCANCODE_K});
    SDL_Event key = {};
    key.key.scancode = SDL_SCANCODE_K;
    key.type = SDL_EVENT_KEY_DOWN;
    input.HandleEvent(key, EPcInputContext_Game, true);
    key.type = SDL_EVENT_KEY_UP;
    input.HandleEvent(key, EPcInputContext_Game, true);
    update(EPcInputContext_Game);
    update(EPcInputContext_Game);
    if (!input.ConsumePickBlock(includeData) || includeData)
        return 4;

    input.SetDefaultBindings();
    click();
    update(EPcInputContext_Menu);
    update(EPcInputContext_Game);
    if (input.ConsumePickBlock(includeData))
        return 5;
    click();
    input.ReleaseAll();
    if (input.ConsumePickBlock(includeData))
        return 6;
    std::puts("PASS: a single pick survives render frames, preserves Ctrl and custom bindings, and clears on menu/focus loss");

    constexpr unsigned int fixtureOldTexturesId = 9141866;
    TexturePackRepository* packs = Minecraft::GetInstance()->mTexturePackRepository;
    gApp.StartInstallDLCProcess(0);
    for (int attempt = 0; attempt < 10000 && !gApp.DLCInstallProcessCompleted(); ++attempt)
    {
        gStorage->Tick();
        PcPumpEvents();
        SDL_Delay(1);
    }
    TexturePack* oldTextures = packs->getTexturePackById(fixtureOldTexturesId);
    if (oldTextures == NULL || packs->getTexturePackCount() < 3
        || packs->getTexturePackByIndex(0) != TexturePackRepository::defaultTexturePack
        || packs->getTexturePackByIndex(1) != oldTextures)
    {
        std::puts("FAIL: Old Textures pack is not second alongside the other DLC");
        return 7;
    }
    DLCPack* root = gApp.mDLCManager.getPack(L"Old_Textures");
    int matchingPacks = 0;
    for (int index = 0; index < packs->getTexturePackCount(); ++index)
        matchingPacks += packs->getTexturePackByIndex(index)->getId() == fixtureOldTexturesId;
    if (root == NULL || root->GetRootPath().find(L"WiiU/DLC/Old_Textures") == std::wstring::npos
        || matchingPacks != 1)
    {
        std::fwprintf(stderr, L"FAIL: Old Textures registration count %d, root '%ls'\n",
                      matchingPacks, root == NULL ? L"" : root->GetRootPath().c_str());
        return 8;
    }
    if (!packs->selectTexturePackById(fixtureOldTexturesId, false))
        return 9;
    for (int attempt = 0; attempt < 10000 && oldTextures->isLoadingData(); ++attempt)
    {
        gStorage->Tick();
        PcPumpEvents();
        SDL_Delay(1);
    }
    if (!oldTextures->hasValidData())
    {
        std::puts("FAIL: the bundled Old Textures data PCK could not be mounted");
        return 10;
    }
    std::puts("PASS: bundled Old Textures appears second and registers once");
    return 0;
}
