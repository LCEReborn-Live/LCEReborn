#include "platform/pc/KeyboardMouse.hpp"

#include <SDL3/SDL.h>

#include <algorithm>
#include <cctype>
#include <cstring>
#include <fstream>
#include <sstream>

#include "game/core/GameSettings.hpp"
#include "game/item/Inventory.hpp"
#include "platform/C4JInput.hpp"

namespace
{
const int kMouseInputBase = PcKeyboardMouse::SCANCODE_COUNT;
const float kMouseActivityDistance = 2.0f;

struct ActionNameEntry
{
    int action;
    const char* name;
};

const ActionNameEntry kActionNames[] = {
    {EControllerActions_MenuA, "MenuAccept"},
    {EControllerActions_MenuB, "MenuBack"},
    {EControllerActions_MenuX, "MenuX"},
    {EControllerActions_MenuY, "MenuY"},
    {EControllerActions_MenuUp, "MenuUp"},
    {EControllerActions_MenuDown, "MenuDown"},
    {EControllerActions_MenuRight, "MenuRight"},
    {EControllerActions_MenuLeft, "MenuLeft"},
    {EControllerActions_MenuPageUp, "MenuPageUp"},
    {EControllerActions_MenuPageDown, "MenuPageDown"},
    {EControllerActions_MenuRightScroll, "MenuNextTab"},
    {EControllerActions_MenuLeftScroll, "MenuPreviousTab"},
    {EControllerActions_MenuStickPress, "MenuStickPress"},
    {EControllerActions_MenuOtherStickPress, "MenuInfo"},
    {EControllerActions_MenuOtherStickUp, "MenuScrollUp"},
    {EControllerActions_MenuOtherStickDown, "MenuScrollDown"},
    {EControllerActions_MenuOtherStickLeft, "MenuScrollLeft"},
    {EControllerActions_MenuOtherStickRight, "MenuScrollRight"},
    {EControllerActions_MenuStart, "MenuStart"},
    {EControllerActions_MenuBack, "MenuSelect"},
    {EControllerActions_MenuOk, "MenuOk"},
    {EControllerActions_MenuCancel, "MenuCancel"},
    {EControllerActions_Pause, "Pause"},
    {EControllerActions_Scoreboard, "PlayerList"},
    {EControllerActions_MoveForward, "Forward"},
    {EControllerActions_MoveBackward, "Back"},
    {EControllerActions_MoveLeft, "Left"},
    {EControllerActions_MoveRight, "Right"},
    {EControllerActions_LookUp, "LookUp"},
    {EControllerActions_LookDown, "LookDown"},
    {EControllerActions_LookLeft, "LookLeft"},
    {EControllerActions_LookRight, "LookRight"},
    {EControllerActions_Jump, "Jump"},
    {EControllerActions_Use, "Use"},
    {EControllerActions_Action, "Attack"},
    {EControllerActions_CycleHeldItemLeft, "HotbarPrevious"},
    {EControllerActions_CycleHeldItemRight, "HotbarNext"},
    {EControllerActions_Inventory, "Inventory"},
    {EControllerActions_Drop, "Drop"},
    {EControllerActions_Sneak, "Sneak"},
    {EControllerActions_Crafting, "Crafting"},
    {EControllerActions_ChangeCameraMode, "Perspective"},
    {EControllerActions_FlyLeft, "FlyLeft"},
    {EControllerActions_FlyRight, "FlyRight"},
    {EControllerActions_FlyUp, "FlyUp"},
    {EControllerActions_FlyDown, "FlyDown"},
    {EControllerActions_Sprint, "Sprint"},
    {EControllerActions_PickBlock, "PickBlock"},
    {EControllerActions_SwapOffhand, "SwapOffhand"},
    {EControllerActions_SaveHotbar, "SaveHotbar"},
    {EControllerActions_LoadHotbar, "LoadHotbar"},
    {EControllerActions_SpectatePrevious, "SpectatePrevious"},
    {EControllerActions_SpectateNext, "SpectateNext"},
    {EControllerActions_SpectateNoise, "SpectateNoise"},
    {EControllerActions_SpectateCancel, "SpectateCancel"},
    {EControllerActions_ConfirmReady, "Ready"},
    {EControllerActions_Vote, "Vote"},
    {EControllerActions_RestartSection, "RestartSection"},
    {EControllerActions_RestartRace, "RestartRace"},
    {EControllerActions_LookBehind, "LookBehind"},
    {EControllerActions_AltFlyLeft, "AltFlyLeft"},
    {EControllerActions_AltFlyRight, "AltFlyRight"},
    {EControllerActions_AltFlyUp, "AltFlyUp"},
    {EControllerActions_AltFlyDown, "AltFlyDown"},
    {EControllerActions_QuickMoveModifier, "QuickMove"},
    {EControllerActions_ToggleHud, "ToggleHud"},
    {EControllerActions_Chat, "Chat"},
    {EControllerActions_ChatCommand, "ChatCommand"},
    {EControllerActions_DebugOverlay, "DebugOverlay"}};

const char* const kContextNames[EPcInputContext_Count] = {"menu", "game"};

const char* const kMouseButtonNames[PcKeyboardMouse::MOUSE_BUTTON_COUNT] = {
    "Mouse 0", "Mouse Left", "Mouse Middle", "Mouse Right", "Mouse Back", "Mouse Forward", "Mouse 6", "Mouse 7"};

int Key(SDL_Scancode scancode)
{
    return static_cast<int>(scancode);
}

int MouseButton(int button)
{
    return kMouseInputBase + button;
}

std::string Trim(const std::string& text)
{
    size_t begin = 0;
    while (begin < text.size() && std::isspace(static_cast<unsigned char>(text[begin])))
        ++begin;
    size_t end = text.size();
    while (end > begin && std::isspace(static_cast<unsigned char>(text[end - 1])))
        --end;
    return text.substr(begin, end - begin);
}

bool SameText(const std::string& first, const std::string& second)
{
    if (first.size() != second.size())
        return false;
    for (size_t index = 0; index < first.size(); ++index)
    {
        if (std::tolower(static_cast<unsigned char>(first[index]))
            != std::tolower(static_cast<unsigned char>(second[index])))
            return false;
    }
    return true;
}

int ActionFromName(const std::string& name)
{
    for (size_t index = 0; index < sizeof(kActionNames) / sizeof(kActionNames[0]); ++index)
    {
        if (SameText(name, kActionNames[index].name))
            return kActionNames[index].action;
    }
    return -1;
}

const std::vector<int>& EmptyBindings()
{
    static const std::vector<int> empty;
    return empty;
}
}

