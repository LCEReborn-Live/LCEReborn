#include "game/ui/FJ_QuadrantSignin.hpp"

#include <string>

#include "game/ui/FJ_Event.hpp"
#include "game/ui/FJ_FuiNode.hpp"
#include "game/ui/fuiRenderNode.hpp"
#if LCE_PLATFORM_PC && !LCE_PLATFORM_SWITCH
#include <algorithm>

#include "game/ui/fuiFile.hpp"
#include "game/ui/fuiRenderNodeTimeline.hpp"
#endif

std::string s_controllerNames[4] = {"Controller1", "Controller2", "Controller3", "Controller4"};
const std::string s_controllerStatusNames[5] = {"ConnectController", "PressToJoin", "PlayerDetails",
                                                "PlayerLoggedIn_ConnectController", "PlayerLoggedIn_NoController"};

FJ_QuadrantSignin::FJ_QuadrantSignin(fuiRenderNode* renderNode) : FJ_Document(renderNode)
{
}

FJ_Document* FJ_QuadrantSignin::Create(fuiRenderNode* renderNode)
{
    return new FJ_QuadrantSignin(renderNode);
}

unsigned int FJ_QuadrantSignin::getType()
{
    return 24;
}

void FJ_QuadrantSignin::_init(FJ_FuiNode* node, FJ_Event* event)
{
    static_cast<FJ_QuadrantSignin*>(node)->init(event);
}

void FJ_QuadrantSignin::ShowControllerTimer(int controller, bool visible)
{
    mControllers[controller]->getChildByName("Timer")->setVisible(visible);
}

void FJ_QuadrantSignin::SetControllerStatus(int controller, int status, int frame)
{
    mControllers[controller]->gotoAndStop(s_controllerStatusNames[status]);
    mControllers[controller]->getChildByName("Controllers")->getChildAt(0)->gotoAndStop(frame + 1);
    if (status == 1)
    {
        if (mABSwap)
            mControllers[controller]->getChildByName("ButtonGraphic")->gotoAndStop("StopO");
        else
            mControllers[controller]->getChildByName("ButtonGraphic")->gotoAndStop("StopX");
    }
    ShowControllerTimer(controller, false);
}

#if LCE_PLATFORM_PC && !LCE_PLATFORM_SWITCH
void FJ_QuadrantSignin::SetControllerButtons(int controller, fuiFile* skin, bool useRight)
{
    auto* node = mControllers[controller]->getRenderNodeChildByName("ButtonGraphic");
    if (node == NULL || node->asTimeline() == NULL)
        return;

    auto* button = static_cast<fuiRenderNodeTimeline*>(node);
    button->setBitmapSkin(skin);

    const bool right = skin != NULL ? useRight : mABSwap;
    const char* previousLabel = right ? "StopX" : "StopO";
    if (button->currentFrame() > 0 && button->currentLabel() == previousLabel)
        mControllers[controller]->getChildByName("ButtonGraphic")->gotoAndStop(right ? "StopO" : "StopX");
}

namespace
{
fuiRenderNode* addControllerGraphic(fuiRenderNodeTimeline* holder, fuiFile* skin, const char* symbol)
{
    auto* graphic = reinterpret_cast<fuiRenderNode*>(skin->createNodeFromSymbol(symbol, holder, skin->fileIndex));
    if (graphic == nullptr)
        return nullptr;

    const auto bounds = graphic->getBounds();
    const float width = bounds.xMax - bounds.xMin;
    const float height = bounds.yMax - bounds.yMin;
    fuiRect target = {};
    holder->getChildAt(0)->getParentSpaceBounds(&target);
    const float targetWidth = target.xMax - target.xMin;
    const float targetHeight = target.yMax - target.yMin;
    if (width <= 0 || height <= 0 || targetWidth <= 0 || targetHeight <= 0)
    {
        delete graphic;
        return nullptr;
    }

    const float scale = std::min(targetWidth / width, targetHeight / height);
    holder->addChild(graphic);
    graphic->setScaleX(scale);
    graphic->setScaleY(scale);
    graphic->setX((target.xMin + target.xMax - (bounds.xMin + bounds.xMax) * scale) * 0.5f);
    graphic->setY((target.yMin + target.yMax - (bounds.yMin + bounds.yMax) * scale) * 0.5f);
    return graphic;
}
}

void FJ_QuadrantSignin::SetControllerGraphic(int controller, fuiFile* skin, ControllerGraphic type)
{
    auto* node = mControllers[controller]->getRenderNodeChildByName("Controllers");
    if (node == nullptr || node->asTimeline() == nullptr)
        return;
    auto* holder = static_cast<fuiRenderNodeTimeline*>(node);
    if (holder->getNumChildren() == 0)
        return;

    constexpr const char* symbols[] = {"DualShock3Controller", "Controller_Small", "SwitchProController", "JoyConPair"};
    const int selected = skin == nullptr ? -1 : static_cast<int>(type) - 1;
    bool hasCustomGraphic = false;
    bool showCustomGraphic = false;
    for (int i = 0; i < static_cast<int>(ControllerGraphic::Count) - 1; ++i)
    {
        auto*& graphic = mControllerGraphics[controller][i];
        if (graphic != nullptr && holder->getChildIndex(graphic) == 0xffffffffu)
            graphic = nullptr;
        if (graphic == nullptr && selected == i)
            graphic = addControllerGraphic(holder, skin, symbols[i]);

        if (graphic != nullptr)
        {
            graphic->setVisibility(selected == i);
            hasCustomGraphic = true;
            showCustomGraphic |= selected == i;
        }
    }
    if (hasCustomGraphic)
        holder->getChildAt(0)->setVisibility(!showCustomGraphic);
}
#endif

void FJ_QuadrantSignin::ShowTimerAnimation(FJ_Event* event)
{
    event->m_pTarget->getParent()->getChildByName("Timer")->setVisible(true);
}

void FJ_QuadrantSignin::_ShowTimerAnimation(FJ_FuiNode* node, FJ_Event* event)
{
    static_cast<FJ_QuadrantSignin*>(node)->ShowTimerAnimation(event);
}

void FJ_QuadrantSignin::init(FJ_Event* event)
{
    for (int i = 0; i < 4; ++i)
    {
        mControllers[i] = getChildByName(s_controllerNames[i]);
        ShowControllerTimer(i, false);
        SetControllerStatus(i, 0, 1);
        mControllers[i]
            ->getChildByName("ButtonGraphic")
            ->addEventListener(eFJEventType_ShowTimerAnimation, this, _ShowTimerAnimation, false);
    }
    mABSwap = false;
}

void FJ_QuadrantSignin::SetABSwap(bool swap)
{
    mABSwap = swap;
    if (swap)
    {
        mControllers[0]->getChildByName("ButtonGraphic")->gotoAndStop("StopO");
        mControllers[1]->getChildByName("ButtonGraphic")->gotoAndStop("StopO");
        mControllers[2]->getChildByName("ButtonGraphic")->gotoAndStop("StopO");
        mControllers[3]->getChildByName("ButtonGraphic")->gotoAndStop("StopO");
    }
    else
    {
        mControllers[0]->getChildByName("ButtonGraphic")->gotoAndStop("StopX");
        mControllers[1]->getChildByName("ButtonGraphic")->gotoAndStop("StopX");
        mControllers[2]->getChildByName("ButtonGraphic")->gotoAndStop("StopX");
        mControllers[3]->getChildByName("ButtonGraphic")->gotoAndStop("StopX");
    }
}

void FJ_QuadrantSignin::JoinButtonPressed(int controller)
{
    SetControllerStatus(controller, 1, 1);
}
