#include <cmath>
#include <cstring>
#include <map>
#include "game/util/Math.hpp"
#include "game/ui/FJ_List.hpp"
#include "game/ui/FJ_ListButton.hpp"
#include "game/ui/FJ_MenuButton.hpp"
#include "game/ui/FJ_Label.hpp"
#include "game/ui/FJ_CheckBox.hpp"
#include "game/ui/FJ_Slider.hpp"
#include "game/ui/FJ_TextInput.hpp"

#include "game/ui/FJ_List_MultiList.hpp"
#include "game/ui/FJ_Factory.hpp"
#include "game/ui/FJ_FuiNode.hpp"
#include "game/ui/FJ_ListButtonController.hpp"
#include "game/ui/FJ_ListButtonIconLeft.hpp"
#include "game/ui/FJ_FuiNodeStage.hpp"
#include "game/ui/fui.hpp"
#include "game/ui/fuiRenderNode.hpp"
#include "game/ui/fuiRenderNodeCodeGenRect.hpp"
#include "game/ui/fuiRenderNodeEditText.hpp"
#include "game/ui/fuiRenderNodeTimeline.hpp"


FJ_List_MultiList::FJ_List_MultiList(fuiRenderNode* renderNode) : FJ_List(renderNode)
{
}

FJ_List* FJ_List_MultiList::Create(fuiRenderNode* renderNode)
{
    return new FJ_List_MultiList(renderNode);
}

uint32_t FJ_List_MultiList::getType()
{
    return 0x8031;
}

void FJ_List_MultiList::addNewItem_Label(const std::wstring& label)
{
    FJ_Label* item = static_cast<FJ_Label*>(
        m_checkboxTick ? FJ_Factory::createObject("fourj.Labels.FJ_ListLabel_SmallBlack", m_pRenderNode, true, NULL)
                       : FJ_Factory::createObject("fourj.Labels.FJ_ListLabel_Black", m_pRenderNode, true, NULL));
    addNewListItem(item, label, -1);
    item->Init(label);
}

void FJ_List_MultiList::addNewItem_Button(const std::wstring& label, int id, bool useEllipsis)
{
    FJ_Base* node = static_cast<FJ_Base*>(
        m_checkboxTick ? FJ_Factory::createObject("fourj.Buttons.FJ_ListButton_Small", m_pRenderNode, true, NULL)
                       : FJ_Factory::createObject("fourj.Buttons.FJ_ListButton_Medium", m_pRenderNode, true, NULL));
    node->asFJ_ListButton()->m_listButtonFlag = true;
    node->asFJ_ListButton()->UseEllipsis(useEllipsis);
    if (m_labelLists.size() > static_cast<unsigned int>(id) && m_labelLists[static_cast<unsigned int>(id)].size() != 0)
    {
        node->CheckLabelWidths(m_labelLists[static_cast<unsigned int>(id)]);
        m_labelLists[static_cast<unsigned int>(id)].clear();
    }
    addNewListItem(node, label, id);
    static_cast<FJ_ListButton*>(node)->Init(label, id);
}

void FJ_List_MultiList::addNewItem_MenuButton(const std::wstring& label, int id)
{
    FJ_MenuButton* node = static_cast<FJ_MenuButton*>(
        m_checkboxTick ? FJ_Factory::createObject("fourj.Buttons.FJ_MenuButton_Small", m_pRenderNode, true, NULL)
                       : FJ_Factory::createObject("fourj.Buttons.FJ_MenuButton_Normal", m_pRenderNode, true, NULL));
    if (m_labelLists.size() > static_cast<unsigned int>(id) && m_labelLists[static_cast<unsigned int>(id)].size() != 0)
    {
        node->CheckLabelWidths(m_labelLists[static_cast<unsigned int>(id)]);
        m_labelLists[static_cast<unsigned int>(id)].clear();
    }
    addNewListItem(node, label, id);
    node->Init(label, id);
}

