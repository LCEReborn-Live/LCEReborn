#ifndef PLATFORM_PC_KEYBOARDMOUSE_HPP
#define PLATFORM_PC_KEYBOARDMOUSE_HPP

#include <string>
#include <vector>

#include "platform/C4JInput.hpp"

union SDL_Event;

enum EPcInputContext
{
    EPcInputContext_Menu = 0,
    EPcInputContext_Game = 1,
    EPcInputContext_Count = 2
};

class PcKeyboardMouse
{
public:
    enum
    {
        ACTION_COUNT = 72,
        SCANCODE_COUNT = 512,
        MOUSE_BUTTON_COUNT = 8,
        INPUT_WHEEL_UP = SCANCODE_COUNT + MOUSE_BUTTON_COUNT,
        INPUT_WHEEL_DOWN = INPUT_WHEEL_UP + 1,
        INPUT_COUNT = INPUT_WHEEL_DOWN + 1,
        HOTBAR_SIZE = 9
    };

    PcKeyboardMouse();

    void LoadBindings(const std::string& path);
    bool SaveBindings(const std::string& path) const;
    void SetDefaultBindings();
    const std::vector<int>& GetBindings(EPcInputContext context, int action) const;
    void SetBindings(EPcInputContext context, int action, const std::vector<int>& inputs);
    static std::string InputName(int input);
    static std::string DisplayName(int input);
    static EPcInputContext ActionContext(int action);
    static bool PointerPromptInput(int action, int* input, int* modifier);
    static bool IsLookAction(int action);
    static int InputFromName(const std::string& name);
    static const char* ActionName(int action);

    void HandleEvent(const SDL_Event& event, EPcInputContext context, bool mouseCaptured,
                     bool containerPointer = false, bool containerMouseGestures = true);
    void BeginCapture();
    void CancelCapture();
    int ConsumeCapture();
    void Update(EPcInputContext context, float initialRepeatDelay, float repeatDelay);
    void ReleaseAll();
    void SetFakeAction(int action, int ticks);

    bool ActionDown(int action) const;
    bool ActionPressed(int action) const;
    bool ActionReleased(int action) const;
    bool ActionRepeat(int action);
    bool AnyInputPressed() const;
    bool AnyInputDown() const;
    float MoveX() const;
    float MoveY() const;

    bool ConsumeLook(float* x, float* y);
    bool ConsumeCreativeCraftingPress();
    bool DropIncludesStack() const { return mDropStack; }
    bool ConsumePickBlock(bool& includeData);
    bool ConsumeHotbar(int* slot, int* scroll, C_4JInput::ContainerPointerEvent::Phase* preset);
    int ConsumeMenuWheel();
    bool PointerMoved() const;
    bool MouseMovedThisTick() const;
    void ClearPointerMoved();
    float PointerX() const;
    float PointerY() const;
    void SetPointer(float x, float y);
    unsigned int ConsumeClicks();
    std::vector<C_4JInput::ContainerPointerEvent> ConsumeContainerPointerEvents();
    bool QuickMoveHeld() const;
    bool PrimaryHeld() const;
    void DiscardRelativeInput();
    void ResetContainerPointerEvents();

private:
    struct ActionState
    {
        bool down;
        bool pressed;
        bool released;
        unsigned long long pressTime;
        unsigned long long nextRepeat;
        bool repeatStarted;
    };

    bool CaptureEvent(const SDL_Event& event);
    void PressInput(int input, EPcInputContext context);
    void ReleaseInput(int input);
    void AddBinding(EPcInputContext context, int action, int input);
    bool QueueContainerButton(int input, bool down, unsigned long long timestamp);
    bool QueueContainerShortcut(int input, bool control, bool catalog, unsigned long long timestamp);
    bool GameBindingMatches(int action, int input) const;
    void QueuePickBlock(int input, bool includeData);
    void TrackCreativeCraftingPress(int input, bool down, EPcInputContext context);
    C_4JInput::ContainerPointerEvent::Phase HotbarAction(bool catalog) const;

    std::vector<int> mBindings[EPcInputContext_Count][ACTION_COUNT];
    bool mInputDown[INPUT_COUNT];
    bool mInputPressed[INPUT_COUNT];
    EPcInputContext mInputContext[INPUT_COUNT];
    ActionState mActions[ACTION_COUNT];
    int mFakeTicks[ACTION_COUNT];
    bool mAnyPressed;
    float mMoveX;
    float mMoveY;
    float mLookX;
    float mLookY;
    int mHotbarSlot;
    int mHotbarScroll;
    C_4JInput::ContainerPointerEvent::Phase mHotbarAction = C_4JInput::ContainerPointerEvent::Hotbar;
    int mMenuWheel;
    float mPointerX;
    float mPointerY;
    bool mPointerMoved;
    float mMotionSinceTick;
    bool mMovedThisTick;
    unsigned int mClicks;
    std::vector<C_4JInput::ContainerPointerEvent> mContainerPointerEvents;
    int mDeferredCreativeCrafting = -1;
    bool mUsedCreativeHotbarModifier = false;
    bool mCreativeCraftingPressed = false;
    bool mDropStack = false;
    bool mPickBlockPending = false;
    bool mPickBlockData = false;
    int mCatalogSaveKey = -1;
    int mCatalogLoadKey = -1;
    unsigned long long mRepeatDelay;
    bool mCapturing;
    int mCaptured;
};

#endif
