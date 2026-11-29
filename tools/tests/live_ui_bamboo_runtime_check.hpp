// Runs against the actual FUI scene and server block implementation.
#include "tu80_ui_runtime_check.hpp"
#include "patrol_runtime_check.hpp"
#include "game/ui/UIScene_MainMenu.hpp"
#include "game/ui/UIComponent_PressStartToPlay.hpp"
#include "game/ui/FJ_Base.hpp"
#include "game/ui/FJ_FuiNodeStage.hpp"
#include "game/ui/UIGroup.hpp"
#include "game/world/block/BambooBlock.hpp"
#include "game/world/block/BlockState.hpp"
#include "game/client/render/TextureAtlasSprite.hpp"
#include "platform/pc/PcPromptArt.hpp"
#include "game/core/L10N.hpp"
#include "game/core/XLanguage.hpp"
#include "game/core/VirtualPadKeys.hpp"
#include "game/ui/FJ_Button.hpp"
#include "game/core/ByteArrayOutputStream.hpp"
#include "game/core/ByteArrayInputStream.hpp"
#include "game/core/DataOutputStream.hpp"
#include "game/core/DataInputStream.hpp"
#include "game/data/DataFixers.hpp"
#include "game/data/DataFixerUpper.hpp"
#include "game/world/chunk/OldChunkStorage.hpp"
#include "game/client/render/BlockRenderer.hpp"
#include "game/client/render/Textures.hpp"
#include "game/core/GlStateManager.hpp"
#include "game/core/BufferBuilder.hpp"
#include "game/client/render/Tesselator.hpp"
#include "live_input_runtime_check.hpp"
#include "live_sign_runtime_check.hpp"

class LiveSceneAccess : public UIScene
{
public:
    static fuiFile* movie(UIScene* scene) { return scene->*&LiveSceneAccess::m_movie; }
};

