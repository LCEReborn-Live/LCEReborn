#include "game/ui/UIScene_AbstractContainerMenu.hpp"
#include "game/core/StringIds.hpp"

#include <cmath>
#include <cstdio>
#include <cstring>

#include "game/client/render/Renderer.hpp"
#include "game/client/audio/SoundEvents.hpp"
#include "game/core/CConsoleMinecraftApp.hpp"
#include "game/core/CMinecraftApp.hpp"
#include "game/core/ConsoleUIController.hpp"
#include "game/core/GuiComponent.hpp"
#include "game/core/HtmlString.hpp"
#include "game/core/L10N.hpp"
#include "game/core/Minecraft.hpp"
#include "game/item/Inventory.hpp"
#include "game/item/Item.hpp"
#include "game/item/ItemInstance.hpp"
#include "game/minigame/Tutorial.hpp"
#include "game/ui/AbstractContainerMenu.hpp"
#include "game/ui/FJ_AbstractContainerDocument.hpp"
#include "game/ui/fui.hpp"
#include "game/ui/fuiFile.hpp"
#if LCE_PLATFORM_PC
#include "platform/CInput.hpp"
#endif
#include "game/ui/fuiRect.hpp"
#include "game/ui/fuiRenderNode.hpp"
#include "game/ui/UILayer.hpp"
#include "game/world/generation/MultiPlayerGameMode.hpp"
#include "game/world/generation/MultiplayerLocalPlayer.hpp"

extern ConsoleUIController gConsoleUIController;

UIScene_AbstractContainerMenu::UIScene_AbstractContainerMenu(int type, UILayer* layer) : UIScene(type, layer)
#if LCE_PLATFORM_PC
    , m_mouseCarried(ItemInstance::EMPTY), m_lastShiftStack(ItemInstance::EMPTY)
#endif
{
    m_focusSection = IUIScene_AbstractContainerMenu::ESceneSection_None;
    gConsoleUIController.OverrideSFX(m_playerId, 0, true);
    gConsoleUIController.OverrideSFX(m_playerId, 20, true);
    gConsoleUIController.OverrideSFX(m_playerId, 2, true);
    gConsoleUIController.OverrideSFX(m_playerId, 3, true);
    gConsoleUIController.OverrideSFX(m_playerId, 11, true);
    gConsoleUIController.OverrideSFX(m_playerId, 10, true);
    gConsoleUIController.OverrideSFX(m_playerId, 7, true);
    gConsoleUIController.OverrideSFX(m_playerId, 6, true);
    gConsoleUIController.OverrideSFX(m_playerId, 4, true);
    gConsoleUIController.OverrideSFX(m_playerId, 5, true);
    m_ignoreInput = false;
}

UIScene_AbstractContainerMenu::~UIScene_AbstractContainerMenu()
{
}