PcKeyboardMouse::PcKeyboardMouse()
{
    std::memset(mInputDown, 0, sizeof(mInputDown));
    std::memset(mInputPressed, 0, sizeof(mInputPressed));
    for (int input = 0; input < INPUT_COUNT; ++input)
        mInputContext[input] = EPcInputContext_Menu;
    std::memset(mActions, 0, sizeof(mActions));
    std::memset(mFakeTicks, 0, sizeof(mFakeTicks));
    mCapturing = false;
    mCaptured = C_4JInput::EKeyCapture_None;
    mAnyPressed = false;
    mMoveX = 0.0f;
    mMoveY = 0.0f;
    mLookX = 0.0f;
    mLookY = 0.0f;
    mHotbarSlot = -1;
    mHotbarScroll = 0;
    mMenuWheel = 0;
    mPointerX = 0.0f;
    mPointerY = 0.0f;
    mPointerMoved = false;
    mMotionSinceTick = 0.0f;
    mMovedThisTick = false;
    mClicks = 0;
    mRepeatDelay = 0;
    SetDefaultBindings();
}

void PcKeyboardMouse::AddBinding(EPcInputContext context, int action, int input)
{
    if (action >= 0 && action < ACTION_COUNT && input >= 0 && input < INPUT_COUNT)
        mBindings[context][action].push_back(input);
}

