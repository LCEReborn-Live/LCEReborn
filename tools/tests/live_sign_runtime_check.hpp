#include "game/client/render/SignRenderer.hpp"
#include "game/client/render/BlockEntityRenderDispatcher.hpp"
#include "game/world/block/SignBlockEntity.hpp"

static int CheckLiveSigns(ServerLevel* world, const std::string& folder)
{
    auto* mc = Minecraft::GetInstance();
    const BlockPos pos(14, 70, 14);
    world->setBlock(pos.below(), Blocks::dirt->defaultBlockState(), Block::UPDATE_ALL, false);
    world->setBlock(pos, Blocks::standing_sign->defaultBlockState(), Block::UPDATE_ALL, false);
    auto sign = boost::dynamic_pointer_cast<SignBlockEntity>(world->getBlockEntity(pos));
    if (!sign) return 60;
    std::wstring line = L"Hello Live!";
    sign->SetMessage(0, line);
    auto* dispatcher = BlockEntityRenderDispatcher::instance;
    dispatcher->mLevel = world;
    dispatcher->mTextures = mc->mTextures;
    dispatcher->mFont = mc->mFont;
    SignRenderer renderer;
    renderer.init(dispatcher);
    const int chat = GameSettings::GetGameSettings(0, eGameSetting_GameChat);
    std::vector<unsigned char> expected;
    for (int flags = 0; flags < 8; ++flags)
    {
        sign->SetVerified((flags & 1) == 0);
        sign->SetCensored((flags & 2) != 0);
        sign->setCreatedByRestrictedPlayer((flags & 4) != 0);
        sign->setCreatedByHostPlayer(false);
        CompoundTag tag;
        sign->save(&tag);
        sign->load(&tag); // includes legacy approval flags
        sign->disableTextCache();
        if (sign->mMessages[0] != line) return 61;
        GameSettings::SetGameSettings(0, eGameSetting_GameChat, flags == 0 ? 1 : 0);
        renderer.tick();
        const float bg[] = {.15f, .2f, .25f, 1};
        gRenderer->StartFrame();
        gRenderer->SetLayout(Renderer::ELayout_Interface);
        gRenderer->SetClearColour(bg);
        gRenderer->Clear(3);
        gRenderer->StateSetTextureScaleUI(1, 1, 0, 0);
        gRenderer->StateSetEnableViewportClipPlanes(false);
        GlStateManager::matrixMode(2); GlStateManager::loadIdentity();
        GlStateManager::matrixMode(1); GlStateManager::loadIdentity();
        GlStateManager::ortho(0, 1280, 720, 0, -1000, 1000);
        GlStateManager::matrixMode(0); GlStateManager::loadIdentity();
        GlStateManager::translatef(640, 400, 0);
        GlStateManager::scalef(350, -350, 350);
        Tesselator::getInstance()->getBuilder()->useDefaultShaders();
        renderer.render(sign, -.5, -.5, 0, 0, -1, false, 1, false);
        gRenderer->Clear(1);
        GLint viewport[4];
        Gl::GetIntegerv(0x0BA2, viewport);
        std::vector<unsigned char> pixels(viewport[2] * viewport[3] * 4);
        Gl::ReadPixels(0, 0, viewport[2], viewport[3], Gl::RGBA, Gl::UNSIGNED_BYTE, pixels.data());
        if (flags == 0) expected = pixels;
        else if (pixels != expected) return 62;
        if (flags == 7) SaveUiImage(folder + "/sign-legacy-flags.png");
    }
    GameSettings::SetGameSettings(0, eGameSetting_GameChat, chat);
    std::puts("PASS: sign text renders identically for all legacy approval flags, chat off and NBT reload");
    return 0;
}
