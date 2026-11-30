#include "tu80_ui_runtime_check.hpp"
#include "game/core/GameSettings.hpp"
#include "game/ui/UIScene_QuadrantSignin.hpp"
#include "game/ui/UILayer.hpp"
#include "game/ui/fuiSymbol.hpp"
#include "platform/CInput.hpp"
#include "platform/pc/CProfile.hpp"
#include "platform/pc/PcPlayerProfiles.hpp"
#include "platform/pc/PcInputEvents.hpp"
#include "platform/pc/PcPromptArt.hpp"
#include "platform/pc/PcWindow.hpp"

#include <SDL3/SDL.h>
#include <cstring>
#include <utility>

class SigninSceneAccess : public UIScene
{
public:
    static fuiFile* movie(UIScene* scene) { return scene->*&SigninSceneAccess::m_movie; }
};

class SigninNodeAccess : public fuiRenderNode
{
public:
    static fuiFile* movie(fuiRenderNode* node) { return node->*&SigninNodeAccess::m_file; }
    static fuiObject* object(fuiRenderNode* node) { return node->*&SigninNodeAccess::m_object; }
};

static int RunPs4SigninRegression()
{
#define CHECK_SIGNIN(condition) do { if (!(condition)) { std::printf("FAIL line %d: %s\n", __LINE__, #condition); return 1; } } while (false)
    SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1");
    SDL_SetWindowSize(PcWindowHandle(), 1600, 900);
    SDL_PumpEvents();
    gRenderer->StartFrame();
    gConsoleUIController.SetupFont();

    const auto attach = [](const char* name, const char* type, Uint16 vendor, Uint16 product) {
        SDL_VirtualJoystickDesc desc = {};
        SDL_INIT_INTERFACE(&desc);
        desc.type = SDL_JOYSTICK_TYPE_GAMEPAD;
        desc.vendor_id = vendor;
        desc.product_id = product;
        desc.naxes = SDL_GAMEPAD_AXIS_COUNT;
        desc.nbuttons = SDL_GAMEPAD_BUTTON_COUNT;
        desc.axis_mask = (1u << SDL_GAMEPAD_AXIS_COUNT) - 1;
        desc.button_mask = (1u << SDL_GAMEPAD_BUTTON_COUNT) - 1;
        desc.name = name;
        const auto id = SDL_AttachVirtualJoystick(&desc);
        if (!id)
            return id;
        char guid[33] = {};
        SDL_GUIDToString(SDL_GetJoystickGUIDForID(id), guid, sizeof(guid));
        const auto mapping = std::string(guid) + "," + name
            + ",a:b0,b:b1,x:b2,y:b3,leftx:a0,lefty:a1,rightx:a2,righty:a3,type:" + type + ",";
        if (SDL_AddGamepadMapping(mapping.c_str()) < 0)
            return SDL_JoystickID(0);
        SDL_Event event = {};
        event.type = SDL_EVENT_GAMEPAD_ADDED;
        event.gdevice.which = id;
        PcInputHandleEvent(event);
        return id;
    };

    const auto detach = [](SDL_JoystickID id) {
        if (!SDL_DetachVirtualJoystick(id))
            return false;
        SDL_Event event = {};
        event.type = SDL_EVENT_GAMEPAD_REMOVED;
        event.gdevice.which = id;
        PcInputHandleEvent(event);
        g_pInput->Tick();
        return true;
    };

    for (int i = 0; i < 4; ++i)
        g_pInput->UnlockPad(i);
    CHECK_SIGNIN(g_pInput->LockPad(4, 0));
    const auto nextPort = [] {
        for (int pad = 5; pad <= 8; ++pad)
            if (!g_pInput->IsPadConnected(pad))
                return pad;
        return -1;
    };
    g_pInput->Tick();
    const int firstPort = nextPort();
    const auto dualShock = attach("Virtual DualShock 4", "ps4", 0x054c, 0x09cc);
    g_pInput->Tick();
    const int secondPort = nextPort();
    const auto xbox = attach("Virtual Xbox controller", "xboxone", 0x045e, 0x02ea);
    CHECK_SIGNIN(firstPort >= 0 && secondPort >= 0 && dualShock != 0 && xbox != 0);
    g_pInput->Tick();
    std::printf("Virtual ports %d / %d, prompt styles %d / %d\n", firstPort, secondPort,
                g_pInput->GetPromptStyle(firstPort), g_pInput->GetPromptStyle(secondPort));
    CHECK_SIGNIN(g_pInput->GetPromptStyle(firstPort) == C_4JInput::EPromptStyle_Gamepad + EPcPadFamily_PlayStation4);
    CHECK_SIGNIN(g_pInput->GetPromptStyle(secondPort) == C_4JInput::EPromptStyle_Gamepad + EPcPadFamily_Xbox);
    CHECK_SIGNIN(gProfile->IsSignedIn(0) && !gProfile->IsSignedIn(1));
    CHECK_SIGNIN(g_pInput->LockPad(firstPort, 0));
    CHECK_SIGNIN(g_pInput->LockPad(secondPort, 1));

    UIScene_QuadrantSignin::SignInInfo setup = {};
    CHECK_SIGNIN(gConsoleUIController.NavigateToScene(0, EUIScene_QuadrantSignin, &setup, EUILayer_Fullscreen,
                                                      EUIGroup_Fullscreen));
    auto* scene = gConsoleUIController.FindScene(EUIScene_QuadrantSignin);
    CHECK_SIGNIN(scene != NULL);
    auto* movie = SigninSceneAccess::movie(scene);
    CHECK_SIGNIN(movie != NULL);
    const auto holder = [&](const char* name) -> fuiRenderNodeTimeline* {
        auto* card = movie->getRootNode()->findNode(name);
        auto* graphic = card == NULL ? NULL : card->findNode("Controllers");
        return graphic == NULL ? NULL : static_cast<fuiRenderNodeTimeline*>(graphic->asTimeline());
    };
    const auto isOriginalPs4Visible = [&](const char* name) {
        auto* graphics = holder(name);
        if (graphics == NULL || graphics->getNumChildren() < 2
            || graphics->getChildAt(0)->isVisible())
            return false;
        auto* native = graphics->getChildAt(1);
        auto* skin = SigninNodeAccess::movie(native);
        return native->isVisible() && native->getWidth() > 100.0f && skin != NULL
               && std::strcmp(skin->header.name, "skinHDOrbis.swf") == 0;
    };
    const auto isBitmapGraphicVisible = [&](const char* card, fuiFile* skin, const char* name) {
        auto* graphics = holder(card);
        const auto* symbol = skin == nullptr ? nullptr : skin->findSymbol(name);
        if (graphics == nullptr || graphics->getNumChildren() < 2 || graphics->getChildAt(0)->isVisible()
            || symbol == nullptr || symbol->objectType != eFuiObjectType_Bitmap)
            return false;

        auto* bitmap = &skin->bitmaps[symbol->objectIndex];
        for (int i = 1; i < graphics->getNumChildren(); ++i)
        {
            auto* node = graphics->getChildAt(i);
            if (SigninNodeAccess::object(node) == bitmap)
                return node->isVisible() && bitmap->textureId > 0;
        }
        return false;
    };
    const auto buttonLabel = [&](const char* card) {
        auto* node = movie->getRootNode()->findNode(card)->findNode("ButtonGraphic");
        return static_cast<fuiRenderNodeTimeline*>(node->asTimeline())->currentLabel();
    };
    const auto capture = [&](const char* name, int card = 1, int* dark = nullptr) {
        int width, height;
        gConsoleUIController.getRenderDimensions(C4JRender::eViewportType_FullScreen, width, height);
        for (int frame = 0; frame < 4; ++frame)
        {
            gRenderer->StartFrame();
            const float bg[] = {0.16f, 0.18f, 0.21f, 1.0f};
            gRenderer->SetClearColour(bg);
            gRenderer->Clear(3);
            scene->tick();
            scene->render(width, height, C4JRender::eViewportType_FullScreen);
        }
        SaveUiImage(std::string(name) + ".png");
        GLint viewport[4];
        Gl::GetIntegerv(0x0BA2 /* GL_VIEWPORT */, viewport);
        // Sample the interior of the specified card's button, away from its rim.
        const int x = viewport[2] * (475 + (card % 2) * 560) / 1600;
        const int y = viewport[3] * (205 + (card / 2) * 368) / 900;
        const int sampleWidth = viewport[2] * 90 / 1600;
        const int sampleHeight = viewport[3] * 78 / 900;
        std::vector<unsigned char> pixels(static_cast<size_t>(sampleWidth) * sampleHeight * 4);
        Gl::ReadPixels(x, y, sampleWidth, sampleHeight, Gl::RGBA, Gl::UNSIGNED_BYTE, pixels.data());
        int blue = 0;
        int red = 0;
        int darkPixels = 0;
        for (size_t i = 0; i < pixels.size(); i += 4)
        {
            blue += pixels[i + 2] > pixels[i] + 20;
            red += pixels[i] > pixels[i + 2] + 40;
            darkPixels += pixels[i] < 30 && pixels[i + 1] < 30 && pixels[i + 2] < 30;
        }
        if (dark != nullptr)
            *dark = darkPixels;
        return std::pair{blue, red};
    };

    const auto [xboxBlue, xboxRed] = capture("01-original-ps4-signed-in");
    CHECK_SIGNIN(isOriginalPs4Visible("Controller1") && !isOriginalPs4Visible("Controller2"));
    CHECK_SIGNIN(xboxBlue == 0 && xboxRed == 0);

    CHECK_SIGNIN(g_pInput->LockPad(secondPort, 0));
    CHECK_SIGNIN(g_pInput->LockPad(firstPort, 1));
    const auto [crossBlue, crossRed] = capture("02-ps4-awaiting-sign-in");
    CHECK_SIGNIN(!isOriginalPs4Visible("Controller1") && !isOriginalPs4Visible("Controller2"));
    CHECK_SIGNIN(crossBlue > 100 && crossRed == 0);
    const auto confirm = g_pInput->GetGameJoypadMaps(1, EControllerActions_MenuOk);
    g_pInput->SetGameJoypadMaps(1, EControllerActions_MenuOk, EJoypadButton_Face1);
    const auto [circleBlue, circleRed] = capture("02b-ps4-awaiting-sign-in-circle");
    CHECK_SIGNIN(circleBlue == 0 && circleRed > 100);
    g_pInput->SetGameJoypadMaps(1, EControllerActions_MenuOk, confirm);
    CHECK_SIGNIN(g_pInput->LockPad(secondPort, 1));
    const auto [switchedBlue, switchedRed] = capture("02c-xbox-awaiting-sign-in");
    CHECK_SIGNIN(switchedBlue == 0 && switchedRed == 0);
    CHECK_SIGNIN(g_pInput->LockPad(secondPort, 0));
    CHECK_SIGNIN(g_pInput->LockPad(firstPort, 1));

    PcPlayerProfile secondary;
    secondary.id = "regression-player-two";
    secondary.name = L"Player Two";
    secondary.username = L"PlayerTwo";
    secondary.uuid = secondary.offlineUuid = "12121212121212121212121212121212";
    CHECK_SIGNIN(gProfileInstance->SignInAs(1, &secondary) == 1);
    capture("03-original-ps4-on-second-card");
    CHECK_SIGNIN(!isOriginalPs4Visible("Controller1") && isOriginalPs4Visible("Controller2"));

    CHECK_SIGNIN(detach(dualShock));
    capture("04-ps4-disconnected");
    CHECK_SIGNIN(!isOriginalPs4Visible("Controller1") && !isOriginalPs4Visible("Controller2"));

    const int ps3Port = nextPort();
    const auto ps3 = attach("Virtual DualShock 3", "ps3", 0x054c, 0x0268);
    auto* ps3Skin = gConsoleUIController.getPs3ControllerSkin();
    CHECK_SIGNIN(ps3Port >= 0 && ps3 != 0 && ps3Skin != nullptr);
    g_pInput->Tick();
    CHECK_SIGNIN(g_pInput->GetPromptStyle(ps3Port) == C_4JInput::EPromptStyle_Gamepad + EPcPadFamily_PlayStation3);
    CHECK_SIGNIN(g_pInput->LockPad(ps3Port, 0));
    capture("09-ps3-signed-in");
    CHECK_SIGNIN(isBitmapGraphicVisible("Controller1", ps3Skin, "DualShock3Controller"));
    CHECK_SIGNIN(!isOriginalPs4Visible("Controller1"));

    CHECK_SIGNIN(!gProfile->IsSignedIn(2) && g_pInput->LockPad(ps3Port, 2));
    const auto [ps3CrossBlue, ps3CrossRed] = capture("10-ps3-awaiting-sign-in-cross", 2);
    const auto* ps3Cross = ps3Skin->findSymbol("ActionBottom");
    CHECK_SIGNIN(ps3Cross != nullptr && ps3Skin->bitmaps[ps3Cross->objectIndex].textureId > 0);
    CHECK_SIGNIN(ps3CrossBlue > 100 && ps3CrossRed == 0 && buttonLabel("Controller3") == "StopX");
    CHECK_SIGNIN(!isBitmapGraphicVisible("Controller1", ps3Skin, "DualShock3Controller"));
    CHECK_SIGNIN(!isBitmapGraphicVisible("Controller3", ps3Skin, "DualShock3Controller"));
    const auto ps3Confirm = g_pInput->GetGameJoypadMaps(2, EControllerActions_MenuOk);
    g_pInput->SetGameJoypadMaps(2, EControllerActions_MenuOk, EJoypadButton_Face1);
    const auto [ps3CircleBlue, ps3CircleRed] = capture("11-ps3-awaiting-sign-in-circle", 2);
    const auto* ps3Circle = ps3Skin->findSymbol("ActionRight");
    CHECK_SIGNIN(ps3Circle != nullptr && ps3Skin->bitmaps[ps3Circle->objectIndex].textureId > 0);
    CHECK_SIGNIN(ps3CircleBlue == 0 && ps3CircleRed > 100 && buttonLabel("Controller3") == "StopO");
    g_pInput->SetGameJoypadMaps(2, EControllerActions_MenuOk, ps3Confirm);

    CHECK_SIGNIN(g_pInput->LockPad(ps3Port, 1));
    capture("12-ps3-on-second-card");
    CHECK_SIGNIN(isBitmapGraphicVisible("Controller2", ps3Skin, "DualShock3Controller"));
    CHECK_SIGNIN(detach(ps3));
    capture("13-ps3-disconnected");
    CHECK_SIGNIN(!isBitmapGraphicVisible("Controller2", ps3Skin, "DualShock3Controller"));

    auto* nintendoSkin = gConsoleUIController.getNintendoControllerSkin();
    const int switchPort = nextPort();
    const auto switchPro = attach("Virtual Switch Pro Controller", "switchpro", 0x057e, 0x2009);
    CHECK_SIGNIN(switchPort >= 0 && switchPro != 0);
    g_pInput->Tick();
    CHECK_SIGNIN(g_pInput->GetPromptStyle(switchPort) == C_4JInput::EPromptStyle_Gamepad + EPcPadFamily_Nintendo);
    CHECK_SIGNIN(!g_pInput->IsJoyCon(switchPort));
    CHECK_SIGNIN(g_pInput->LockPad(switchPort, 0));
    capture("05-switch-pro-signed-in");
    CHECK_SIGNIN(isBitmapGraphicVisible("Controller1", nintendoSkin, "SwitchProController"));
    CHECK_SIGNIN(!isOriginalPs4Visible("Controller1"));

    CHECK_SIGNIN(!gProfile->IsSignedIn(2) && g_pInput->LockPad(switchPort, 2));
    int nintendoDark = 0;
    capture("06-switch-awaiting-sign-in-a", 2, &nintendoDark);
    CHECK_SIGNIN(nintendoDark > 1000 && buttonLabel("Controller3") == "StopO");
    const auto nintendoConfirm = g_pInput->GetGameJoypadMaps(2, EControllerActions_MenuOk);
    g_pInput->SetGameJoypadMaps(2, EControllerActions_MenuOk, EJoypadButton_Face1);
    capture("07-switch-awaiting-sign-in-b", 2, &nintendoDark);
    CHECK_SIGNIN(nintendoDark > 1000 && buttonLabel("Controller3") == "StopX");
    g_pInput->SetGameJoypadMaps(2, EControllerActions_MenuOk, nintendoConfirm);

    CHECK_SIGNIN(detach(switchPro));
    const int joyConPort = nextPort();
    const auto joyCon = attach("Virtual Switch Joy-Con Pair", "joyconpair", 0x057e, 0x2008);
    CHECK_SIGNIN(joyConPort >= 0 && joyCon != 0);
    g_pInput->Tick();
    CHECK_SIGNIN(g_pInput->IsJoyCon(joyConPort));
    CHECK_SIGNIN(g_pInput->LockPad(joyConPort, 0));
    capture("08-switch-joycon-signed-in");
    CHECK_SIGNIN(isBitmapGraphicVisible("Controller1", nintendoSkin, "JoyConPair"));
    CHECK_SIGNIN(!isBitmapGraphicVisible("Controller1", nintendoSkin, "SwitchProController"));
    CHECK_SIGNIN(detach(joyCon));
    CHECK_SIGNIN(detach(xbox));
    std::puts("PASS: Original DualShock 3 graphic and Cross/Circle glyphs follow the assigned sign-in card");
    std::puts("PASS: Original PS4 controller and Nintendo glyphs follow the assigned sign-in card");
    return 0;
#undef CHECK_SIGNIN
}