void PcKeyboardMouse::SetDefaultBindings()
{
    for (int context = 0; context < EPcInputContext_Count; ++context)
    {
        for (int action = 0; action < ACTION_COUNT; ++action)
            mBindings[context][action].clear();
    }

    const EPcInputContext menu = EPcInputContext_Menu;
    AddBinding(menu, EControllerActions_MenuA, Key(SDL_SCANCODE_SPACE));
    AddBinding(menu, EControllerActions_MenuOk, Key(SDL_SCANCODE_SPACE));
    AddBinding(menu, EControllerActions_MenuB, Key(SDL_SCANCODE_ESCAPE));
    AddBinding(menu, EControllerActions_MenuB, Key(SDL_SCANCODE_BACKSPACE));
    AddBinding(menu, EControllerActions_MenuB, Key(SDL_SCANCODE_E));
    AddBinding(menu, EControllerActions_MenuCancel, Key(SDL_SCANCODE_ESCAPE));
    AddBinding(menu, EControllerActions_MenuCancel, Key(SDL_SCANCODE_BACKSPACE));
    AddBinding(menu, EControllerActions_MenuCancel, Key(SDL_SCANCODE_E));
    AddBinding(menu, EControllerActions_MenuX, Key(SDL_SCANCODE_X));
    AddBinding(menu, EControllerActions_MenuY, Key(SDL_SCANCODE_Y));
    AddBinding(menu, EControllerActions_MenuUp, Key(SDL_SCANCODE_UP));
    AddBinding(menu, EControllerActions_MenuUp, Key(SDL_SCANCODE_W));
    AddBinding(menu, EControllerActions_MenuDown, Key(SDL_SCANCODE_DOWN));
    AddBinding(menu, EControllerActions_MenuDown, Key(SDL_SCANCODE_S));
    AddBinding(menu, EControllerActions_MenuLeft, Key(SDL_SCANCODE_LEFT));
    AddBinding(menu, EControllerActions_MenuLeft, Key(SDL_SCANCODE_A));
    AddBinding(menu, EControllerActions_MenuRight, Key(SDL_SCANCODE_RIGHT));
    AddBinding(menu, EControllerActions_MenuRight, Key(SDL_SCANCODE_D));
    AddBinding(menu, EControllerActions_MenuPageUp, Key(SDL_SCANCODE_PAGEUP));
    AddBinding(menu, EControllerActions_MenuPageDown, Key(SDL_SCANCODE_PAGEDOWN));
    AddBinding(menu, EControllerActions_MenuLeftScroll, Key(SDL_SCANCODE_Q));
    AddBinding(menu, EControllerActions_MenuRightScroll, Key(SDL_SCANCODE_R));
    AddBinding(menu, EControllerActions_MenuOtherStickPress, Key(SDL_SCANCODE_F1));
    AddBinding(menu, EControllerActions_MenuStickPress, Key(SDL_SCANCODE_F3));
    AddBinding(menu, EControllerActions_MenuStart, Key(SDL_SCANCODE_RETURN));
    AddBinding(menu, EControllerActions_MenuBack, Key(SDL_SCANCODE_TAB));
    AddBinding(menu, EControllerActions_QuickMoveModifier, Key(SDL_SCANCODE_LSHIFT));
    AddBinding(menu, EControllerActions_QuickMoveModifier, Key(SDL_SCANCODE_RSHIFT));

    const EPcInputContext game = EPcInputContext_Game;
    AddBinding(game, EControllerActions_MoveForward, Key(SDL_SCANCODE_W));
    AddBinding(game, EControllerActions_MoveBackward, Key(SDL_SCANCODE_S));
    AddBinding(game, EControllerActions_MoveLeft, Key(SDL_SCANCODE_A));
    AddBinding(game, EControllerActions_MoveRight, Key(SDL_SCANCODE_D));
    AddBinding(game, EControllerActions_Jump, Key(SDL_SCANCODE_SPACE));
    AddBinding(game, EControllerActions_Sneak, Key(SDL_SCANCODE_LSHIFT));
    AddBinding(game, EControllerActions_Sprint, Key(SDL_SCANCODE_LCTRL));
    AddBinding(game, EControllerActions_Action, MouseButton(SDL_BUTTON_LEFT));
    AddBinding(game, EControllerActions_Use, MouseButton(SDL_BUTTON_RIGHT));
    AddBinding(game, EControllerActions_PickBlock, MouseButton(SDL_BUTTON_MIDDLE));
    AddBinding(game, EControllerActions_Inventory, Key(SDL_SCANCODE_E));
    AddBinding(game, EControllerActions_Crafting, Key(SDL_SCANCODE_C));
    AddBinding(game, EControllerActions_Drop, Key(SDL_SCANCODE_Q));
    AddBinding(game, EControllerActions_SwapOffhand, Key(SDL_SCANCODE_F));
    AddBinding(game, EControllerActions_SaveHotbar, Key(SDL_SCANCODE_C));
    AddBinding(game, EControllerActions_LoadHotbar, Key(SDL_SCANCODE_X));
    AddBinding(game, EControllerActions_ChangeCameraMode, Key(SDL_SCANCODE_F5));
    AddBinding(game, EControllerActions_Pause, Key(SDL_SCANCODE_ESCAPE));
    AddBinding(game, EControllerActions_Scoreboard, Key(SDL_SCANCODE_TAB));
    AddBinding(game, EControllerActions_FlyUp, Key(SDL_SCANCODE_SPACE));
    AddBinding(game, EControllerActions_FlyDown, Key(SDL_SCANCODE_LSHIFT));
    AddBinding(game, EControllerActions_AltFlyUp, Key(SDL_SCANCODE_SPACE));
    AddBinding(game, EControllerActions_AltFlyDown, Key(SDL_SCANCODE_LSHIFT));
    AddBinding(game, EControllerActions_SpectatePrevious, MouseButton(SDL_BUTTON_RIGHT));
    AddBinding(game, EControllerActions_SpectateNext, MouseButton(SDL_BUTTON_LEFT));
    AddBinding(game, EControllerActions_SpectateCancel, Key(SDL_SCANCODE_LSHIFT));
    AddBinding(game, EControllerActions_ConfirmReady, Key(SDL_SCANCODE_RETURN));
    AddBinding(game, EControllerActions_Vote, Key(SDL_SCANCODE_V));
    AddBinding(game, EControllerActions_RestartSection, Key(SDL_SCANCODE_R));
    AddBinding(game, EControllerActions_RestartRace, Key(SDL_SCANCODE_BACKSPACE));
    AddBinding(game, EControllerActions_LookBehind, Key(SDL_SCANCODE_F));
    AddBinding(game, EControllerActions_ToggleHud, Key(SDL_SCANCODE_F1));
    AddBinding(game, EControllerActions_Chat, Key(SDL_SCANCODE_T));
    AddBinding(game, EControllerActions_ChatCommand, Key(SDL_SCANCODE_SLASH));
    AddBinding(game, EControllerActions_DebugOverlay, Key(SDL_SCANCODE_F3));
    AddBinding(game, EControllerActions_MenuA, Key(SDL_SCANCODE_RETURN));
    AddBinding(game, EControllerActions_MenuA, Key(SDL_SCANCODE_SPACE));
    AddBinding(game, EControllerActions_MenuOk, Key(SDL_SCANCODE_RETURN));
    AddBinding(game, EControllerActions_MenuB, Key(SDL_SCANCODE_BACKSPACE));
    AddBinding(game, EControllerActions_MenuCancel, Key(SDL_SCANCODE_BACKSPACE));
}

const std::vector<int>& PcKeyboardMouse::GetBindings(EPcInputContext context, int action) const
{
    if (action < 0 || action >= ACTION_COUNT)
        return EmptyBindings();
    return mBindings[context][action];
}

void PcKeyboardMouse::SetBindings(EPcInputContext context, int action, const std::vector<int>& inputs)
{
    if (action < 0 || action >= ACTION_COUNT)
        return;
    mBindings[context][action].clear();
    for (size_t index = 0; index < inputs.size(); ++index)
        AddBinding(context, action, inputs[index]);
}

const char* PcKeyboardMouse::ActionName(int action)
{
    for (size_t index = 0; index < sizeof(kActionNames) / sizeof(kActionNames[0]); ++index)
    {
        if (kActionNames[index].action == action)
            return kActionNames[index].name;
    }
    return 0;
}