void FJ_List_MultiList::addNewItem_ControllerButton(const std::wstring& label, const std::wstring& secondaryLabel,
                                                    bool html, int id)
{
    FJ_ListButtonController* item = static_cast<FJ_ListButtonController*>(
        m_checkboxTick
            ? FJ_Factory::createObject("fourj.Buttons.FJ_ListButtonController_Small", m_pRenderNode, true, NULL)
            : FJ_Factory::createObject("fourj.Buttons.FJ_ListButtonController_Normal", m_pRenderNode, true, NULL));
    if (m_labelLists.size() > static_cast<unsigned int>(id) && m_labelLists[static_cast<unsigned int>(id)].size() != 0)
    {
        item->CheckLabelWidths(m_labelLists[static_cast<unsigned int>(id)]);
        m_labelLists[static_cast<unsigned int>(id)].clear();
    }
    addNewListItem(item, label, id);
    item->Init(label, id);
    item->SetSecondaryText(secondaryLabel, true, html);
}

// Placement of the pack icon on a button, in pixels measured on the button itself.
//   kPackIconOffsetX: 0 is the left edge of the button texture, 2 moves the icon two pixels to the right.
//   kPackIconOffsetY: 0 is the very top of the button texture, higher values move the icon down.
//   kPackIconSize: how many pixels tall and wide the (square) icon is. 0 means "as tall as the button".
// The pack name always starts kPackIconTextGap pixels after the right edge of the icon.
static const int kPackIconOffsetX = 2;
static const int kPackIconOffsetY = 2;
static const int kPackIconSize = 88;
static const int kPackIconTextGap = 8;
// Vertical position of the text on the right of a pack button ("Built In"), in pixels. 0 is where it sits by default,
// higher values move it further down from the top right corner, negative values move it up.
static const int kPackSecondaryTextOffsetY = -18;
// Empty space between two pack buttons, in pixels.
static const int kPackButtonGap = 6;

namespace
{
struct PackButtonLayout
{
    FJ_ListButtonController* item;
    bool fixLabelX;
    float labelX;
    float labelBaseY;
    float secondaryBaseY;
    float labelShiftY;
    float secondaryOffsetY;
};

// Draws one image on a pack button: the pack icon, or the normal or the selected button background.
//
// Pack nodes share immutable textures. The last node releases the acquired texture.
//
// Changing a button's state (focused, unfocused, ...) makes its timeline place its children again. That resets the
// label's position, can delete extra children and brings the stock button art back. These nodes are pinned to a depth
// the timeline never uses so they are not replaced. The normal background also runs after the timeline every frame:
// it puts the stock art out of sight and puts the labels back where they belong, so the look never depends on the
// button's state.
struct PackTexture
{
    int id;
    unsigned int width;
    unsigned int height;
    unsigned int references;
    bool borrowed;
};

std::map<std::wstring, PackTexture> sPackTextures;

void ReleasePackTexture(int texture)
{
    for (std::map<std::wstring, PackTexture>::iterator it = sPackTextures.begin(); it != sPackTextures.end(); ++it)
    {
        if (it->second.id != texture)
            continue;
        if (--it->second.references == 0)
        {
            if (!it->second.borrowed)
                gFui->releaseCustomTexture(texture);
            sPackTextures.erase(it);
        }
        return;
    }
}

class PackButtonNode : public fuiRenderNodeCodeGenRect
{
public:
    enum Role
    {
        eRole_Icon,
        eRole_BackgroundNormal,
        eRole_BackgroundSelected
    };

    PackButtonNode(fuiRenderNode* parent, fuiRect* rect, const char* name, unsigned int textureWidth,
                   unsigned int textureHeight, int textureId, bool textureAlpha, Role role,
                   const PackButtonLayout& layout)
        : fuiRenderNodeCodeGenRect(parent, rect, name, textureWidth, textureHeight, textureId, true, true),
          m_sharedTexture(textureId),
          m_role(role),
          m_layout(layout)
    {
        (void)textureAlpha;
    }

    virtual ~PackButtonNode()
    {
        // The base node borrows this texture; release our shared ownership here.
        ReleasePackTexture(m_sharedTexture);
    }

