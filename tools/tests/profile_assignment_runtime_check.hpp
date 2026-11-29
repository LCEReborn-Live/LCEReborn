#include "tu80_ui_runtime_check.hpp"
#include "platform/pc/PcPlayerProfiles.hpp"
#include "platform/pc/PcProfilePicker.hpp"
#include "platform/pc/PcLiveBridge.hpp"
#include "platform/pc/CProfile.hpp"
#include "platform/pc/PcInputEvents.hpp"
#include <SDL3/SDL.h>
#include "game/ui/UIScene_CustomMenu.hpp"
#include "game/ui/UIGroup.hpp"
#include "game/core/CAchievements.hpp"
#include "game/core/StatsCounter.hpp"
#include "net/NetSocket.hpp"
#include <filesystem>
#include <fstream>
#include <thread>
#define REQUIRE_PROFILE(x) do { if (!(x)) { std::printf("FAIL line %d: %s\n", __LINE__, #x); return 1; } } while (0)
class ProfileSceneAccess : public UIScene {
public:
    static fuiFile* movie(UIScene* scene) { return scene->*&ProfileSceneAccess::m_movie; }
};
static int RunProfileAssignmentRegression()
{
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    const std::string folder = std::getenv("LCE_FUI_DIR");
    _putenv_s("LCE_LIVE_DIR", folder.c_str());
    CGameNetworkManager::sInstance.Initialise();
    const auto primary = gProfileInstance->QuadrantOfflineXUID(0);
    PcPlayerProfile a, b, c;
    a.id = "offline"; a.name = L"Local profile"; a.username = L"LocalPlayer";
    a.uuid = a.offlineUuid = "11111111111111111111111111111111";
    b.id = "live-one"; b.name = L"Live one"; b.username = L"AccountOne"; b.accountId = "42";
    b.uuid = "22222222222222222222222222222222"; b.offlineUuid = "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"; b.live = true;
    c = b; c.id = "live-two"; c.name = L"Live two"; c.username = L"AccountTwo"; c.accountId = "43";
    c.uuid = "33333333333333333333333333333333";
    for (const auto& p : {b, c}) {
        std::filesystem::create_directories(std::filesystem::path(folder) / "accounts" / p.uuid);
        std::ofstream(std::filesystem::path(folder) / "accounts" / p.uuid / "auth.state") << "ready";
    }
    REQUIRE_PROFILE(gProfileInstance->SignInAs(-1, &a) == 1);
    REQUIRE_PROFILE(gProfileInstance->SignInAs(-1, &b) == 2);
    REQUIRE_PROFILE(!PcProfileAvailable(a) && !PcProfileAvailable(b));
    auto alias = b; alias.id = "same-account-other-profile"; alias.uuid = "44444444444444444444444444444444";
    REQUIRE_PROFILE(!PcProfileAvailable(alias));
    REQUIRE_PROFILE(gProfileInstance->SignInAs(-1, &c) == 3);
    REQUIRE_PROFILE(gProfileInstance->QuadrantOfflineXUID(0) == primary);
    REQUIRE_PROFILE(gProfileInstance->QuadrantOfflineXUID(2) != gProfileInstance->QuadrantOfflineXUID(3));
    REQUIRE_PROFILE(gProfileInstance->getAchievements(2) && gProfileInstance->getAchievements(3));
    REQUIRE_PROFILE(std::string(gProfileInstance->getAchievements(2)->GetFilename()).find(b.uuid) != std::string::npos);
    REQUIRE_PROFILE(std::string(gProfileInstance->getAchievements(3)->GetFilename()).find(c.uuid) != std::string::npos);
    REQUIRE_PROFILE(gProfileInstance->SignInAs(-1, &alias) == -1);
    REQUIRE_PROFILE(gProfileInstance->SignInUser(4) == -1);
    for (int player : {2, 3}) {
        PcLiveBridge::Scope scope(player);
        FILE* file = PcLiveBridge::Open(L"identity-check.txt", L"wb");
        REQUIRE_PROFILE(file);
        std::fprintf(file, "%d", player); std::fclose(file);
        if (Minecraft::GetInstance()->mStats[player]) Minecraft::GetInstance()->mStats[player]->writeStats();
    }
    for (const auto& p : {b, c})
        REQUIRE_PROFILE(std::filesystem::exists(std::filesystem::path(folder) / "accounts" / p.uuid / "identity-check.txt"));
    {
        PcLiveBridge::Scope scope(1);
        REQUIRE_PROFILE(!PcLiveBridge::Open(L"offline-must-not-submit.txt", L"wb"));
    }
    std::ofstream(std::filesystem::path(folder) / "accounts" / b.uuid / "auth.state") << "expired";
    REQUIRE_PROFILE(!PcProfileSessionReady(b) && PcProfileSessionReady(c));
    REQUIRE_PROFILE(gProfileInstance->QuadrantOfflineXUID(2).toString() == std::wstring(b.uuid.begin(), b.uuid.end()));
    gConsoleUIController.SetupFont();
    auto* group = new UIGroup(EUIGroup_Fullscreen, 0);
    auto unused = a; unused.id = "unused"; unused.uuid = "55555555555555555555555555555555"; unused.name = L"Available offline";
    group->NavigateToScene(4, EUIScene_CustomMenu, new PcProfilePickerPage(4, {a,b,c,unused}),
        EUILayer_Fullscreen);
    auto* scene = group->GetTopScene(EUILayer_Fullscreen);
    REQUIRE_PROFILE(scene && scene->getSceneType() == EUIScene_CustomMenu);
    const float bg[] = {.15f, .2f, .25f, 1};
    gRenderer->StartFrame(); gRenderer->SetLayout(Renderer::ELayout_Interface);
    gRenderer->SetClearColour(bg); gRenderer->Clear(3);
    gFui->render(ProfileSceneAccess::movie(scene), 0, 0, 1280, 720);
    SaveUiImage(folder + "/who-is-playing.png");
    struct Result { int count = 0; int pad = -1; bool accepted = true; } first, second;
    const auto callback = [](void* context, bool accepted, int, int pad) -> int {
        auto* result = static_cast<Result*>(context);
        ++result->count; result->pad = pad; result->accepted = accepted; return 0;
    };
    gProfileInstance->SetSignInChange(false);
    gProfileInstance->CheckForSignInChange();
    SDL_Event focus{}; focus.type = SDL_EVENT_WINDOW_FOCUS_GAINED;
    PcInputHandleEvent(focus); g_pInput->Tick();
    REQUIRE_PROFILE(g_pInput->IsPadConnected(4));
    gProfileInstance->RequestSignInUI(false, false, false, false, true, callback, &first, 4);
    gProfileInstance->RequestSignInUI(false, false, false, false, true, callback, &second, 5);
    auto* picker = gConsoleUIController.GetTopScene(4, EUILayer_Fullscreen, EUIGroup_Fullscreen);
    if (!picker || picker->getSceneType() != EUIScene_CustomMenu)
        std::printf("Picker top=%d callback=%d\n", picker ? picker->getSceneType() : -1, first.count);
    REQUIRE_PROFILE(picker && picker->getSceneType() == EUIScene_CustomMenu);
    bool handled = false;
    picker->handleInput(4, EControllerActions_MenuCancel, false, true, false, handled);
    gProfileInstance->CheckForSignInChange();
    REQUIRE_PROFILE(first.count == 1 && first.pad == 4 && !first.accepted);
    gProfileInstance->Tick(); // Queued disconnected device must resolve only its own callback.
    REQUIRE_PROFILE(second.count == 1 && second.pad == 5 && !second.accepted);
    gProfileInstance->CheckForSignInChange();
    REQUIRE_PROFILE(first.count == 1 && second.count == 1 && gProfileInstance->IsSignedIn(0));
    // A disconnect while the picker is open cancels through the page's tick.
    Result disconnected;
    gProfileInstance->RequestSignInUI(false, false, false, false, true, callback, &disconnected, 5);
    picker = gConsoleUIController.GetTopScene(5, EUILayer_Fullscreen, EUIGroup_Fullscreen);
    if (picker && picker->getSceneType() == EUIScene_CustomMenu) picker->tick();
    gProfileInstance->CheckForSignInChange();
    REQUIRE_PROFILE(disconnected.count == 1 && disconnected.pad == 5 && !disconnected.accepted);
    std::puts("PASS: picker cancel, disconnected device and serialized callbacks resolve once without joining");
    // Exercise the real LAN socket with Live enabled, through a non-loopback address.
    uint32_t ip = 0;
    if (lcenet::LocalAddress(ip)) {
        lcenet::TcpSocket listener, accepted, client;
        std::string error; const unsigned short port = 35679;
        REQUIRE_PROFILE(listener.Listen(port, error, false));
        struct NeverCancel : lcenet::CancelFlag { bool Cancelled() const override { return false; } } cancel;
        lcenet::Address address; address.ip = ip; address.port = port;
        REQUIRE_PROFILE(client.Connect(address, 2000, cancel, error));
        lcenet::Address peer; REQUIRE_PROFILE(listener.Accept(2000, accepted, peer));
        REQUIRE_PROFILE(client.SendAll("LAN", 3));
        char bytes[3]; REQUIRE_PROFILE(accepted.Receive(bytes, 3, 2000) == 3);
        std::puts("PASS: LAN non-loopback TCP connection with Live session enabled");
    } else std::puts("SKIP: no LAN interface address");
    std::puts("PASS: independent offline/Live assignments, busy accounts, full slots, stable identities, achievement ownership and scoped requests");
    return 0;
}