std::string PcKeyboardMouse::InputName(int input)
{
    if (input == INPUT_WHEEL_UP)
        return "Wheel Up";
    if (input == INPUT_WHEEL_DOWN)
        return "Wheel Down";
    if (input >= kMouseInputBase && input < kMouseInputBase + MOUSE_BUTTON_COUNT)
        return kMouseButtonNames[input - kMouseInputBase];
    if (input >= 0 && input < SCANCODE_COUNT)
    {
        const char* name = SDL_GetScancodeName(static_cast<SDL_Scancode>(input));
        if (name != 0 && name[0] != 0)
            return name;
    }
    return std::string();
}

bool PcKeyboardMouse::PointerPromptInput(int action, int* input, int* modifier)
{
    switch (action)
    {
    case EControllerActions_MenuA:
    case EControllerActions_MenuOk:
        *input = kMouseInputBase + SDL_BUTTON_LEFT;
        return true;
    case EControllerActions_MenuX:
        *input = kMouseInputBase + SDL_BUTTON_RIGHT;
        return true;
    case EControllerActions_MenuY:
        *modifier = SDL_SCANCODE_LSHIFT;
        *input = kMouseInputBase + SDL_BUTTON_LEFT;
        return true;
    default:
        return false;
    }
}

bool PcKeyboardMouse::IsLookAction(int action)
{
    return action == EControllerActions_LookUp || action == EControllerActions_LookDown
           || action == EControllerActions_LookLeft || action == EControllerActions_LookRight;
}

EPcInputContext PcKeyboardMouse::ActionContext(int action)
{
    return action <= EControllerActions_MenuCancel || action == EControllerActions_QuickMoveModifier
               ? EPcInputContext_Menu
               : EPcInputContext_Game;
}

std::string PcKeyboardMouse::DisplayName(int input)
{
    if (input >= kMouseInputBase && input < kMouseInputBase + MOUSE_BUTTON_COUNT)
    {
        static const char* const kShortNames[MOUSE_BUTTON_COUNT] = {
            "Mouse 0", "LMB", "MMB", "RMB", "Mouse 4", "Mouse 5", "Mouse 6", "Mouse 7"};
        return kShortNames[input - kMouseInputBase];
    }
    if (input >= 0 && input < SCANCODE_COUNT)
    {
        SDL_Keycode key = SDL_GetKeyFromScancode(static_cast<SDL_Scancode>(input), SDL_KMOD_NONE, false);
        const char* name = SDL_GetKeyName(key);
        if (name != 0 && name[0] != 0)
            return name;
    }
    return InputName(input);
}

int PcKeyboardMouse::InputFromName(const std::string& name)
{
    if (SameText(name, "Wheel Up"))
        return INPUT_WHEEL_UP;
    if (SameText(name, "Wheel Down"))
        return INPUT_WHEEL_DOWN;
    for (int button = 0; button < MOUSE_BUTTON_COUNT; ++button)
    {
        if (SameText(name, kMouseButtonNames[button]))
            return kMouseInputBase + button;
    }
    SDL_Scancode scancode = SDL_GetScancodeFromName(name.c_str());
    if (scancode != SDL_SCANCODE_UNKNOWN)
        return static_cast<int>(scancode);
    return -1;
}

void PcKeyboardMouse::LoadBindings(const std::string& path)
{
    std::ifstream file(path.c_str());
    if (!file)
    {
        SaveBindings(path);
        return;
    }

    std::string line;
    int lineNumber = 0;
    while (std::getline(file, line))
    {
        ++lineNumber;
        line = Trim(line);
        if (line.empty() || line[0] == '#')
            continue;
        size_t equals = line.find('=');
        size_t dot = line.find('.');
        if (equals == std::string::npos || dot == std::string::npos || dot > equals)
        {
            SDL_LogWarn(SDL_LOG_CATEGORY_INPUT, "%s:%d: expected context.Action = inputs", path.c_str(), lineNumber);
            continue;
        }
        std::string contextName = Trim(line.substr(0, dot));
        std::string actionName = Trim(line.substr(dot + 1, equals - dot - 1));
        int context = -1;
        for (int index = 0; index < EPcInputContext_Count; ++index)
        {
            if (SameText(contextName, kContextNames[index]))
                context = index;
        }
        int action = ActionFromName(actionName);
        if (context < 0 || action < 0)
        {
            SDL_LogWarn(SDL_LOG_CATEGORY_INPUT, "%s:%d: unknown binding %s.%s", path.c_str(), lineNumber,
                        contextName.c_str(), actionName.c_str());
            continue;
        }
        std::vector<int> inputs;
        std::stringstream list(line.substr(equals + 1));
        std::string inputName;
        while (std::getline(list, inputName, ','))
        {
            inputName = Trim(inputName);
            if (inputName.empty())
                continue;
            int input = InputFromName(inputName);
            if (input < 0)
            {
                SDL_LogWarn(SDL_LOG_CATEGORY_INPUT, "%s:%d: unknown input %s", path.c_str(), lineNumber,
                            inputName.c_str());
                continue;
            }
            inputs.push_back(input);
        }
        SetBindings(static_cast<EPcInputContext>(context), action, inputs);
    }
}