void UIScene_AbstractContainerMenu::PlatformInitialize(bool navigateBack, int pad, int startIndex)
{
    m_inventoryLabel.init(UIString(L10N::GetString(IDS_INVENTORY)));
    if (m_smallInventory)
    {
        static_cast<FJ_AbstractContainerDocument*>(m_movie->getRootNode()->getFuiNode())->HideInventory();
        m_hotbarList.UpdateControl();
        m_backgroundPanel.UpdateControl();
    }
    if (startIndex >= 0)
    {
        if (!m_smallInventory)
            m_inventoryList.addSlots(static_cast<unsigned int>(startIndex), 27);
        m_hotbarList.addSlots(static_cast<unsigned int>(startIndex + 27), 9);
    }

    float panelWidth = m_backgroundPanel.getWidth();
    float panelHeight = m_backgroundPanel.getHeight();
    float panelX = m_backgroundPanel.getXPos();
    float panelY = m_backgroundPanel.getYPos();

    m_pointerImageOffset.x = 0.0f;
    m_pointerImageOffset.y = 0.0f;
    m_panelMinX = panelX;
    m_panelMaxX = panelX + panelWidth;
    m_panelMinY = panelY;
    m_panelMaxY = panelY + panelHeight;

    float pointerMinY;
    if (gApp.GetLocalPlayerCount() > 1)
        pointerMinY = floorf(25.0f);
    else
        pointerMinY = panelY - 50.0f;
    m_pointerMinY = pointerMinY;
    m_pointerMinX = panelX - 50.0f;
    m_pointerMaxX = m_panelMaxX + 50.0f;
    m_pointerMaxY = m_panelMaxY + 25.0f;

    _UIVec2D itemPos;
    _UIVec2D itemSize;
    _UIVec2D sectionPos;
    GetItemScreenData(m_currentSection, 0, &itemPos, &itemSize);
    GetPositionOfSection(m_currentSection, &sectionPos);
    m_movieWidth = m_stageWidth;
    m_pointerPos.x = (itemSize.x * 0.5f + (sectionPos.x + itemPos.x)) - m_pointerImageOffset.x;
    m_pointerPos.y = (itemSize.y * 0.5f + (sectionPos.y + itemPos.y)) - m_pointerImageOffset.y;
    m_movieHeight = m_stageHeight;
#if LCE_PLATFORM_PC
    if (g_pInput->UsesKeyboard(m_playerId))
        PlacePointerAtMouse();
#endif

    int width;
    int height;
    m_layer->getRenderDimensions(width, height);
    if (width == 1280 && height == 480)
        width = 640;
    gFui->dispatchMouseMoveEvent(
        m_movie,
        static_cast<float>(
            static_cast<int>(m_pointerPos.x * (static_cast<float>(width) / static_cast<float>(m_stageWidth)))),
        static_cast<float>(
            static_cast<int>(m_pointerPos.y * (static_cast<float>(height) / static_cast<float>(m_stageHeight)))));
}

void UIScene_AbstractContainerMenu::InitDataAssociations(int, AbstractContainerMenu*, int)
{
}

void UIScene_AbstractContainerMenu::setSectionFocus(IUIScene_AbstractContainerMenu::ESceneSection section, int)
{
    UIControl* selectedSection = getSection(section);
    if (selectedSection != NULL)
        selectedSection->setFocus(true);

    if (m_focusSection != IUIScene_AbstractContainerMenu::ESceneSection_None)
    {
        UIControl* previousSection = getSection(m_focusSection);
        if (previousSection != selectedSection && previousSection != NULL)
            previousSection->setFocus(false);
    }
    m_focusSection = section;
}

void UIScene_AbstractContainerMenu::setFocusToPointer(int)
{
    if (m_focusSection != IUIScene_AbstractContainerMenu::ESceneSection_None)
    {
        UIControl* previousSection = getSection(m_focusSection);
        if (previousSection != NULL)
            previousSection->setFocus(false);
    }
    m_focusSection = IUIScene_AbstractContainerMenu::ESceneSection_None;
}

void UIScene_AbstractContainerMenu::SetPointerText(std::vector<HtmlString>* description, bool newSlot)
{
    m_cursor.setLabel(UIString(HtmlString::Compose(description)), false, newSlot);
}

not_null_ptr<ItemInstance> UIScene_AbstractContainerMenu::getSlotItem(
    IUIScene_AbstractContainerMenu::ESceneSection section, int slotIndex)
{
    Slot* slot = m_menu->getSlot(getSectionStartOffset(section) + slotIndex);
    if (slot != NULL)
        return slot->getItem();
    return ItemInstance::EMPTY;
}

Slot* UIScene_AbstractContainerMenu::getSlot(IUIScene_AbstractContainerMenu::ESceneSection section, int slotIndex)
{
    return m_menu->getSlot(getSectionStartOffset(section) + slotIndex);
}

bool UIScene_AbstractContainerMenu::isSlotEmpty(IUIScene_AbstractContainerMenu::ESceneSection section, int slotIndex)
{
    Slot* slot = m_menu->getSlot(getSectionStartOffset(section) + slotIndex);
    if (slot != NULL)
        return !slot->hasItem();
    return false;
}