    void pinDepth(unsigned int depth)
    {
        m_symbolIndex = depth;
    }

    virtual void gather(bool recurse)
    {
        fuiRenderNodeCodeGenRect::gather(recurse);
        if (m_role == eRole_Icon)
            return;

        const bool selected = m_layout.item->getCurrentState() == 1;
        if (m_role == eRole_BackgroundSelected)
        {
            setVisibility(selected);
            return;
        }
        setVisibility(!selected);

        FJ_FuiNode* label = m_layout.item->getChildByName(std::string("FJ_TextContainer"));
        if (label != NULL)
        {
            if (m_layout.fixLabelX && std::fabs(label->getX() - m_layout.labelX) > 0.01f)
                label->setX(m_layout.labelX);
            const float labelY = m_layout.labelBaseY + m_layout.labelShiftY;
            if (std::fabs(label->getY() - labelY) > 0.01f)
                label->setY(labelY);
        }
        FJ_FuiNode* secondary = m_layout.item->getChildByName(std::string("FJ_TextContainer_2"));
        if (secondary != NULL)
        {
            const float secondaryY = m_layout.secondaryBaseY + m_layout.labelShiftY + m_layout.secondaryOffsetY;
            if (std::fabs(secondary->getY() - secondaryY) > 0.01f)
                secondary->setY(secondaryY);
        }

        // Hide everything else the stock button draws (its background, highlight and outline).
        fuiRenderNodeTimeline* timeline =
            m_parent != NULL ? static_cast<fuiRenderNodeTimeline*>(m_parent->asTimeline()) : NULL;
        if (timeline == NULL)
            return;
        for (int index = 0; index < timeline->getNumChildren(); ++index)
        {
            fuiRenderNode* child = timeline->getChildAt(index);
            const char* childName = child->getName();
            if (child == this || std::strcmp(childName, "FJ_TextContainer") == 0
                || std::strcmp(childName, "FJ_TextContainer_2") == 0 || std::strncmp(childName, "PackButton", 10) == 0)
                continue;
            if (child->getAlpha() != 0.0f)
                child->setAlpha(0.0f);
        }
    }

private:
    int m_sharedTexture;
    Role m_role;
    PackButtonLayout m_layout;
};

// Asks for a texture and returns -1 when there is none.
int AcquireTexture(const std::wstring& name, unsigned int& width, unsigned int& height, bool& hasAlpha)
{
    width = 0;
    height = 0;
    hasAlpha = false;
    std::map<std::wstring, PackTexture>::iterator found = sPackTextures.find(name);
    if (found != sPackTextures.end())
    {
        ++found->second.references;
        width = found->second.width;
        height = found->second.height;
        hasAlpha = found->second.borrowed;
        return found->second.id;
    }
    int texture = static_cast<int>(gFui->getCustomTexture(name, &width, &height, &hasAlpha));
    if (texture >= 0)
    {
        PackTexture entry = {texture, width, height, 1, hasAlpha};
        sPackTextures[name] = entry;
    }
    return texture;
}
} // namespace