bool PcKeyboardMouse::SaveBindings(const std::string& path) const
{
    std::ofstream file(path.c_str(), std::ios::trunc);
    if (!file)
    {
        SDL_LogWarn(SDL_LOG_CATEGORY_INPUT, "could not write key bindings to %s", path.c_str());
        return false;
    }
    file << "# Keyboard and mouse bindings: context.Action = input, input\n";
    file << "# Inputs use SDL key names, Mouse Left/Middle/Right/Back/Forward and Wheel Up/Down.\n";
    for (int context = 0; context < EPcInputContext_Count; ++context)
    {
        for (size_t index = 0; index < sizeof(kActionNames) / sizeof(kActionNames[0]); ++index)
        {
            const std::vector<int>& inputs = mBindings[context][kActionNames[index].action];
            if (inputs.empty())
                continue;
            file << kContextNames[context] << '.' << kActionNames[index].name << " = ";
            for (size_t input = 0; input < inputs.size(); ++input)
            {
                if (input != 0)
                    file << ", ";
                file << InputName(inputs[input]);
            }
            file << '\n';
        }
    }
    return static_cast<bool>(file);
}

void PcKeyboardMouse::PressInput(int input, EPcInputContext context)
{
    if (input < 0 || input >= INPUT_COUNT)
        return;
    if (!mInputDown[input])
    {
        mInputPressed[input] = true;
        mInputContext[input] = context;
    }
    mInputDown[input] = true;
}

void PcKeyboardMouse::ReleaseInput(int input)
{
    if (input < 0 || input >= INPUT_COUNT || !mInputDown[input])
        return;
    mInputDown[input] = false;
}

void PcKeyboardMouse::QueuePickBlock(int input, bool includeData)
{
    if (GameBindingMatches(EControllerActions_PickBlock, input) && !mInputDown[input])
    {
        mPickBlockPending = true;
        mPickBlockData = includeData;
    }
}

bool PcKeyboardMouse::ConsumePickBlock(bool& includeData)
{
    if (!mPickBlockPending)
        return false;
    mPickBlockPending = false;
    includeData = mPickBlockData;
    return true;
}

void PcKeyboardMouse::BeginCapture()
{
    mCapturing = true;
    mCaptured = C_4JInput::EKeyCapture_None;
}

void PcKeyboardMouse::CancelCapture()
{
    mCapturing = false;
    mCaptured = C_4JInput::EKeyCapture_None;
}

int PcKeyboardMouse::ConsumeCapture()
{
    int captured = mCaptured;
    mCaptured = C_4JInput::EKeyCapture_None;
    return captured;
}

bool PcKeyboardMouse::QuickMoveHeld() const
{
    const std::vector<int>& inputs = mBindings[EPcInputContext_Menu][EControllerActions_QuickMoveModifier];
    for (size_t index = 0; index < inputs.size(); ++index)
    {
        if (mInputDown[inputs[index]])
            return true;
    }
    return false;
}

bool PcKeyboardMouse::PrimaryHeld() const
{
    return mInputDown[kMouseInputBase + SDL_BUTTON_LEFT];
}

bool PcKeyboardMouse::CaptureEvent(const SDL_Event& event)
{
    int input = C_4JInput::EKeyCapture_None;
    switch (event.type)
    {
    case SDL_EVENT_KEY_DOWN:
        if (event.key.repeat || event.key.scancode >= SCANCODE_COUNT)
            return event.key.repeat;
        input = event.key.scancode == SDL_SCANCODE_ESCAPE ? static_cast<int>(C_4JInput::EKeyCapture_Cancelled)
                                                          : static_cast<int>(event.key.scancode);
        break;
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
        if (event.button.button >= MOUSE_BUTTON_COUNT)
            return false;
        input = kMouseInputBase + event.button.button;
        break;
    case SDL_EVENT_MOUSE_WHEEL:
        if (event.wheel.integer_y == 0)
            return false;
        input = (event.wheel.direction == SDL_MOUSEWHEEL_FLIPPED ? -event.wheel.integer_y : event.wheel.integer_y) > 0
                    ? INPUT_WHEEL_UP
                    : INPUT_WHEEL_DOWN;
        break;
    default:
        return false;
    }
    mCapturing = false;
    mCaptured = input;
    return true;
}

bool PcKeyboardMouse::GameBindingMatches(int action, int input) const
{
    const auto& bindings = mBindings[EPcInputContext_Game][action];
    return std::find(bindings.begin(), bindings.end(), input) != bindings.end();
}

void PcKeyboardMouse::TrackCreativeCraftingPress(int input, bool down, EPcInputContext context)
{
    if (!down && input == mDeferredCreativeCrafting)
    {
        mCreativeCraftingPressed |= context == EPcInputContext_Game && !mUsedCreativeHotbarModifier;
        mDeferredCreativeCrafting = -1;
    }
    else if (down && context == EPcInputContext_Game && GameBindingMatches(EControllerActions_Crafting, input))
    {
        if (GameBindingMatches(EControllerActions_SaveHotbar, input)
            || GameBindingMatches(EControllerActions_LoadHotbar, input))
        {
            // C is also the default Crafting key. A tap still opens the
            // catalogue, while a completed Creative hotbar chord takes priority.
            mDeferredCreativeCrafting = input;
            mUsedCreativeHotbarModifier = false;
        }
        else
        {
            mCreativeCraftingPressed = true;
        }
    }
}

bool PcKeyboardMouse::ConsumeCreativeCraftingPress()
{
    const bool pressed = mCreativeCraftingPressed;
    mCreativeCraftingPressed = false;
    return pressed;
}

