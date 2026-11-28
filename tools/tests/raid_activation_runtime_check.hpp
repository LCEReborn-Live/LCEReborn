#pragma once
#include "raid_ui_runtime_check.hpp"

inline int RunRaidActivationRegression()
{
    auto* minecraft = Minecraft::GetInstance();
    auto* world = new MultiPlayerLevel(nullptr, new LevelSettings(1, GameType::SURVIVAL, false, false, false,
        LevelType::DEFAULT, 54, 3, 128, false, 0, 0, 0), 0, Difficulty::NORMAL, 63);
    User user(L"RaidActivationCheck", L"");
    minecraft->mPlayer = boost::shared_ptr<MultiplayerLocalPlayer>(
        new MultiplayerLocalPlayer(minecraft, world, &user, nullptr));
    minecraft->mPlayer->mUserIndex = 0;
    auto* renderer = minecraft->mGameRenderer;
    const ScreenSizeCalculator screen(minecraft->mOptions, -1);
    for (const auto* icon : {L"village_hero_effect", L"bad_omen_effect"})
    {
        const ResourceLocation texture(std::wstring(L"misc/") + icon);
        renderer->displayIconActivation(&texture, 0);
        for (int tick : {0, 8, 20, 32, 39})
        {
            const float background[] = {.15f, .2f, .25f, 1};
            gRenderer->StartFrame();
            gRenderer->SetLayout(Renderer::ELayout_Interface);
            gRenderer->SetClearColour(background);
            gRenderer->Clear(3);
            renderer->setupGuiScreen(-1);
            renderer->renderItemActivationAnimation(screen.getWidth(), screen.getHeight(), tick + .5f);
            // Submit the renderer's pending vertex batch before reading GL pixels.
            gRenderer->StartFrame();
            GLint viewport[4];
            Gl::GetIntegerv(0x0BA2, viewport);
            std::vector<unsigned char> pixels(static_cast<size_t>(viewport[2]) * viewport[3] * 4);
            Gl::ReadPixels(0, 0, viewport[2], viewport[3], Gl::RGBA, Gl::UNSIGNED_BYTE, pixels.data());
            size_t visible = 0;
            for (size_t i = 0; i < pixels.size(); i += 4)
                if (pixels[i] > 90 || pixels[i + 1] > 100 || pixels[i + 2] > 110) ++visible;
            const std::wstring name(icon);
            SaveUiImage(std::string(std::getenv("LCE_ACTIVATION_OUTPUT")) + "/"
                + std::string(name.begin(), name.end()) + "-" + std::to_string(tick) + ".png");
            if (visible < 100)
            {
                std::printf("FAIL: icon %ls tick %d visible pixels %zu\n", icon, tick, visible);
                return 1;
            }
        }
        renderer->resetData();
    }
    minecraft->mPlayer.reset();
    std::puts("PASS: raid activation frames rendered");
    return 0;
}