// A controller button with an optional square icon on the left (see the kPackIcon* settings above). The label starts
// kPackIconTextGap pixels after the icon so the two never touch. With buttonNormal/buttonSelected (registered
// textures) the button is drawn from those images instead of the stock art. buttonAspect is the images' height divided
// by their width (the texture callback does not report real sizes); the button keeps that proportion at its own width,
// so the list spacing and the clickable area follow.
void FJ_List_MultiList::addNewItem_ControllerButtonIcon(const std::wstring& label, const std::wstring& secondaryLabel,
                                                        bool html, int id, const std::wstring& textureName,
                                                        const std::wstring& buttonNormal,
                                                        const std::wstring& buttonSelected, float buttonAspect)
{
    FJ_ListButtonController* item = static_cast<FJ_ListButtonController*>(
        m_checkboxTick
            ? FJ_Factory::createObject("fourj.Buttons.FJ_ListButtonController_Small", m_pRenderNode, true, NULL)
            : FJ_Factory::createObject("fourj.Buttons.FJ_ListButtonController_Normal", m_pRenderNode, true, NULL));
    if (m_labelLists.size() > static_cast<unsigned int>(id) && m_labelLists[static_cast<unsigned int>(id)].size() != 0)
    {
        item->CheckLabelWidths(m_labelLists[static_cast<unsigned int>(id)]);
        m_labelLists[static_cast<unsigned int>(id)].clear();
    }
    addNewListItem(item, label, id);

    const float scaleX = item->getScaleX();
    const float scaleY = item->getScaleY();
    const float stockHeight = item->getHeight();
    const fuiRect bounds = item->getRect(item);
    const float localWidth = bounds.xMax - bounds.xMin;

    unsigned int normalWidth = 0;
    unsigned int normalHeight = 0;
    unsigned int selectedWidth = 0;
    unsigned int selectedHeight = 0;
    bool normalAlpha = false;
    bool selectedAlpha = false;
    int normalTexture = -1;
    int selectedTexture = -1;
    bool hasButtonArt = !buttonNormal.empty() && !buttonSelected.empty() && buttonAspect > 0.0f && scaleX > 0.0f
                        && scaleY > 0.0f && localWidth > 0.0f;
    if (hasButtonArt)
    {
        normalTexture = AcquireTexture(buttonNormal, normalWidth, normalHeight, normalAlpha);
        selectedTexture = AcquireTexture(buttonSelected, selectedWidth, selectedHeight, selectedAlpha);
        if (normalTexture == -1 || selectedTexture == -1)
        {
            if (normalTexture != -1)
                ReleasePackTexture(normalTexture);
            if (selectedTexture != -1)
                ReleasePackTexture(selectedTexture);
            hasButtonArt = false;
        }
    }
    // The button keeps the images' proportions on screen. The stock button can be scaled differently horizontally and
    // vertically, so work out the height from the width in pixels.
    // A whole number of pixels, so every row has the same height and the gaps between rows do not vary by a pixel.
    const float buttonHeight =
        hasButtonArt ? static_cast<float>(Math::round(localWidth * scaleX * buttonAspect)) : stockHeight;
    const float buttonLocalHeight = hasButtonArt ? buttonHeight / scaleY : 0.0f;

    const float iconSize = kPackIconSize > 0 ? static_cast<float>(kPackIconSize) : buttonHeight;
    const bool hasIcon = !textureName.empty() && scaleX > 0.0f && scaleY > 0.0f && iconSize > 0.0f;

    PackButtonLayout layout;
    layout.item = item;
    layout.fixLabelX = false;
    layout.labelX = 0.0f;
    layout.labelBaseY = 0.0f;
    layout.secondaryBaseY = 0.0f;
    layout.labelShiftY = hasButtonArt && scaleY > 0.0f ? (buttonHeight - stockHeight) * 0.5f / scaleY : 0.0f;
    layout.secondaryOffsetY = scaleY > 0.0f ? static_cast<float>(kPackSecondaryTextOffsetY) / scaleY : 0.0f;

    // Move the label before Init so the ellipsis check already sees its final position.
    if (hasIcon)
    {
        FJ_FuiNode* container = item->getChildByName(std::string("FJ_TextContainer"));
        fuiRenderNodeEditText* field = item->GetTextField();
        if (container != NULL && field != NULL)
        {
            const float currentStart = (container->getX() + field->getX()) * scaleX;
            const float wantedStart =
                static_cast<float>(kPackIconOffsetX) + iconSize + static_cast<float>(kPackIconTextGap);
            layout.labelX = container->getX() + (wantedStart - currentStart) / scaleX;
            container->setX(layout.labelX);
            layout.fixLabelX = true;
        }
    }

    item->Init(label, id);
    item->SetSecondaryText(secondaryLabel, true, html);

    if (hasButtonArt)
    {
        // The list stacks its rows by this height plus its own row spacing, so this is the button plus the gap below it.
        float rowHeight = buttonHeight + static_cast<float>(kPackButtonGap - m_verticalSpacing);
        if (rowHeight < buttonHeight)
            rowHeight = buttonHeight;
        item->SetListHeight(rowHeight);

        FJ_FuiNode* container = item->getChildByName(std::string("FJ_TextContainer"));
        FJ_FuiNode* secondary = item->getChildByName(std::string("FJ_TextContainer_2"));
        layout.labelBaseY = container != NULL ? container->getY() : 0.0f;
        layout.secondaryBaseY = secondary != NULL ? secondary->getY() : 0.0f;

        fuiRect backgroundRect;
        backgroundRect.xMin = bounds.xMin;
        backgroundRect.yMin = bounds.yMin;
        backgroundRect.xMax = bounds.xMax;
        backgroundRect.yMax = bounds.yMin + buttonLocalHeight;

        PackButtonNode* selectedNode = new PackButtonNode(
            item->getStage()->m_pRenderNode, &backgroundRect, "PackButtonBackgroundSelected", selectedWidth,
            selectedHeight, selectedTexture, selectedAlpha, PackButtonNode::eRole_BackgroundSelected, layout);
        FJ_FuiNode* selectedFui = new FJ_FuiNode(selectedNode);
        selectedNode->setFuiNode(selectedFui);
        item->addChildAt(selectedFui, 0);
        selectedNode->pinDepth(0);

        PackButtonNode* normalNode = new PackButtonNode(
            item->getStage()->m_pRenderNode, &backgroundRect, "PackButtonBackground", normalWidth, normalHeight,
            normalTexture, normalAlpha, PackButtonNode::eRole_BackgroundNormal, layout);
        FJ_FuiNode* normalFui = new FJ_FuiNode(normalNode);
        normalNode->setFuiNode(normalFui);
        item->addChildAt(normalFui, 0);
        normalNode->pinDepth(0);
    }

    if (!hasIcon)
        return;
    unsigned int width = 0;
    unsigned int height = 0;
    bool hasAlpha = false;
    int texture = AcquireTexture(textureName, width, height, hasAlpha);
    if (texture == -1)
        return;
    fuiRect rect;
    rect.xMin = static_cast<float>(kPackIconOffsetX) / scaleX;
    rect.yMin = static_cast<float>(kPackIconOffsetY) / scaleY;
    rect.xMax = rect.xMin + iconSize / scaleX;
    rect.yMax = rect.yMin + iconSize / scaleY;
    PackButtonNode* renderNode = new PackButtonNode(item->getStage()->m_pRenderNode, &rect, "PackButtonIcon", width,
                                                    height, texture, hasAlpha, PackButtonNode::eRole_Icon, layout);
    FJ_FuiNode* icon = new FJ_FuiNode(renderNode);
    renderNode->setFuiNode(icon);
    item->addChild(icon);
    renderNode->pinDepth(0x7ffffff0u);
}