C_4JInput::ContainerPointerEvent::Phase PcKeyboardMouse::HotbarAction(bool catalog) const
{
    using Event = C_4JInput::ContainerPointerEvent;
    const auto held = [&](int action) {
        const auto& keys = mBindings[EPcInputContext_Game][action];
        return std::any_of(keys.begin(), keys.end(), [&](int key) { return mInputDown[key]; });
    };
    if (catalog ? mCatalogLoadKey >= 0 : held(EControllerActions_LoadHotbar))
        return Event::LoadHotbar;
    if (catalog ? mCatalogSaveKey >= 0 : held(EControllerActions_SaveHotbar))
        return Event::SaveHotbar;
    return Event::Hotbar;
}

bool PcKeyboardMouse::QueueContainerShortcut(int input, bool control, bool catalog, unsigned long long timestamp)
{
    using Event = C_4JInput::ContainerPointerEvent;
    Event::Phase phase = Event::Hotbar;
    int button = -1;
    if (input >= SDL_SCANCODE_1 && input <= SDL_SCANCODE_9)
    {
        button = input - SDL_SCANCODE_1;
        if (catalog)
            phase = HotbarAction(true);
    }
    else if (!catalog && GameBindingMatches(EControllerActions_SwapOffhand, input))
        button = Inventory::OFFHAND_SLOT;
    else if (GameBindingMatches(EControllerActions_Drop, input))
    {
        phase = Event::Drop;
        button = control || mInputDown[SDL_SCANCODE_LCTRL] || mInputDown[SDL_SCANCODE_RCTRL] ? 1 : 0;
    }

    if (button < 0)
        return false;
    mContainerPointerEvents.push_back({phase, mPointerX, mPointerY, button, -1, false, timestamp});
    return true;
}

bool PcKeyboardMouse::QueueContainerButton(int input, bool down, unsigned long long timestamp)
{
    int mode = -1;
    if (input == kMouseInputBase + SDL_BUTTON_LEFT)
        mode = 0;
    else if (input == kMouseInputBase + SDL_BUTTON_RIGHT)
        mode = 1;
    else if (GameBindingMatches(EControllerActions_PickBlock, input))
        mode = 2;
    if (mode < 0)
        return false;
    using Event = C_4JInput::ContainerPointerEvent;
    mContainerPointerEvents.push_back(
        {down ? Event::Down : Event::Up, mPointerX, mPointerY, input, mode, QuickMoveHeld(), timestamp});
    return true;
}

void PcKeyboardMouse::HandleEvent(const SDL_Event& event, EPcInputContext context, bool mouseCaptured,
                                  bool containerPointer, bool containerMouseGestures)
{
    if (mCapturing && CaptureEvent(event))
        return;
    switch (event.type)
    {
    case SDL_EVENT_KEY_DOWN:
        if (event.key.repeat)
            break;
        if (containerPointer)
        {
            if (!containerMouseGestures
                && (event.key.scancode < SDL_SCANCODE_1 || event.key.scancode > SDL_SCANCODE_9))
            {
                if (GameBindingMatches(EControllerActions_LoadHotbar, event.key.scancode))
                {
                    mCatalogLoadKey = event.key.scancode;
                    break;
                }
                if (GameBindingMatches(EControllerActions_SaveHotbar, event.key.scancode))
                {
                    mCatalogSaveKey = event.key.scancode;
                    break;
                }
            }
            if (QueueContainerShortcut(event.key.scancode, (event.key.mod & SDL_KMOD_CTRL) != 0,
                                       !containerMouseGestures, event.key.timestamp)
                || (containerMouseGestures && QueueContainerButton(event.key.scancode, true, event.key.timestamp)))
                break;
        }
        if (context == EPcInputContext_Game)
        {
            const bool control = (event.key.mod & SDL_KMOD_CTRL) != 0
                                 || mInputDown[SDL_SCANCODE_LCTRL] || mInputDown[SDL_SCANCODE_RCTRL];
            QueuePickBlock(event.key.scancode, control);
            if (GameBindingMatches(EControllerActions_Drop, event.key.scancode))
                mDropStack = control;
        }
        TrackCreativeCraftingPress(event.key.scancode, true, context);
        PressInput(static_cast<int>(event.key.scancode), context);
        if (context == EPcInputContext_Game && event.key.scancode >= SDL_SCANCODE_1
            && event.key.scancode <= SDL_SCANCODE_9)
        {
            mHotbarSlot = static_cast<int>(event.key.scancode - SDL_SCANCODE_1);
            mHotbarAction = HotbarAction(false);
            if (mHotbarAction != C_4JInput::ContainerPointerEvent::Hotbar)
                mUsedCreativeHotbarModifier = true;
            mHotbarScroll = 0;
        }
        break;
    case SDL_EVENT_KEY_UP:
        if (event.key.scancode == mCatalogSaveKey)
            mCatalogSaveKey = -1;
        if (event.key.scancode == mCatalogLoadKey)
            mCatalogLoadKey = -1;
        TrackCreativeCraftingPress(event.key.scancode, false, context);
        ReleaseInput(static_cast<int>(event.key.scancode));
        if (containerPointer && containerMouseGestures)
            QueueContainerButton(event.key.scancode, false, event.key.timestamp);
        break;
    case SDL_EVENT_MOUSE_MOTION:
        mPointerX = event.motion.x;
        mPointerY = event.motion.y;
        mMotionSinceTick += SDL_fabsf(event.motion.xrel) + SDL_fabsf(event.motion.yrel);
        if (mouseCaptured)
        {
            mLookX += event.motion.xrel;
            mLookY += event.motion.yrel;
        }
        else
        {
            mPointerMoved = true;
            if (containerPointer && containerMouseGestures)
            {
                mContainerPointerEvents.push_back(
                    {C_4JInput::ContainerPointerEvent::Move, mPointerX, mPointerY, -1, -1, QuickMoveHeld(),
                     event.motion.timestamp});
            }
        }
        break;
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
        if (!mouseCaptured)
        {
            mPointerX = event.button.x;
            mPointerY = event.button.y;
            const int input = kMouseInputBase + event.button.button;
            if (containerPointer
                && ((containerMouseGestures && QueueContainerButton(input, true, event.button.timestamp))
                    || QueueContainerShortcut(input, false, !containerMouseGestures, event.button.timestamp)))
                break;
        }
        if (event.button.button < MOUSE_BUTTON_COUNT)
        {
            const int input = kMouseInputBase + event.button.button;
            if (context == EPcInputContext_Game)
            {
                const bool control = mInputDown[SDL_SCANCODE_LCTRL] || mInputDown[SDL_SCANCODE_RCTRL];
                QueuePickBlock(input, control);
                if (GameBindingMatches(EControllerActions_Drop, input))
                    mDropStack = control;
            }
            TrackCreativeCraftingPress(input, true, context);
            PressInput(input, context);
        }
        if (!mouseCaptured)
        {
            if (event.button.button == SDL_BUTTON_LEFT)
                mClicks |= QuickMoveHeld() ? C_4JInput::EPcMenuClick_Quick : C_4JInput::EPcMenuClick_Primary;
            else if (event.button.button == SDL_BUTTON_RIGHT)
                mClicks |= C_4JInput::EPcMenuClick_Secondary;
        }
        break;
    case SDL_EVENT_MOUSE_BUTTON_UP:
        if (event.button.button < MOUSE_BUTTON_COUNT)
        {
            const int input = kMouseInputBase + event.button.button;
            TrackCreativeCraftingPress(input, false, context);
            ReleaseInput(input);
        }
        if (!mouseCaptured)
        {
            mPointerX = event.button.x;
            mPointerY = event.button.y;
            if (containerPointer && containerMouseGestures)
                QueueContainerButton(kMouseInputBase + event.button.button, false, event.button.timestamp);
        }
        break;
    case SDL_EVENT_MOUSE_WHEEL:
    {
        int steps = event.wheel.integer_y;
        if (event.wheel.direction == SDL_MOUSEWHEEL_FLIPPED)
            steps = -steps;
        if (steps == 0)
            break;
        int input = steps > 0 ? INPUT_WHEEL_UP : INPUT_WHEEL_DOWN;
        mInputPressed[input] = true;
        mInputContext[input] = context;
        if (context == EPcInputContext_Game && !containerPointer)
        {
            TrackCreativeCraftingPress(input, true, context);
            TrackCreativeCraftingPress(input, false, context);
            mHotbarSlot = -1;
            mHotbarScroll -= steps;
        }
        else
        {
            mMenuWheel += steps;
        }
        break;
    }
    default:
        break;
    }
}