void UIScene_AbstractContainerMenu::adjustPointerForSafeZone()
{
}

unsigned int UIScene_AbstractContainerMenu::mapElementsAndNames()
{
    fuiRenderNode* currentNode = m_movie->getRootNode();
    {
        m_mainPanel.setupControl(this, currentNode, std::string("MainPanel"));
        m_controls.push_back(&m_mainPanel);
    }
    {
        fuiRenderNode* parentNode = currentNode;
        currentNode = m_mainPanel.getFuiRenderNode();
        {
            m_backgroundPanel.setupControl(this, currentNode, std::string("BackgroundPanel"));
            m_controls.push_back(&m_backgroundPanel);
        }
        {
            m_hotbarList.setupControl(this, currentNode, std::string("hotbarList"));
            m_controls.push_back(&m_hotbarList);
        }
        {
            m_inventoryList.setupControl(this, currentNode, std::string("inventoryList"));
            m_controls.push_back(&m_inventoryList);
        }
        {
            m_cursor.setupControl(this, currentNode, std::string("cursor"));
            m_controls.push_back(&m_cursor);
        }
        {
            m_inventoryLabel.setupControl(this, currentNode, std::string("inventoryLabel"));
            m_controls.push_back(&m_inventoryLabel);
        }
        currentNode = parentNode;
    }
    return 1;
}

void UIScene_AbstractContainerMenu::handleDestroy()
{
#if LCE_PLATFORM_PC
    cancelMouseGesture();
#endif
    m_menu->clearQuickCraftPreview();
    Minecraft* minecraft = Minecraft::GetInstance();
    if (minecraft->mGameModes[m_playerId] != NULL)
    {
        MultiPlayerGameMode* gameMode = Minecraft::GetInstance()->mGameModes[m_playerId];
        if (gameMode != NULL)
        {
            Tutorial* tutorial = gameMode->getTutorial();
            if (tutorial != NULL)
                tutorial->changeTutorialState(m_previousTutorialState, NULL);
        }
    }

    if (minecraft->mLocalPlayers[m_playerId] != NULL
        && minecraft->mLocalPlayers[m_playerId]->mContainerMenu->m_containerId == m_menu->m_containerId)
        minecraft->mLocalPlayers[m_playerId]->closeContainer();

    gConsoleUIController.OverrideSFX(m_playerId, 0, false);
    gConsoleUIController.OverrideSFX(m_playerId, 20, false);
    gConsoleUIController.OverrideSFX(m_playerId, 2, false);
    gConsoleUIController.OverrideSFX(m_playerId, 3, false);
    gConsoleUIController.OverrideSFX(m_playerId, 11, false);
    gConsoleUIController.OverrideSFX(m_playerId, 10, false);
    gConsoleUIController.OverrideSFX(m_playerId, 7, false);
    gConsoleUIController.OverrideSFX(m_playerId, 6, false);
    gConsoleUIController.OverrideSFX(m_playerId, 4, false);
    gConsoleUIController.OverrideSFX(m_playerId, 5, false);
}

void UIScene_AbstractContainerMenu::handleLoseFocus()
{
#if LCE_PLATFORM_PC
    cancelMouseGesture();
    if (g_pInput->UsesKeyboard(m_playerId))
        g_pInput->SetContainerPointerTarget(NULL);
#endif
    UIScene::handleLoseFocus();
}