void FJ_List_MultiList::addNewItem_IconButton(const std::wstring& html, const std::wstring& textureName, int id)
{
    FJ_ListButtonIconLeft* item = static_cast<FJ_ListButtonIconLeft*>(
        m_checkboxTick ? FJ_Factory::createObject("fourj.Buttons.FJ_ListButtonIconLeft_Small", m_pRenderNode, true, NULL)
                       : FJ_Factory::createObject("fourj.Buttons.FJ_ListButtonIconLeft_Normal", m_pRenderNode, true,
                                                  NULL));
    addNewListItem(item, html, id);
    item->UseHtmlText();
    item->Init(html, id);
    item->SetSlotID(m_id, false);
    item->SetTextureName(textureName, L"");
}

void FJ_List_MultiList::addNewItem_CheckBox(const std::wstring& label, int id, bool checked)
{
    FJ_CheckBox* item = static_cast<FJ_CheckBox*>(
        m_checkboxTick ? FJ_Factory::createObject("fourj.Checkbox.FJ_CheckBox_Small", m_pRenderNode, true, NULL)
                       : FJ_Factory::createObject("fourj.Checkbox.FJ_CheckBox_Normal", m_pRenderNode, true, NULL));
    if (m_labelLists.size() > static_cast<unsigned int>(id) && m_labelLists[static_cast<unsigned int>(id)].size() != 0)
    {
        item->CheckLabelWidths(m_labelLists[static_cast<unsigned int>(id)]);
        m_labelLists[static_cast<unsigned int>(id)].clear();
    }
    addNewListItem(item, label, id);
    item->Init(label, id, checked);
}