static int RunLiveUiBambooRegression()
{
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    const std::string folder = std::getenv("LCE_FUI_DIR");
    CGameNetworkManager::sInstance.Initialise();
    gConsoleUIController.SetupFont();
    auto* group = new UIGroup(EUIGroup_Fullscreen, 0);
    _putenv_s("LCE_LIVE_DIR", folder.c_str());
    group->NavigateToScene(0, EUIScene_MainMenu, nullptr, EUILayer_Fullscreen);
    auto* menu = group->GetTopScene(EUILayer_Fullscreen);
    for (int reload = 0; reload < 2; ++reload)
    {
        if (reload) menu->reloadMovie(true);
        auto* root = LiveSceneAccess::movie(menu)->getRootNode()->getFuiNode();
        struct Step { const char* from; int action; const char* to; };
        const Step steps[] = {
            {"Button6", EControllerActions_MenuRight, "ButtonUpsell"},
            {"ButtonUpsell", EControllerActions_MenuLeft, "Button6"},
            {"Button6", EControllerActions_MenuUp, "Button5"},
            {"ButtonUpsell", EControllerActions_MenuUp, "Button5"},
            {"Button6", EControllerActions_MenuDown, "Button7"},
            {"ButtonUpsell", EControllerActions_MenuDown, "Button7"},
            {"Button5", EControllerActions_MenuDown, "Button6"},
            {"Button7", EControllerActions_MenuUp, "Button6"},
            {"Button7", EControllerActions_MenuDown, "Button7"},
        };
        for (const auto& step : steps)
        {
            root->getStage()->setFocus(root->getChildByName(step.from));
            bool handled = false;
            menu->handleInput(0, step.action, false, true, false, handled);
            if (root->getStage()->getFocus() != root->getChildByName(step.to))
            {
                std::printf("FAIL navigation %s -> %s\n", step.from, step.to);
                return 10;
            }
        }
        for (const char* name : {"Button5", "Button6", "ButtonUpsell", "Button7"})
        {
            auto* node = root->getChildByName(name);
            std::printf("BUTTON %s x=%.1f y=%.1f w=%.1f h=%.1f scale=%.3f,%.3f\n",
                name, node->getX(), node->getY(), node->getWidth(), node->getHeight(),
                node->getScaleX(), node->getScaleY());
        }
        root->getStage()->setFocus(root->getChildByName("ButtonUpsell"));
        const float bg[] = {.15f, .2f, .25f, 1};
        gRenderer->StartFrame();
        gRenderer->SetLayout(Renderer::ELayout_Interface);
        gRenderer->SetClearColour(bg);
        gRenderer->Clear(3);
        gFui->render(LiveSceneAccess::movie(menu), 0, 0, 1280, 720);
        SaveUiImage(folder + "/live-menu-" + std::to_string(reload) + ".png");
    }
    std::puts("PASS: actual main-menu directional input and reload");
    {
        auto* root = LiveSceneAccess::movie(menu)->getRootNode()->getFuiNode();
        auto* live = root->getChildByName("ButtonUpsell");
        root->getStage()->setFocus(live);
        bool handled = false;
        menu->handleInput(0, EControllerActions_MenuOk, false, true, false, handled);
        auto* opened = gConsoleUIController.GetTopScene(0, EUILayer_Scene, EUIGroup_PlayerDefault);
        if (!opened || opened->getSceneType() != EUIScene_LiveFriends) return 15;
        opened->handleInput(0, EControllerActions_MenuCancel, false, true, false, handled);
        if (root->getStage()->getFocus() != live) return 16;
        menu->handleInput(0, EControllerActions_MenuLeft, false, true, false, handled);
        if (root->getStage()->getFocus() != root->getChildByName("Button6")) return 17;
        if (!gConsoleUIController.TouchBoxHit(menu, 750, 515)
            || gConsoleUIController.TouchBoxHit(menu, 640, 515)) return 18;
        std::puts("PASS: confirm opens Live, cancel restores usable focus, touch hitbox and row gap");
    }
    const int inputResult = RunLiveInputRegression();
    if (inputResult) { std::printf("FAIL input case %d\n", inputResult); return inputResult; }

    auto* prompt = group->getPressStartToPlay();
    const auto oldLanguage = GameSettings::GetMinecraftLanguage(0);
    for (auto language : {XC_LANGUAGE_ENGLISH, XC_LANGUAGE_FRENCH, XC_LANGUAGE_RUSSIAN})
    {
        GameSettings::SetMinecraftLanguage(0, language);
        L10N::loadStringTable();
        prompt->handleReload();
        prompt->showPressStart(1, true);
        auto* movie = LiveSceneAccess::movie(prompt);
        auto* label = movie->getRootNode()->findNode("MainPanel.PressStartLabel")->getFuiNode()->asFJ_Label();
        if (label->GetLabel().empty() || label->GetLabel().find(L"CONTROLLER_") != std::wstring::npos)
            return 13;
        const float bg[] = {.15f, .2f, .25f, 1};
        gRenderer->StartFrame();
        gRenderer->SetLayout(Renderer::ELayout_Interface);
        gRenderer->SetClearColour(bg);
        gRenderer->Clear(3);
        gFui->render(movie, 0, 0, 1280, 720);
        SaveUiImage(folder + "/join-" + std::to_string(language) + ".png");
    }
    prompt->showPressStart(1, false);
    GameSettings::SetMinecraftLanguage(0, oldLanguage);
    L10N::loadStringTable();
    _putenv_s("LCE_LIVE_DIR", "");
    menu->reloadMovie(true);
    if (LiveSceneAccess::movie(menu)->getRootNode()->findNode("ButtonUpsell")) return 14;
    _putenv_s("LCE_LIVE_DIR", folder.c_str());
    std::puts("PASS: join prompt EN/FR/RU and menu without Live");

    const auto text = gApp.FormatHTMLString(0, L"{*CONTROLLER_VK_START*}", -1);
    if (text.empty() || text.find(L"CONTROLLER_") != std::wstring::npos) return 11;
    if (PcPromptArtText(PcPadPromptArt(EPcPadFamily_Nintendo, EPcPadElement_Start)) != "+"
        || PcPromptArtText(PcPadPromptArt(EPcPadFamily_PlayStation3, EPcPadElement_Start)) != "Start")
        return 12;

    auto* server = new MinecraftServer();
    gMinecraftServer = server;
    server->mSettings = new Settings();
    server->mLevels = arrayWithLength<ServerLevel*>(3, true);
    server->setPlayers(new PlayerList(server, nullptr));
    const auto storage = boost::shared_ptr<MockedLevelStorage>(new MockedLevelStorage());
    LevelSettings settings(1, GameType::SURVIVAL, false, false, false, LevelType::FLAT,
        54, 3, 128, false, 0, 0, 0);
    auto* data = new LevelData(&settings, L"Bamboo regression");
    auto* world = new ServerLevel(server, storage, data, 0);
    world->postConstruct();
    server->mLevels[0] = world;
    world->mListeners.clear();
    static_cast<ServerChunkCache*>(world->getChunkSource())->create(0, 0);
    auto* bamboo = static_cast<BambooBlock*>(Blocks::bamboo);
    Random random(42);
    for (int stage = 0; stage <= 6; ++stage)
    {
        const auto* state = bamboo->getBlockState(stage);
        if (bamboo->convertBlockStateToLegacyData(state) != stage) return 20;
        if (!stage) continue;
        const auto& parts = bamboo->getModel(state);
        const float width = stage % 2 ? 2.f : 3.f;
        if (parts[0].bounds[1][0] - parts[0].bounds[0][0] != width
            || parts[0].faces[2].uv[0] != 0 || parts[0].faces[2].uv[2] != width) return 21;
        if (parts.size() != (stage < 3 ? 1 : 3)) return 22;
    }
    for (int scenario = 0; scenario < 3; ++scenario)
    {
        const BlockPos base(3 + scenario * 3, 70, 5);
        world->setBlock(base.below(), Blocks::dirt->defaultBlockState(), Block::UPDATE_ALL, false);
        world->setBlock(base, bamboo->defaultBlockState(), Block::UPDATE_ALL, false);
        for (int attempt = 0; attempt < 30; ++attempt)
        {
            int height = 0;
            while (world->getBlockState(base.above(height))->getBlock() == bamboo) ++height;
            const BlockPos target = base.above(scenario == 0 ? 0 : scenario == 1 ? height / 2 : height - 1);
            bamboo->performBonemeal(world, &random, target, world->getBlockState(target));
        }
        for (int y = 0; y < 16; ++y)
        {
            const int expected = y == 15 ? 6 : y == 14 ? 4 : 2;
            if (world->getBlockState(base.above(y)) != bamboo->getBlockState(expected)) return 23;
        }
        if (world->getBlockState(base.above(16))->getBlock() == bamboo) return 24;
    }
    const BlockPos base(12, 70, 5);
    world->setBlock(base.below(), Blocks::dirt->defaultBlockState(), Block::UPDATE_ALL, false);
    world->setBlock(base, bamboo->defaultBlockState(), Block::UPDATE_ALL, false);
    world->setBlock(base.above(), Blocks::stone->defaultBlockState(), Block::UPDATE_ALL, false);
    bamboo->performBonemeal(world, &random, base, world->getBlockState(base));
    if (world->getBlockState(base) != bamboo->defaultBlockState()) return 25;
    const BlockPos natural(12, 70, 10);
    world->setBlock(natural.below(), Blocks::dirt->defaultBlockState(), Block::UPDATE_ALL, false);
    world->setBlock(natural, bamboo->defaultBlockState(), Block::UPDATE_ALL, false);
    for (int attempt = 0; attempt < 300; ++attempt)
    {
        BlockPos top = natural;
        while (world->getBlockState(top.above())->getBlock() == bamboo) top = top.above();
        bamboo->tick(world, top, world->getBlockState(top), &random);
    }
    for (int y = 0; y < 16; ++y)
        if (world->getBlockState(natural.above(y)) != world->getBlockState(BlockPos(3, 70 + y, 5))) return 26;
    ByteArrayOutputStream bytes;
    DataOutputStream output(&bytes);
    OldChunkStorage::save(world->getChunk(0, 0), world, &output);
    const auto saved = bytes.toByteArray();
    ByteArrayInputStream buffer(saved);
    DataInputStream input(&buffer);
    std::unique_ptr<DataFixerUpper> fixer(DataFixers::createFixerUpper());
    std::unique_ptr<LevelChunk> reloaded(OldChunkStorage::load(world, &input, fixer.get(), nullptr));
    if (!reloaded) return 27;
    for (int y = 0; y < 16; ++y)
        if (reloaded->getBlockState(natural.above(y)) != world->getBlockState(natural.above(y))) return 28;

    auto* mc = Minecraft::GetInstance();
    const float bg[] = {.15f, .2f, .25f, 1};
    gRenderer->StartFrame();
    gRenderer->SetLayout(Renderer::ELayout_Interface);
    gRenderer->SetClearColour(bg);
    gRenderer->Clear(3);
    gRenderer->StateSetEnableViewportClipPlanes(false);
    gRenderer->StateSetFogEnable(false);
    gRenderer->StateSetTextureScaleUI(1, 1, 0, 0);
    GlStateManager::activeTexture(0);
    GlStateManager::matrixMode(2);
    GlStateManager::loadIdentity();
    Tesselator::getInstance()->getBuilder()->useDefaultShaders();
    GlStateManager::matrixMode(1);
    GlStateManager::loadIdentity();
    GlStateManager::ortho(0, 1280, 720, 0, -1000, 1000);
    GlStateManager::matrixMode(0);
    GlStateManager::loadIdentity();
    GlStateManager::disableLighting();
    GlStateManager::disableCull();
    GlStateManager::enableTexture();
    GlStateManager::enableAlphaTest();
    GlStateManager::alphaFunc(4, .1f);
    GlStateManager::color4f(1, 1, 1, 1);
    mc->mTextures->bindTexture(mc->mTextures->getTextureLocation(0));
    gRenderer->TextureBind(mc->mTextures->loadTexture(0xf1));
    gRenderer->StateSetColour(1, 1, 1, 1);
    gRenderer->StateSetColourAdd(0, 0, 0, 0);
    gRenderer->StateSetLightingEnable(false);
    gRenderer->StateSetBlendEnable(false);
    gRenderer->StateSetAlphaTestEnable(true);
    gRenderer->StateSetAlphaFunc(4, .1f);
    std::printf("BAMBOO atlas %dx%d, small=%d,%d large=%d,%d\n",
        bamboo->getModelTextures()[1]->getSourceWidth(), bamboo->getModelTextures()[1]->getSourceHeight(),
        bamboo->getModelTextures()[2]->getX(), bamboo->getModelTextures()[2]->getY(),
        bamboo->getModelTextures()[3]->getX(), bamboo->getModelTextures()[3]->getY());
    BlockRenderer renderer(static_cast<LevelSource*>(world));
    for (int stage = 1; stage <= 6; ++stage)
    {
        GlStateManager::pushMatrix();
        GlStateManager::translatef(100 + stage * 160, 360, 0);
        GlStateManager::scalef(130, -130, 130);
        GlStateManager::rotatef(25, 1, 0, 0);
        GlStateManager::rotatef(35, 0, 1, 0);
        renderer.tesselateCuboidBlock(bamboo->getBlockState(stage), BlockPos(), true);
        GlStateManager::popMatrix();
    }
    gRenderer->Clear(1); // flush pending draws, retain colour
    SaveUiImage(folder + "/bamboo-states.png");
    const int signs = CheckLiveSigns(world, folder);
    if (signs) { std::printf("FAIL sign case %d\n", signs); return signs; }
    std::puts("PASS: natural and bonemeal growth agree; chunk serialization roundtrip");
    std::puts("PASS: bamboo model states, legacy roundtrip, repeated bonemeal at all heights and obstruction");
    return 0;
}