void UIScene_AbstractContainerMenu::tick()
{
    UIScene::tick();
#if LCE_PLATFORM_PC
    if (m_mouseButton >= 0 && (m_ignoreInput || !g_pInput->UsesKeyboard(m_playerId)))
        cancelMouseGesture();
    float mouseX;
    float mouseY;
    if (!m_ignoreInput && g_pInput->ConsumeMenuPointer(m_playerId, &mouseX, &mouseY)
        && TouchToPanel(mouseX, mouseY, &m_mousePointerX, &m_mousePointerY))
    {
        m_mousePointerPending = true;
    }
#endif
    onMouseTick();
#if LCE_PLATFORM_PC
    if (!usesContainerPointerEvents())
    {
        unsigned int clicks = g_pInput->ConsumeMenuClicks(m_playerId);
        int wheel = g_pInput->ConsumeMenuWheel(m_playerId);
        if (!m_ignoreInput)
        {
            if ((clicks & C_4JInput::EPcMenuClick_Quick) != 0)
                handleKeyDown(m_playerId, EControllerActions_MenuY, false);
            if ((clicks & C_4JInput::EPcMenuClick_Primary) != 0)
                handleKeyDown(m_playerId, EControllerActions_MenuA, false);
            if ((clicks & C_4JInput::EPcMenuClick_Secondary) != 0)
                handleKeyDown(m_playerId, EControllerActions_MenuX, false);
            if (wheel != 0)
                onMouseWheel(wheel);
        }
    }
    else if (!m_ignoreInput)
    {
        const int wheel = g_pInput->ConsumeMenuWheel(m_playerId);
        if (wheel != 0)
            onMouseWheel(wheel);
    }
#endif

    int width;
    int height;
    m_layer->getRenderDimensions(width, height);
    if (width == 1280 && height == 480)
        width = 640;
    gFui->dispatchMouseMoveEvent(
        m_movie,
        static_cast<float>(
            static_cast<int>(m_pointerPos.x * (static_cast<float>(width) / static_cast<float>(m_stageWidth)))),
        static_cast<float>(
            static_cast<int>(m_pointerPos.y * (static_cast<float>(height) / static_cast<float>(m_stageHeight)))));
}

#if LCE_PLATFORM_PC
void UIScene_AbstractContainerMenu::cancelMouseGesture()
{
    if (m_mouseOwnsQuickCraft)
        m_menu->clearQuickCraftPreview();
    m_mouseOwnsQuickCraft = false;
    m_mousePointerPending = false;
    m_mouseButton = -1;
    m_mouseCarried = ItemInstance::EMPTY;
    m_lastShiftStack = ItemInstance::EMPTY;
    m_lastClickSlot = -1;
    m_doubleClick = false;
    m_pickedUpOnDown = false;
}

void UIScene_AbstractContainerMenu::handleContainerPointerEvents()
{
    auto events = g_pInput->ConsumeContainerPointerEvents(m_playerId);
    auto* minecraft = Minecraft::GetInstance();
    auto player = minecraft->mLocalPlayers[m_playerId];
    if (m_ignoreInput || minecraft->mConnectionFailed[m_playerId] || player == NULL || player->mContainerMenu != m_menu
        || minecraft->mGameModes[m_playerId] == NULL)
    {
        cancelMouseGesture();
        return;
    }

    if (m_mouseButton >= 0
        && (!ItemInstance::matches(m_mouseCarried, player->mInventory->getCarried(), true)
            || (m_mouseOwnsQuickCraft
                && (!m_menu->m_uiQuickCraftActive || !canQuickCraft()
                    || !AbstractContainerMenu::isValidQuickcraftType(m_menu->m_uiQuickCraftMode, player)))))
        cancelMouseGesture();

    for (const auto& event : events)
        handleContainerPointerEvent(event);
}

