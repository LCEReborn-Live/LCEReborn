#include "tu80_ui_runtime_check.hpp"
#include "game/ui/UIScene.hpp"
#include "game/ui/UIGroup.hpp"
#include "game/ui/fuiRenderNodeStage.hpp"
#include "game/network/CGameNetworkManager.hpp"

#define REQUIRE_MENU_RESOURCE(x) do { if (!(x)) { std::printf("FAIL line %d: %s\n", __LINE__, #x); return 1; } } while (0)
class MenuResourceAccess : public fuiRenderNode
{
public:
    static fuiFile* owner(fuiRenderNode* node) { return node->*&MenuResourceAccess::m_file; }
};
class MenuResourceSceneAccess : public UIScene
{
public:
    static fuiFile* movie(UIScene* scene) { return scene->*&MenuResourceSceneAccess::m_movie; }
};
static int RunMenuResourceLifetimeRegression()
{
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    _putenv_s("LCE_LIVE_DIR", ".");
    CGameNetworkManager::sInstance.Initialise();
    gConsoleUIController.SetupFont();
    auto* group = new UIGroup(EUIGroup_Fullscreen, 0);
    // Leaving a world constructs MainMenu before the progress scene is removed.
    // Both skin.fui and FullscreenProgress720.fui export FJ_MenuButton_Normal.
    auto bytes = gApp.getArchiveFile(L"FullscreenProgress720.fui", false);
    REQUIRE_MENU_RESOURCE(bytes.data && bytes.length);
    auto* progress = reinterpret_cast<fuiFile*>(gFui->load(bytes, true, 0));
    delete[] bytes.data;
    REQUIRE_MENU_RESOURCE(progress && progress->stage);
    auto* local = gFui->createNodeFromSymbol("fourj.Buttons.FJ_MenuButton_Normal", progress->getRootNode());
    REQUIRE_MENU_RESOURCE(local && MenuResourceAccess::owner(local) == progress);
    delete local;
    group->NavigateToScene(0, EUIScene_MainMenu, nullptr, EUILayer_Fullscreen);
    auto* menu = group->GetTopScene(EUILayer_Fullscreen);
    REQUIRE_MENU_RESOURCE(menu);
    auto* movie = MenuResourceSceneAccess::movie(menu);
    auto* live = movie->getRootNode()->findNode("ButtonUpsell");
    REQUIRE_MENU_RESOURCE(live && live->asTimeline());
    auto* owner = MenuResourceAccess::owner(live);
    std::printf("Live button resource: %s\n", owner->header.name);
    REQUIRE_MENU_RESOURCE(owner != progress);
    REQUIRE_MENU_RESOURCE(owner->stage == nullptr || owner->stage == movie->stage);
    gFui->unloadScene(progress);
    // Continue advancing and changing button frames after the temporary movie
    // is freed, including repeated menu reconstruction and window dimensions.
    for (int reload = 0; reload < 8; ++reload)
    {
        if (reload) menu->reloadMovie(true);
        movie = MenuResourceSceneAccess::movie(menu);
        live = movie->getRootNode()->findNode("ButtonUpsell");
        REQUIRE_MENU_RESOURCE(live && live->asTimeline());
        auto* timeline = static_cast<fuiRenderNodeTimeline*>(live);
        for (int frame = 0; frame < 15000; ++frame)
        {
            if (frame % 100 == 0) timeline->setFrame(1u + (frame / 100) % 3);
            movie->stage->gather(true);
        }
        gRenderer->StartFrame();
        gRenderer->SetLayout(Renderer::ELayout_Interface);
        gFui->render(movie, 0, 0, reload % 2 ? 905.f : 1280.f, reload % 2 ? 509.f : 720.f);
    }
    delete group;
    std::puts("PASS: Live menu survives progress scene unload, 120000 animation passes and repeated reloads");
    return 0;
}