void PcKeyboardMouse::Update(EPcInputContext context, float initialRepeatDelay, float repeatDelay)
{
    unsigned long long now = SDL_GetTicksNS();
    mMovedThisTick = mMotionSinceTick >= kMouseActivityDistance;
    mMotionSinceTick = 0.0f;
    mAnyPressed = false;
    for (int input = 0; input < INPUT_COUNT; ++input)
    {
        if (mInputPressed[input])
            mAnyPressed = true;
    }

    for (int action = 0; action < ACTION_COUNT; ++action)
    {
        ActionState& state = mActions[action];
        bool down = false;
        bool pressed = false;
        bool menuSpaceBound = false;
        if (action == EControllerActions_MenuA || action == EControllerActions_MenuOk)
        {
            const std::vector<int>& menuInputs = mBindings[EPcInputContext_Menu][action];
            menuSpaceBound = std::find(menuInputs.begin(), menuInputs.end(), Key(SDL_SCANCODE_SPACE)) != menuInputs.end();
        }
        for (int bindingContext = 0; bindingContext < EPcInputContext_Count; ++bindingContext)
        {
            const std::vector<int>& inputs = mBindings[bindingContext][action];
            for (size_t index = 0; index < inputs.size(); ++index)
            {
                int input = inputs[index];
                if (mInputContext[input] != static_cast<EPcInputContext>(bindingContext))
                    continue;
                if (mInputDown[input] || mInputPressed[input])
                    down = true;
                if (mInputPressed[input])
                    pressed = true;
            }
        }
        if (menuSpaceBound)
        {
            const int enterKeys[2] = {Key(SDL_SCANCODE_RETURN), Key(SDL_SCANCODE_KP_ENTER)};
            for (int k = 0; k < 2; ++k)
            {
                int input = enterKeys[k];
                if (mInputContext[input] == EPcInputContext_Menu)
                {
                    if (mInputDown[input] || mInputPressed[input])
                        down = true;
                    if (mInputPressed[input])
                        pressed = true;
                }
            }
        }
        if (mFakeTicks[action] > 0)
        {
            --mFakeTicks[action];
            down = true;
            pressed = true;
        }
        if (pressed && !state.down)
        {
            state.pressTime = now;
            state.repeatStarted = false;
            state.nextRepeat = now + static_cast<unsigned long long>(initialRepeatDelay * 1.0e9f);
        }
        state.pressed = pressed && !state.down;
        state.released = state.down && !down;
        state.down = down;
        if (!down)
            state.repeatStarted = false;
    }
    mRepeatDelay = static_cast<unsigned long long>(repeatDelay * 1.0e9f);

    float forward = (mActions[EControllerActions_MoveForward].down ? 1.0f : 0.0f)
                    - (mActions[EControllerActions_MoveBackward].down ? 1.0f : 0.0f);
    float right = (mActions[EControllerActions_MoveRight].down ? 1.0f : 0.0f)
                  - (mActions[EControllerActions_MoveLeft].down ? 1.0f : 0.0f);
    if (context != EPcInputContext_Game)
    {
        mPickBlockPending = false;
        forward = 0.0f;
        right = 0.0f;
    }
    mMoveX = right;
    mMoveY = forward;

    for (int input = 0; input < INPUT_COUNT; ++input)
    {
        mInputPressed[input] = false;
    }
}