void UIScene_AbstractContainerMenu::handleContainerPointerEvent(const C_4JInput::ContainerPointerEvent& event)
{
    using Event = C_4JInput::ContainerPointerEvent;
    if (event.phase == Event::Cancel)
    {
        cancelMouseGesture();
        return;
    }
    if (event.phase == Event::Move && !m_mouseOwnsQuickCraft)
        return;
    if (event.phase == Event::Up && m_mouseButton < 0)
        return;
    if (event.phase == Event::Up && event.button != m_mouseButton)
    {
        cancelMouseGesture();
        return;
    }

    if (!TouchToPanel(event.x, event.y, &m_mousePointerX, &m_mousePointerY))
    {
        cancelMouseGesture();
        return;
    }
    m_mousePointerPending = true;
    Slot* slot = onMouseTick(true);
    if (event.phase == Event::Move)
    {
        addQuickCraftSlot(slot);
        return;
    }

    auto player = Minecraft::GetInstance()->mLocalPlayers[m_playerId];
    const auto carried = player->mInventory->getCarried();
    const int index = slot == NULL ? -1 : slot->mIndex;
    if (event.phase == Event::Hotbar || event.phase == Event::Drop
        || event.phase == Event::SaveHotbar || event.phase == Event::LoadHotbar)
    {
        const int action = event.phase == Event::Drop ? EControllerActions_Drop : EControllerActions_MenuY;
        if (m_mouseButton < 0 && carried->isEmpty() && !player->isSpectator()
            && allowContainerAction(action))
            handleContainerShortcut(event, slot);
        return;
    }
    const bool quickMove = event.quickMove && !m_pointerOutsideMenu;
    if (event.phase == Event::Down)
    {
        if (m_mouseButton >= 0 || player->isSpectator())
            return;
        const int action = quickMove && event.mode < 2 ? EControllerActions_MenuY
                                     : (event.mode == 1 ? EControllerActions_MenuX : EControllerActions_MenuA);
        if (!allowContainerAction(action))
            return;
        if (event.mode == 2 && !AbstractContainerMenu::isValidQuickcraftType(2, player))
            return;

        m_doubleClick = event.mode == 0 && index >= 0 && index == m_lastClickSlot
                        && event.timestamp - m_lastClickTime < 250000000ULL;
        m_lastClickSlot = event.mode == 0 ? index : -1;
        m_lastClickTime = event.timestamp;
        m_menu->clearQuickCraftPreview();
        if (carried->isEmpty())
        {
            if (event.mode == 2)
            {
                if (slot != NULL)
                    slotClicked(index, 2, ClickType::eClickType_Clone);
            }
            else
            {
                if (quickMove && slot != NULL)
                {
                    if (m_doubleClick && !m_lastShiftStack->isEmpty()
                        && m_menu->canTakeItemForPickAll(ItemInstance::EMPTY, slot))
                    {
                        m_mouseButton = event.button;
                        return; // Finish the bulk shift-click on release.
                    }
                    m_lastShiftStack = slot->getItem()->copy();
                }
                else
                {
                    m_lastShiftStack = ItemInstance::EMPTY;
                }
                performContainerClick(m_playerId, event.mode, quickMove);
                if (m_doubleClick && !quickMove && !player->mInventory->getCarried()->isEmpty())
                {
                    m_mouseButton = event.button;
                    m_pickedUpOnDown = true;
                    m_mouseCarried = player->mInventory->getCarried()->copy();
                }
                gConsoleUIController.PlayUISFX(SoundEvents::UI_PRESS);
            }
            return;
        }

        m_mouseButton = event.button;
        m_mouseCarried = carried->copy();
        if (canQuickCraft() && (slot != NULL || m_pointerOutsideMenu))
        {
            m_mouseOwnsQuickCraft = true;
            m_menu->m_uiQuickCraftActive = true;
            m_menu->m_uiQuickCraftMode = event.mode;
            recalculateQuickCraftRemaining();
        }
        return;
    }

    if (!ItemInstance::matches(m_mouseCarried, carried, true))
    {
        cancelMouseGesture();
        return;
    }
    const bool distribute = m_mouseOwnsQuickCraft && !m_menu->m_uiQuickCraftSlots.empty();
    const bool collect = m_doubleClick && index >= 0 && index == m_lastClickSlot
                         && m_menu->canTakeItemForPickAll(ItemInstance::EMPTY, slot);
    const bool pickedUpOnDown = m_pickedUpOnDown;
    m_mouseButton = -1;
    m_mouseCarried = ItemInstance::EMPTY;
    m_mouseOwnsQuickCraft = false;
    m_doubleClick = false;
    m_pickedUpOnDown = false;
    if (distribute)
    {
        m_lastClickSlot = -1;
        commitQuickCraft();
    }
    else
    {
        m_menu->clearQuickCraftPreview();
        if (collect && quickMove && !m_lastShiftStack->isEmpty())
        {
            m_lastClickSlot = -1;
            for (Slot* source : m_menu->m_slots)
            {
                if (source->isActive() && source->mContainer == slot->mContainer && source->hasItem()
                    && source->mayPickup(player) && m_menu->canTakeItemForPickAll(m_lastShiftStack, source)
                    && AbstractContainerMenu::canItemQuickReplace(source, m_lastShiftStack, true))
                    slotClicked(source->mIndex, 0, ClickType::eClickType_QuickMove);
            }
            m_lastShiftStack = ItemInstance::EMPTY;
        }
        else if (collect && !quickMove)
        {
            m_lastClickSlot = -1;
            slotClicked(index, 0, ClickType::eClickType_PickupAll);
        }
        else if (event.mode != 2 && !pickedUpOnDown)
        {
            performContainerClick(m_playerId, event.mode, quickMove);
        }
    }
    gConsoleUIController.PlayUISFX(SoundEvents::UI_PRESS);
}