void FJ_List_MultiList::addNewItem_Slider(const std::wstring& label, int id, int minValue, int maxValue, int value,
                                          bool repeat, int repeatDelay, int repeatStep)
{
    FJ_Slider* item = static_cast<FJ_Slider*>(
        m_checkboxTick ? FJ_Factory::createObject("fourj.FJ_Slider_Small", m_pRenderNode, true, NULL)
                       : FJ_Factory::createObject("fourj.FJ_Slider_Normal", m_pRenderNode, true, NULL));
    if (m_labelLists.size() > static_cast<unsigned int>(id) && m_labelLists[static_cast<unsigned int>(id)].size() != 0)
    {
        item->CheckLabelWidths(m_labelLists[static_cast<unsigned int>(id)]);
        m_labelLists[static_cast<unsigned int>(id)].clear();
    }
    addNewListItem(item, label, id);
    item->Init(label, id, minValue, maxValue, value, repeat, repeatDelay, repeatStep);
}

void FJ_List_MultiList::addNewItem_TextInput(const std::wstring& label, int id, int charLimit)
{
    FJ_TextInput* item =
        m_checkboxTick ? FJ_Factory::createObject("fourj.TextInput.FJ_TextInput_Small", m_pRenderNode, true, NULL)
                             ->asFJ_TextInput()
                       : FJ_Factory::createObject("fourj.TextInput.FJ_TextInput_Normal", m_pRenderNode, true, NULL)
                             ->asFJ_TextInput();
    addNewListItem(item, label, id);
    item->Init(label, id);
    item->SetCharLimit(charLimit);
}

void FJ_List_MultiList::HandleCharInput(unsigned int character)
{
    FJ_TextInput* input = ReturnItem(GetActiveItem())->asFJ_TextInput();
    if (input != NULL)
        input->HandleDirectInput(character);
}

void FJ_List_MultiList::SetCheckBox(int index, bool checked)
{
    FJ_CheckBox* checkBox = ReturnItem(index)->asFJ_CheckBox();
    if (checkBox != NULL)
        checkBox->SetCheckBox(checked);
}

uint8_t FJ_List_MultiList::GetCheckBox(int index)
{
    FJ_CheckBox* checkBox = ReturnItem(index)->asFJ_CheckBox();
    if (checkBox != NULL)
        return checkBox->getChecked();
    return 0;
}

void FJ_List_MultiList::SetSliderValue(int index, int value)
{
    FJ_Slider* slider = ReturnItem(index)->asFJ_Slider();
    if (slider != NULL)
        slider->SetSliderValue(value);
}

uint32_t FJ_List_MultiList::GetSliderValue(int index)
{
    FJ_Slider* slider = ReturnItem(index)->asFJ_Slider();
    uint32_t value = 0;
    if (slider != NULL)
        value = slider->getSliderCurrent();
    return value;
}

void FJ_List_MultiList::SetSecondaryLabel(int index, const std::wstring& label, bool html, bool autoSize)
{
    FJ_ListButtonController* button = ReturnItem(index)->asFJ_ListButtonController();
    if (button != NULL)
        button->SetSecondaryText(label, html, autoSize);
}

void FJ_List_MultiList::ToggleButtonOutline(int index, bool show)
{
    FJ_Button* button = ReturnItem(index)->asFJ_Button();
    if (button != NULL)
        button->ToggleOutline(show);
}

void FJ_List_MultiList::SetPossibleLabels(int index, std::vector<std::wstring> labels)
{
    if (m_labelLists.size() <= static_cast<unsigned int>(index))
        m_labelLists.resize(index + 1);
    m_labelLists[index] = labels;
}