bool PcKeyboardMouse::ActionRepeat(int action)
{
    if (action < 0 || action >= ACTION_COUNT)
        return false;
    ActionState& state = mActions[action];
    if (!state.down)
        return false;
    if (!state.repeatStarted)
    {
        state.repeatStarted = true;
        return true;
    }
    unsigned long long now = SDL_GetTicksNS();
    if (now >= state.nextRepeat)
    {
        state.nextRepeat = now + mRepeatDelay;
        return true;
    }
    return false;
}

void PcKeyboardMouse::ReleaseAll()
{
    for (int input = 0; input < INPUT_COUNT; ++input)
    {
        mInputDown[input] = false;
        mInputPressed[input] = false;
    }
    mPickBlockPending = false;
    DiscardRelativeInput();
}

bool PcKeyboardMouse::ActionDown(int action) const
{
    return action >= 0 && action < ACTION_COUNT && mActions[action].down;
}

bool PcKeyboardMouse::ActionPressed(int action) const
{
    return action >= 0 && action < ACTION_COUNT && mActions[action].pressed;
}

bool PcKeyboardMouse::ActionReleased(int action) const
{
    return action >= 0 && action < ACTION_COUNT && mActions[action].released;
}

bool PcKeyboardMouse::AnyInputPressed() const
{
    return mAnyPressed;
}

float PcKeyboardMouse::MoveX() const
{
    return mMoveX;
}

float PcKeyboardMouse::MoveY() const
{
    return mMoveY;
}

bool PcKeyboardMouse::ConsumeLook(float* x, float* y)
{
    if (mLookX == 0.0f && mLookY == 0.0f)
        return false;
    *x = mLookX;
    *y = mLookY;
    mLookX = 0.0f;
    mLookY = 0.0f;
    return true;
}

bool PcKeyboardMouse::ConsumeHotbar(int* slot, int* scroll, C_4JInput::ContainerPointerEvent::Phase* preset)
{
    if (mHotbarSlot < 0 && mHotbarScroll == 0)
        return false;
    *slot = mHotbarSlot;
    *scroll = mHotbarScroll;
    *preset = mHotbarAction;
    mHotbarSlot = -1;
    mHotbarScroll = 0;
    return true;
}

int PcKeyboardMouse::ConsumeMenuWheel()
{
    int steps = mMenuWheel;
    mMenuWheel = 0;
    return steps;
}

bool PcKeyboardMouse::MouseMovedThisTick() const
{
    return mMovedThisTick;
}

bool PcKeyboardMouse::PointerMoved() const
{
    return mPointerMoved;
}

void PcKeyboardMouse::ClearPointerMoved()
{
    mPointerMoved = false;
}

float PcKeyboardMouse::PointerX() const
{
    return mPointerX;
}

float PcKeyboardMouse::PointerY() const
{
    return mPointerY;
}

void PcKeyboardMouse::SetPointer(float x, float y)
{
    mPointerX = x;
    mPointerY = y;
}

unsigned int PcKeyboardMouse::ConsumeClicks()
{
    unsigned int clicks = mClicks;
    mClicks = 0;
    return clicks;
}

std::vector<C_4JInput::ContainerPointerEvent> PcKeyboardMouse::ConsumeContainerPointerEvents()
{
    std::vector<C_4JInput::ContainerPointerEvent> events;
    events.swap(mContainerPointerEvents);
    return events;
}

void PcKeyboardMouse::ResetContainerPointerEvents()
{
    mContainerPointerEvents.clear();
    mCatalogSaveKey = -1;
    mCatalogLoadKey = -1;
}

void PcKeyboardMouse::DiscardRelativeInput()
{
    mDeferredCreativeCrafting = -1;
    mUsedCreativeHotbarModifier = false;
    mCreativeCraftingPressed = false;
    mDropStack = false;
    mLookX = 0.0f;
    mLookY = 0.0f;
    mHotbarSlot = -1;
    mHotbarScroll = 0;
    mMenuWheel = 0;
    mClicks = 0;
    mPointerMoved = false;
    ResetContainerPointerEvents();
    mContainerPointerEvents.push_back({C_4JInput::ContainerPointerEvent::Cancel, 0, 0, -1, -1, false, 0});
}

bool PcKeyboardMouse::AnyInputDown() const
{
    for (int input = 0; input < INPUT_COUNT; ++input)
    {
        if (mInputDown[input])
            return true;
    }
    return false;
}

void PcKeyboardMouse::SetFakeAction(int action, int ticks)
{
    if (action >= 0 && action < ACTION_COUNT && ticks > mFakeTicks[action])
        mFakeTicks[action] = ticks;
}