void UIScene_AbstractContainerMenu::handleContainerShortcut(const C_4JInput::ContainerPointerEvent& event, Slot* slot)
{
    if (slot == NULL)
        return;
    if (event.phase == C_4JInput::ContainerPointerEvent::Hotbar)
        slotClicked(slot->mIndex, event.button, ClickType::eClickType_Swap);
    else if (event.phase == C_4JInput::ContainerPointerEvent::Drop)
        slotClicked(slot->mIndex, event.button, ClickType::eClickType_Throw);
}

bool UIScene_AbstractContainerMenu::TouchToPanel(float touchX, float touchY, float* x, float* y)
{
    int originX = 0;
    int originY = 0;
    gConsoleUIController.GetViewportTouchOffset(m_layer->getViewport(), &originX, &originY);
    int renderWidth;
    int renderHeight;
    m_layer->getRenderDimensions(renderWidth, renderHeight);
    if (renderWidth <= 0 || renderHeight <= 0)
        return false;
    *x = (touchX - static_cast<float>(originX)) * static_cast<float>(m_stageWidth) / static_cast<float>(renderWidth);
    *y = (touchY - static_cast<float>(originY)) * static_cast<float>(m_stageHeight) / static_cast<float>(renderHeight);
    if (m_mainPanel.getFuiRenderNode() != NULL)
    {
        *x -= m_mainPanel.getXPos();
        *y -= m_mainPanel.getYPos();
    }
    return true;
}

void UIScene_AbstractContainerMenu::PlacePointerAtMouse()
{
    float touchX;
    float touchY;
    const bool mouseFree = g_pInput->GetMenuPointer(m_playerId, &touchX, &touchY);
    if (!mouseFree)
    {
        int originX = 0;
        int originY = 0;
        gConsoleUIController.GetViewportTouchOffset(m_layer->getViewport(), &originX, &originY);
        int renderWidth;
        int renderHeight;
        m_layer->getRenderDimensions(renderWidth, renderHeight);
        touchX = static_cast<float>(originX) + static_cast<float>(renderWidth) * 0.5f;
        touchY = static_cast<float>(originY) + static_cast<float>(renderHeight) * 0.5f;
    }

    float x;
    float y;
    if (!TouchToPanel(touchX, touchY, &x, &y))
        return;
    m_pointerPos.x = x < m_pointerMinX ? m_pointerMinX : (x > m_pointerMaxX ? m_pointerMaxX : x);
    m_pointerPos.y = y < m_pointerMinY ? m_pointerMinY : (y > m_pointerMaxY ? m_pointerMaxY : y);
    m_mousePointerActive = true;
    if (!mouseFree)
        g_pInput->PlaceMenuPointer(m_playerId, touchX, touchY);
}

void UIScene_AbstractContainerMenu::onMouseWheel(int)
{
}
#endif

