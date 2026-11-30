#include <SDL3/SDL.h>
#include "platform/CInput.hpp"
#include "platform/pc/PcLaunchOptions.hpp"
#include "platform/pc/PcInputEvents.hpp"

static int RunLiveInputRegression()
{
    SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1");
    SDL_Event focus = {};
    focus.type = SDL_EVENT_WINDOW_FOCUS_GAINED;
    PcInputHandleEvent(focus);
    auto& options = const_cast<PcLaunchOptions&>(PcGetLaunchOptions());
    const bool split = options.splitScreen;
    const bool prompt = options.joinPrompt;
    options.splitScreen = true;
    options.joinPrompt = true;
    if (!g_pInput->ShowsJoinPromptOnLoad()) return 53;
    options.joinPrompt = false;
    if (g_pInput->ShowsJoinPromptOnLoad()) return 54;
    options.splitScreen = false;
    options.joinPrompt = true;
    if (g_pInput->ShowsJoinPromptOnLoad()) return 55;
    options.joinPrompt = prompt;
    for (int player = 0; player < 4; ++player) g_pInput->UnlockPad(player);
    g_pInput->LockPad(4, 0);
    g_pInput->Tick();
    bool connectedBefore[4] = {};
    for (int pad = 5; pad < 9; ++pad)
        connectedBefore[pad - 5] = g_pInput->IsPadConnected(pad);
    SDL_VirtualJoystickDesc desc = {};
    SDL_INIT_INTERFACE(&desc);
    desc.type = SDL_JOYSTICK_TYPE_GAMEPAD;
    desc.naxes = SDL_GAMEPAD_AXIS_COUNT;
    desc.nbuttons = SDL_GAMEPAD_BUTTON_COUNT;
    desc.axis_mask = (1u << SDL_GAMEPAD_AXIS_COUNT) - 1;
    desc.button_mask = (1u << SDL_GAMEPAD_BUTTON_COUNT) - 1;
    desc.name = "LCE regression controller";
    auto id = SDL_AttachVirtualJoystick(&desc);
    if (!id) return 40;
    auto* joystick = SDL_OpenJoystick(id);
    SDL_SetJoystickVirtualAxis(joystick, SDL_GAMEPAD_AXIS_LEFT_TRIGGER, -32768);
    SDL_SetJoystickVirtualAxis(joystick, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER, -32768);
    SDL_Event event = {};
    event.type = SDL_EVENT_GAMEPAD_ADDED;
    event.gdevice.which = id;
    PcInputHandleEvent(event);
    auto tick = [&] { SDL_UpdateJoysticks(); g_pInput->Tick(); };
    tick(); tick();
    int pad = -1;
    for (int candidate = 5; candidate < 9; ++candidate)
        if (!connectedBefore[candidate - 5] && g_pInput->IsPadConnected(candidate))
        {
            pad = candidate;
            break;
        }
    if (pad < 0) return 41;
    if (g_pInput->GetControllerID(0) != 4) return 42; // attachment does not join
    SDL_SetJoystickVirtualAxis(joystick, SDL_GAMEPAD_AXIS_LEFTX, 1000);
    tick();
    if (g_pInput->GetControllerID(0) != 4) return 43; // small drift
    SDL_SetJoystickVirtualButton(joystick, SDL_GAMEPAD_BUTTON_SOUTH, true);
    tick();
    if (g_pInput->GetControllerID(0) != pad)
    {
        std::printf("PAD expected=%d actual=%d last=%d buttons=%u locked=%u SDL=%d\n", pad,
            g_pInput->GetControllerID(0), g_pInput->LastInputPad(), g_pInput->GetPadButtons(pad, false),
            g_pInput->IsPadLocked(pad), SDL_GetJoystickButton(joystick, SDL_GAMEPAD_BUTTON_SOUTH));
        return 44;
    }
    SDL_SetJoystickVirtualButton(joystick, SDL_GAMEPAD_BUTTON_SOUTH, false);
    tick();
    auto key = [&](bool down) {
        SDL_Event e = {};
        e.type = down ? SDL_EVENT_KEY_DOWN : SDL_EVENT_KEY_UP;
        e.key.scancode = SDL_SCANCODE_W;
        e.key.down = down;
        PcInputHandleEvent(e);
    };
    key(true); tick();
    if (!g_pInput->UsesKeyboard(0)) return 45;
    SDL_SetJoystickVirtualButton(joystick, SDL_GAMEPAD_BUTTON_SOUTH, true); tick();
    SDL_SetJoystickVirtualButton(joystick, SDL_GAMEPAD_BUTTON_SOUTH, false); tick();
    SDL_Event motion = {};
    motion.type = SDL_EVENT_MOUSE_MOTION;
    motion.motion.xrel = 2;
    PcInputHandleEvent(motion); tick();
    if (!g_pInput->UsesKeyboard(0) || g_pInput->ButtonDown(0, EControllerActions_MoveForward)) return 50;
    g_pInput->BeginTextCapture(0);
    key(false); key(true); tick();
    if (g_pInput->ButtonDown(0, EControllerActions_MoveForward)) return 46;
    g_pInput->EndTextCapture();
    key(false); tick();
    options.splitScreen = true;
    SDL_SetJoystickVirtualButton(joystick, SDL_GAMEPAD_BUTTON_SOUTH, true);
    tick();
    if (!g_pInput->UsesKeyboard(0) || g_pInput->IsPadLocked(pad)) return 47;
    g_pInput->LockPad(pad, 1);
    options.splitScreen = false;
    SDL_SetJoystickVirtualButton(joystick, SDL_GAMEPAD_BUTTON_SOUTH, false); tick();
    SDL_SetJoystickVirtualButton(joystick, SDL_GAMEPAD_BUTTON_SOUTH, true); tick();
    if (!g_pInput->UsesKeyboard(0) || g_pInput->GetControllerID(1) != pad) return 48;
    event = {};
    event.type = SDL_EVENT_WINDOW_FOCUS_LOST;
    PcInputHandleEvent(event); tick();
    if (g_pInput->GetPadButtons(1, false)) return 49;
    event.type = SDL_EVENT_WINDOW_FOCUS_GAINED;
    PcInputHandleEvent(event);
    g_pInput->UnlockPad(1);
    g_pInput->UnlockPad(0);
    g_pInput->LockPad(pad, 0);
    event.type = SDL_EVENT_GAMEPAD_REMOVED;
    event.gdevice.which = id;
    PcInputHandleEvent(event);
    SDL_CloseJoystick(joystick);
    SDL_DetachVirtualJoystick(id);
    tick();
    if (g_pInput->GetPadButtons(0, false)) return 51;
    key(false); key(true); tick();
    if (!g_pInput->UsesKeyboard(0)) return 52;
    key(false); tick();
    options.splitScreen = split;
    std::puts("PASS: SDL virtual pad switching, drift, text capture, split-screen isolation and focus loss");
    return 0;
}