void UIScene_AbstractContainerMenu::render(int width, int height, C4JRender::eViewportType viewport)
{
    m_slotDrawPending = true;
    m_updatePending = m_updatePending || m_menu->needsRendered();
    if (m_updatePending)
    {
        m_slotDrawCount = static_cast<int>(GetBaseSlotCount());
        unsigned int slotCount = static_cast<unsigned int>(m_menu->m_slots.size());
        for (unsigned int slot = 0; slot < slotCount; ++slot)
        {
            if (m_menu->getSlot(static_cast<int>(slot))->hasItem())
                ++m_slotDrawCount;
        }
    }
    UIScene::render(width, height, viewport);
    m_updatePending = false;
}

void UIScene_AbstractContainerMenu::customDraw(const char* name, fuiRect* rect)
{
    Minecraft* minecraft = Minecraft::GetInstance();
    if (minecraft->mLocalPlayers[m_playerId] == NULL || minecraft->mGameModes[m_playerId] == NULL)
        return;

    not_null_ptr<ItemInstance> item = ItemInstance::EMPTY;
    int slotId = -1;
    if (std::strcmp(name, "pointerIcon") == 0)
    {
        m_slotDrawPending = false;
        gRenderer->Clear(1);
        item = m_menu->GetQuickCraftItem(m_playerId, -1);
        if (!m_menu->HasQuickCraftPreview(-1))
            item = minecraft->mLocalPlayers[m_playerId]->mInventory->getCarried();
    }
    else
    {
        std::sscanf(name, "slot_%d", &slotId);
        if (slotId != -1)
        {
            int slotDrawCount = static_cast<int>(GetBaseSlotCount());
            unsigned int slotCount = static_cast<unsigned int>(m_menu->m_slots.size());
            for (unsigned int slot = 0; slot < slotCount; ++slot)
            {
                if (m_menu->getSlot(static_cast<int>(slot))->hasItem())
                    ++slotDrawCount;
            }

            Slot* slot = m_menu->getSlot(slotId);
            if (slot == NULL)
                return;
            item = m_menu->GetQuickCraftItem(m_playerId, slot->mIndex);
            if (!item->isEmpty())
            {
                GuiComponent highlight;
                highlight.fill(static_cast<int>(rect->xMin), static_cast<int>(rect->yMin),
                               static_cast<int>(rect->xMax), static_cast<int>(rect->yMax), 0x60ffffff);
                m_slotDrawPending = true;
            }
            else
            {
                m_slotDrawPending = true;
                item = slot->getItem();
            }
        }
    }

    if (!item->isEmpty())
    {
        float alpha = m_menu->isValidIngredient(item, slotId) ? 1.0f : 0.5f;
        bool foil = item->getItem()->isFoil(item);
        customDrawSlotControlFui(rect, m_playerId, item, alpha, foil, true, false);
    }
}

void UIScene_AbstractContainerMenu::handleInput(int, int action, bool repeat, bool pressed, bool released,
                                                bool& handled)
{
    if (m_ignoreInput)
        return;
    gConsoleUIController.AnimateKeyPress(m_playerId, action, repeat, pressed, released);
    if (pressed)
    {
#if LCE_PLATFORM_PC
        if (m_mouseButton >= 0)
            cancelMouseGesture();
#endif
        handled = handleKeyDown(m_playerId, action, repeat);
    }
}

bool UIScene_AbstractContainerMenu::doesSectionTreeHaveFocus(IUIScene_AbstractContainerMenu::ESceneSection)
{
    return false;
}

int UIScene_AbstractContainerMenu::getPad()
{
    return m_playerId;
}

UIControl* UIScene_AbstractContainerMenu::getSection(IUIScene_AbstractContainerMenu::ESceneSection)
{
    return NULL;
}

unsigned int UIScene_AbstractContainerMenu::GetBaseSlotCount()
{
    return 0;
}

void UIScene_AbstractContainerMenu::updateTooltips()
{
    UpdateTooltips();
}
