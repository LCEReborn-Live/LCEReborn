#include "game/ui/AbstractContainerMenu.hpp"
#include "game/ui/InventoryMenu.hpp"
#include "game/core/EntityType.hpp"
#include "game/item/Inventory.hpp"
#include "game/item/Item.hpp"
#include "game/item/ItemInstance.hpp"
#include "game/world/Level.hpp"
#include "game/server/ServerPlayer.hpp"
#include "game/world/generation/MultiplayerLocalPlayer.hpp"
#include "game/world/generation/Player.hpp"
#include "game/world/block/BlockEntity.hpp"
#include "game/core/CConsoleMinecraftApp.hpp"
#include "game/core/CMinecraftApp.hpp"
#include "game/core/Minecraft.hpp"
#include "game/core/Mth.hpp"
#include "game/minigame/MiniGameDef.hpp"

#include <algorithm>

AbstractContainerMenu::AbstractContainerMenu() : m_quickcraftCarried(ItemInstance::EMPTY)
{
    m_containerId = 0;
    m_transactionId = 0;
    m_quickcraftType = -1;
    m_quickcraftStatus = 0;
    m_needsRendered = false;
    clearQuickCraftPreview();
}

AbstractContainerMenu::~AbstractContainerMenu()
{
    unsigned int i;
    for (i = 0; i < m_slots.size(); ++i)
    {
        delete m_slots.at(i);
    }
}

Slot* AbstractContainerMenu::addSlot(Slot* slot)
{
    slot->mIndex = (int)m_slots.size();
    m_slots.push_back(slot);
    m_items.push_back(ItemInstance::EMPTY);
    return slot;
}

void AbstractContainerMenu::addSlotListener(net_minecraft_world_inventory::ContainerListener* listener)
{
    m_listeners.push_back(listener);
    ItemList* items = getItems();
    listener->refreshContainer(this, items);
    delete items;
    broadcastChanges();
}

void AbstractContainerMenu::removeSlotListener(net_minecraft_world_inventory::ContainerListener* listener)
{
    std::vector<net_minecraft_world_inventory::ContainerListener*>::iterator it = std::find(
        m_listeners.begin(), m_listeners.end(), listener);
    if (it != m_listeners.end())
        m_listeners.erase(it);
}

AbstractContainerMenu::ItemList* AbstractContainerMenu::getItems()
{
    ItemList* items = new ItemList();
    std::vector<Slot*>::iterator end = m_slots.end();
    for (std::vector<Slot*>::iterator it = m_slots.begin(); it != end; ++it)
        items->push_back((*it)->getItem());
    return items;
}

void AbstractContainerMenu::sendData(int id, int value)
{
    std::vector<net_minecraft_world_inventory::ContainerListener*>::iterator end = m_listeners.end();
    for (std::vector<net_minecraft_world_inventory::ContainerListener*>::iterator it = m_listeners.begin(); it != end;
         ++it)
        (*it)->setContainerData(this, id, value);
}

void AbstractContainerMenu::broadcastChanges()
{
    unsigned int i;
    for (i = 0; i < m_slots.size(); ++i)
    {
        not_null_ptr<ItemInstance> current = m_slots.at(i)->getItem();
        not_null_ptr<ItemInstance> stored = m_items.at(i);
        if (!ItemInstance::matches(stored, current, true))
        {
            stored = current->isEmpty() ? ItemInstance::EMPTY : current->copy();
            m_items[i] = stored;
            m_needsRendered = true;
            std::vector<net_minecraft_world_inventory::ContainerListener*>::iterator end = m_listeners.end();
            for (std::vector<net_minecraft_world_inventory::ContainerListener*>::iterator it = m_listeners.begin();
                 it != end; ++it)
                (*it)->slotChanged(this, (int)i, stored);
        }
    }
}

bool AbstractContainerMenu::needsRendered()
{
    bool changed = m_needsRendered;
    m_needsRendered = false;
    unsigned int i;
    for (i = 0; i < m_slots.size(); ++i)
    {
        not_null_ptr<ItemInstance> current = m_slots.at(i)->getItem();
        not_null_ptr<ItemInstance> stored = m_items.at(i);
        if (!ItemInstance::matches(stored, current, true))
        {
            stored = current->isEmpty() ? ItemInstance::EMPTY : current->copy();
            m_items[i] = stored;
            changed = true;
        }
    }
    return changed;
}
bool AbstractContainerMenu::clickMenuButton(boost::shared_ptr<Player>, int)
{
    return false;
}

Slot* AbstractContainerMenu::getSlotFor(boost::shared_ptr<Container> container, int index)
{
    std::vector<Slot*>::iterator end = m_slots.end();
    for (std::vector<Slot*>::iterator it = m_slots.begin(); it != end; ++it)
    {
        Slot* slot = *it;
        if (slot->isAt(container, index))
        {
            return slot;
        }
    }
    return NULL;
}

Slot* AbstractContainerMenu::getSlot(int index)
{
    if (index >= 0 && index < (int)m_slots.size())
        return m_slots.at(index);
    return NULL;
}

AbstractContainerMenu::ItemList AbstractContainerMenu::getAllItems(int start, int count)
{
    ItemList items;
    items.reserve(count);
    int i;
    for (i = start; i < start + count; ++i)
        items.push_back(m_slots.at(i)->getItem());
    return items;
}

AbstractContainerMenu::ItemList AbstractContainerMenu::takeAll(boost::shared_ptr<Player> player, int button, int start,
                                                               int count)
{
    ItemList items;
    items.reserve(count);
    int i;
    for (i = start; i < start + count; ++i)
        items.push_back(clicked(i, button, ClickType::eClickType_QuickMove, player));
    return items;
}

not_null_ptr<ItemInstance> AbstractContainerMenu::quickMoveStack(boost::shared_ptr<Player>, int index)
{
    Slot* slot = m_slots.at(index);
    if (slot != NULL)
        return slot->getItem();
    return ItemInstance::EMPTY;
}

int AbstractContainerMenu::getQuickcraftHeader(int flags)
{
    return flags & 3;
}

void AbstractContainerMenu::resetQuickCraft()
{
    m_quickcraftStatus = 0;
    m_quickcraftType = -1;
    m_quickcraftSlots.clear();
    m_quickcraftCarried = ItemInstance::EMPTY;
}
int AbstractContainerMenu::getQuickcraftType(int flags)
{
    return (flags >> 2) & 3;
}
bool AbstractContainerMenu::isValidQuickcraftType(int type, boost::shared_ptr<Player> player)
{
    if (type == 0 || type == 1)
        return true;
    if (type == 2 && player->mAbilities.mInstabuild)
        return true;
    return false;
}

bool AbstractContainerMenu::canItemQuickReplace(Slot* slot, not_null_ptr<ItemInstance> item, bool stacking)
{
    bool slotEmpty = slot == NULL || !slot->hasItem();
    if (slot != NULL && slot->hasItem() && !item->isEmpty() && item->sameItem(slot->getItem())
        && ItemInstance::tagMatches(slot->getItem(), item))
    {
        slotEmpty |= slot->getItem()->getCount() + (stacking ? 0 : item->getCount()) <= item->getMaxStackSize();
    }
    return slotEmpty;
}

bool AbstractContainerMenu::canDragTo(Slot*)
{
    return true;
}

bool AbstractContainerMenu::canQuickCraftInto(Slot* slot, not_null_ptr<ItemInstance> item)
{
    return slot != NULL && getSlot(slot->mIndex) == slot && slot->isActive() && !item->isEmpty()
           && canItemQuickReplace(slot, item, true) && slot->mayPlace(item) && canDragTo(slot);
}

int AbstractContainerMenu::getQuickCraftSlotCount(int targets, int mode, not_null_ptr<ItemInstance> item, Slot* slot)
{
    const int existing = slot->getItem()->getCount();
    const int limit = std::min(item->getMaxStackSize(), slot->getMaxStackSize(item));
    const int added = mode == 0 ? item->getCount() / targets : (mode == 1 ? 1 : limit);
    return std::max(existing, std::min(existing + added, limit));
}

bool AbstractContainerMenu::isValidQuickCraftClick(int index, int button, boost::shared_ptr<Player> player)
{
    const int stage = getQuickcraftHeader(button);
    const int mode = getQuickcraftType(button);
    const auto carried = player->mInventory->getCarried();
    if (button != getQuickcraftMask(stage, mode) || stage > 2 || carried->isEmpty() || player->isSpectator()
        || Minecraft::InMiniGame(eMiniGameId_Any, true)
        || !isValidQuickcraftType(mode, player) || (stage != 1 && index != -999))
        return false;
    if (stage == 0)
        return m_quickcraftStatus == 0;
    if (m_quickcraftStatus != 1 || mode != m_quickcraftType
        || !ItemInstance::matches(m_quickcraftCarried, carried, true))
        return false;
    if (stage == 1)
    {
        Slot* slot = getSlot(index);
        return canQuickCraftInto(slot, carried)
               && (mode == 2 || static_cast<int>(m_quickcraftSlots.size()) < carried->getCount()
                   || m_quickcraftSlots.find(slot) != m_quickcraftSlots.end());
    }
    return std::all_of(m_quickcraftSlots.begin(), m_quickcraftSlots.end(),
                       [&](Slot* slot) { return canQuickCraftInto(slot, carried); });
}

not_null_ptr<ItemInstance> AbstractContainerMenu::clickQuickCraft(int index, int button, boost::shared_ptr<Player> player)
{
    if (!isValidQuickCraftClick(index, button, player))
    {
        resetQuickCraft();
        return ItemInstance::EMPTY;
    }
    const int stage = getQuickcraftHeader(button);
    const int mode = getQuickcraftType(button);
    auto inventory = player->mInventory;
    const auto carried = inventory->getCarried();
    if (stage == 0)
    {
        m_quickcraftType = mode;
        m_quickcraftStatus = 1;
        m_quickcraftCarried = carried->copy();
        return ItemInstance::EMPTY;
    }
    const int targets = static_cast<int>(m_quickcraftSlots.size());
    if (stage == 1)
    {
        m_quickcraftSlots.insert(getSlot(index));
        return ItemInstance::EMPTY;
    }

    if (targets == 1)
    {
        Slot* slot = *m_quickcraftSlots.begin();
        resetQuickCraft();
        return clicked(slot->mIndex, mode, ClickType::eClickType_Pickup, player);
    }

    int remaining = carried->getCount();
    for (Slot* slot : m_quickcraftSlots)
    {
        const int existing = slot->getItem()->getCount();
        const int count = getQuickCraftSlotCount(targets, mode, carried, slot);
        if (count > existing)
        {
            auto placed = carried->copy();
            placed->setCount(count);
            slot->set(placed);
            remaining -= count - existing;
        }
    }
    if (remaining <= 0)
        inventory->setCarried(ItemInstance::EMPTY);
    else if (remaining != carried->getCount())
    {
        auto rest = carried->copy();
        rest->setCount(remaining);
        inventory->setCarried(rest);
    }
    resetQuickCraft();
    return ItemInstance::EMPTY;
}

not_null_ptr<ItemInstance> AbstractContainerMenu::clicked(int index, int button, ClickType::eClickType type,
                                                          boost::shared_ptr<Player> player)
{
    if (player->isSpectator())
        return ItemInstance::EMPTY;
    if (type == ClickType::eClickType_QuickCraft)
        return clickQuickCraft(index, button, player);

    if (m_quickcraftStatus != 0)
        resetQuickCraft();
    if (index != -999 && (getSlot(index) == NULL || !getSlot(index)->isActive()))
        return ItemInstance::EMPTY;
    if (index == -999 && type != ClickType::eClickType_Pickup)
        return ItemInstance::EMPTY;

    not_null_ptr<ItemInstance> result = ItemInstance::EMPTY;
    boost::shared_ptr<Inventory> inventory = player->mInventory;
    if ((type == ClickType::eClickType_Pickup || type == ClickType::eClickType_QuickMove)
             && (button == 0 || button == 1))
    {
        if (index == -999)
        {
            if (!inventory->getCarried()->isEmpty())
            {
                if (button == 0)
                {
                    player->drop(inventory->getCarried(), true);
                    inventory->setCarried(ItemInstance::EMPTY);
                }
                if (button == 1)
                {
                    player->drop(inventory->getCarried()->split(1), true);
                }
            }
        }
        else if (type == ClickType::eClickType_QuickMove)
        {
            if (index < 0)
                return ItemInstance::EMPTY;
            Slot* slot = m_slots.at(index);
            if (slot == NULL || !slot->mayPickup(player))
                return ItemInstance::EMPTY;
            // A repeat may consume one ingredient per craft. Bound the loop even
            // if a specialized menu regenerates its result without consuming one.
            for (int attempts = 0; attempts < 9 * 64; ++attempts)
            {
                const auto moved = quickMoveStack(player, index);
                if (moved->isEmpty())
                    break;
                result = moved->copy();
                if (!doQuickMoveLoop() || !slot->getItem()->sameItem(moved)
                    || !ItemInstance::tagMatches(slot->getItem(), moved))
                    break;
            }
        }
        else
        {
            if (index < 0)
                return ItemInstance::EMPTY;
            Slot* slot = m_slots.at(index);
            if (slot != NULL)
            {
                not_null_ptr<ItemInstance> slotItem = slot->getItem();
                not_null_ptr<ItemInstance> carried = inventory->getCarried();
                if (!slotItem->isEmpty())
                    result = slotItem->copy();
                if (!slotItem->isEmpty())
                {
                    bool combining = false;
                    if (button == 1 && mayCombine(slot, carried))
                        combining = true;
                    if (combining)
                    {
                        not_null_ptr<ItemInstance> combined = slot->combine(carried);
                        if (!combined->isEmpty())
                        {
                            slot->set(combined);
                            combined->onCraftedBy(player->mLevel,
                                                  boost::static_pointer_cast<Player>(player->shared_from_this()), 1);
                            if (!player->mAbilities.mInstabuild)
                                carried->split(1);
                        }
                    }
                    else if (slot->mayPickup(player))
                    {
                        if (!carried->isEmpty())
                        {
                            if (!slot->mayPlace(carried))
                            {
                                if (slotItem->sameItem(carried) && carried->getMaxStackSize() > 1
                                    && ItemInstance::tagMatches(slotItem, carried))
                                {
                                    int taken = slotItem->getCount();
                                    if (taken + carried->getCount() <= carried->getMaxStackSize())
                                    {
                                        carried->grow(taken);
                                        slotItem = slot->remove(taken);
                                        if (slotItem->isEmpty())
                                            slot->set(ItemInstance::EMPTY);
                                        slot->onTake(player, inventory->getCarried());
                                    }
                                }
                            }
                            else if (slotItem->getItem() == carried->getItem()
                                     && slotItem->getAuxValue() == carried->getAuxValue()
                                     && ItemInstance::tagMatches(slotItem, carried))
                            {
                                int amount = button == 0 ? carried->getCount() : 1;
                                if (slot->getMaxStackSize(carried) - slotItem->getCount() < amount)
                                    amount = slot->getMaxStackSize(carried) - slotItem->getCount();
                                if (carried->getMaxStackSize() - slotItem->getCount() < amount)
                                    amount = carried->getMaxStackSize() - slotItem->getCount();
                                if (amount > 0)
                                {
                                    carried->shrink(amount);
                                    slotItem->grow(amount);
                                }
                            }
                            else if (carried->getCount() <= slot->getMaxStackSize(carried))
                            {
                                slot->set(carried);
                                inventory->setCarried(slotItem);
                            }
                        }
                        else if (!slotItem->isEmpty())
                        {
                            int amount = button == 0 ? slotItem->getCount() : (slotItem->getCount() + 1) / 2;
                            inventory->setCarried(slot->remove(amount));
                            if (slotItem->isEmpty())
                                slot->set(ItemInstance::EMPTY);
                            slot->onTake(player, inventory->getCarried());
                        }
                        else
                        {
                            slot->set(ItemInstance::EMPTY);
                            inventory->setCarried(ItemInstance::EMPTY);
                        }
                    }
                }
                else if (!carried->isEmpty() && slot->mayPlace(carried))
                {
                    int amount = button == 0 ? carried->getCount() : 1;
                    if (slot->getMaxStackSize(carried) < amount)
                        amount = slot->getMaxStackSize(carried);
                    amount = std::min(amount, carried->getMaxStackSize());
                    if (amount > 0)
                        slot->set(carried->split(amount));
                }
                slot->setChanged();
            }
        }
    }
    else if (type == ClickType::eClickType_Swap
             && (Inventory::isHotbarSlot(button) || button == Inventory::OFFHAND_SLOT))
    {
        Slot* slot = m_slots.at(index);
        if (slot->isAt(inventory, button))
            return ItemInstance::EMPTY;
        not_null_ptr<ItemInstance> hotbarItem = inventory->getItem(button);
        not_null_ptr<ItemInstance> slotItem = slot->getItem();
        if (button == Inventory::OFFHAND_SLOT)
        {
            Slot* offhand = player->mInventoryMenu == NULL ? NULL : player->mInventoryMenu->getSlotFor(inventory, button);
            if (offhand == NULL || !offhand->isActive() || (!slotItem->isEmpty() && !offhand->mayPlace(slotItem)))
                return ItemInstance::EMPTY;
        }
        if (!hotbarItem->isEmpty() || !slotItem->isEmpty())
        {
            if (hotbarItem->isEmpty())
            {
                if (slot->mayPickup(player))
                {
                    inventory->setItem(button, slotItem);
                    slot->onSwapCraft(slotItem->getCount());
                    slot->set(ItemInstance::EMPTY);
                    slot->onTake(player, slotItem);
                }
            }
            else if (slotItem->isEmpty())
            {
                if (slot->mayPlace(hotbarItem))
                {
                    int limit = std::min(slot->getMaxStackSize(hotbarItem), hotbarItem->getMaxStackSize());
                    if (hotbarItem->getCount() > limit)
                    {
                        slot->set(hotbarItem->split(limit));
                    }
                    else
                    {
                        slot->set(hotbarItem);
                        inventory->setItem(button, ItemInstance::EMPTY);
                    }
                }
            }
            else if (slot->mayPickup(player) && slot->mayPlace(hotbarItem))
            {
                int limit = std::min(slot->getMaxStackSize(hotbarItem), hotbarItem->getMaxStackSize());
                if (hotbarItem->getCount() > limit)
                {
                    slot->set(hotbarItem->split(limit));
                    slot->onTake(player, slotItem);
                    if (!inventory->add(slotItem))
                        player->drop(slotItem, true);
                }
                else
                {
                    slot->set(hotbarItem);
                    inventory->setItem(button, slotItem);
                    slot->onTake(player, slotItem);
                }
            }
        }
    }
    else if (type == ClickType::eClickType_Clone && button == 2 && isValidQuickcraftType(2, player)
             && inventory->getCarried()->isEmpty() && index >= 0)
    {
        Slot* slot = m_slots.at(index);
        if (slot != NULL && slot->hasItem())
        {
            not_null_ptr<ItemInstance> cloned = slot->getItem()->copy();
            cloned->setCount(cloned->getMaxStackSize());
            inventory->setCarried(cloned);
        }
    }
    else if (type == ClickType::eClickType_Throw && (button == 0 || button == 1)
             && inventory->getCarried()->isEmpty() && index >= 0)
    {
        Slot* slot = m_slots.at(index);
        if (slot != NULL && slot->hasItem() && slot->mayPickup(player))
        {
            not_null_ptr<ItemInstance> thrown = slot->remove(button == 0 ? 1 : slot->getItem()->getCount());
            if (!thrown->isEmpty())
            {
                slot->onTake(player, thrown);
                player->drop(thrown, true);
            }
        }
    }
    else if (type == ClickType::eClickType_PickupAll && (button == 0 || button == 1) && index >= 0)
    {
        Slot* slot = m_slots.at(index);
        not_null_ptr<ItemInstance> carried = inventory->getCarried();
        if (!carried->isEmpty() && (slot == NULL || !slot->hasItem() || !slot->mayPickup(player)))
        {
            int start = button == 0 ? 0 : (int)m_slots.size() - 1;
            int step = button == 0 ? 1 : -1;
            int pass;
            for (pass = 0; pass < 2; ++pass)
            {
                int at;
                for (at = start;
                     at >= 0 && at < (int)m_slots.size() && carried->getCount() < carried->getMaxStackSize();
                     at += step)
                {
                    Slot* source = m_slots.at(at);
                    if (source->isActive() && source->hasItem() && canItemQuickReplace(source, carried, true)
                        && source->mayPickup(player) && canTakeItemForPickAll(carried, source))
                    {
                        not_null_ptr<ItemInstance> sourceItem = source->getItem();
                        if (pass != 0 || sourceItem->getCount() != sourceItem->getMaxStackSize())
                        {
                            int amount = carried->getMaxStackSize() - carried->getCount();
                            if (sourceItem->getCount() < amount)
                                amount = sourceItem->getCount();
                            not_null_ptr<ItemInstance> taken = source->remove(amount);
                            if (!taken->isEmpty())
                            {
                                carried->grow(taken->getCount());
                                source->onTake(player, taken);
                            }
                        }
                    }
                }
            }
        }
        broadcastChanges();
    }

    return result;
}

bool AbstractContainerMenu::mayCombine(Slot*, not_null_ptr<ItemInstance>)
{
    return false;
}
bool AbstractContainerMenu::canTakeItemForPickAll(not_null_ptr<ItemInstance>, Slot*)
{
    return true;
}

void AbstractContainerMenu::clearContainer(boost::shared_ptr<Player> player, Level* level,
                                           boost::shared_ptr<Container> container)
{
    boost::shared_ptr<ServerPlayer> serverPlayer;
    if (eTYPE_DERIVED_FROM(EntityType::SERVER_PLAYER, player->GetType()))
        serverPlayer = boost::static_pointer_cast<ServerPlayer>(player);
    if (!player->isAlive()
        || (eTYPE_DERIVED_FROM(EntityType::SERVER_PLAYER, player->GetType()) && serverPlayer->hasDisconnected()))
    {
        unsigned int i;
        for (i = 0; i < container->getContainerSize(); ++i)
        {
            not_null_ptr<ItemInstance> item = container->removeItemNoUpdate(i);
            if (!item->isEmpty())
                player->drop(item, false);
        }
    }
    else
    {
        unsigned int i;
        for (i = 0; i < container->getContainerSize(); ++i)
        {
            not_null_ptr<ItemInstance> item = container->removeItemNoUpdate(i);
            if (!item->isEmpty())
                player->mInventory->placeItemBackInInventory(level, item);
        }
    }
}

void AbstractContainerMenu::removed(boost::shared_ptr<Player> player)
{
    resetQuickCraft();
    clearQuickCraftPreview();
    boost::shared_ptr<Inventory> inventory = player->mInventory;
    if (!inventory->getCarried()->isEmpty())
    {
        player->drop(inventory->getCarried(), false);
        inventory->setCarried(ItemInstance::EMPTY);
    }
}
void AbstractContainerMenu::slotsChanged()
{
    broadcastChanges();
}

void AbstractContainerMenu::setItem(unsigned int index, not_null_ptr<ItemInstance> item)
{
    getSlot(index)->set(item);
}

void AbstractContainerMenu::setAll(NonNullList<not_null_ptr<ItemInstance> > items)
{
    unsigned int i;
    for (i = 0; i < items.size() && i < m_slots.size(); ++i)
        getSlot(i)->set(items[i]);
}

void AbstractContainerMenu::setData(int, int)
{
}
int AbstractContainerMenu::backup(boost::shared_ptr<Inventory>)
{
    return ++m_transactionId;
}
bool AbstractContainerMenu::isSynched(boost::shared_ptr<Player> player)
{
    return m_synched.find(player) == m_synched.end();
}
void AbstractContainerMenu::setSynched(boost::shared_ptr<Player> player, bool value)
{
    if (value)
    {
        PlayerSet::iterator it = m_synched.find(player);
        if (it != m_synched.end())
            m_synched.erase(it);
    }
    else
    {
        m_synched.insert(player);
    }
}
bool AbstractContainerMenu::stackAsdAsd(not_null_ptr<ItemInstance> first, not_null_ptr<ItemInstance> second)
{
    return first->sameItem(second) && ItemInstance::tagMatches(first, second);
}

bool AbstractContainerMenu::moveItemStackTo(not_null_ptr<ItemInstance> item, int start, int end, bool reverse,
                                            bool mergeStacks, bool fillEmpty)
{
    bool moved = false;
    if (mergeStacks && item->isStackable())
    {
        int i = reverse ? end - 1 : start;
        while (item->getCount() > 0 && (!reverse && i < end || reverse && i >= start))
        {
            Slot* slot = m_slots.at(i);
            not_null_ptr<ItemInstance> slotItem = slot->getItem();
            if (slot->isActive() && slot->mayPlace(item) && !slotItem->isEmpty() && stackAsdAsd(item, slotItem))
            {
                int limit = slot->getMaxStackSize(item);
                if (item->getMaxStackSize() < limit)
                    limit = item->getMaxStackSize();
                int total = slotItem->getCount() + item->getCount();
                if (total <= limit)
                {
                    item->setCount(0);
                    slotItem->setCount(total);
                    slot->setChanged();
                    moved = true;
                }
                else if (slotItem->getCount() < limit)
                {
                    item->shrink(limit - slotItem->getCount());
                    slotItem->setCount(limit);
                    slot->setChanged();
                    moved = true;
                }
            }
            if (reverse)
                --i;
            else
                ++i;
        }
    }
    if ((fillEmpty || moved) && item->getCount() > 0)
    {
        int i = reverse ? end - 1 : start;
        while (!reverse && i < end || reverse && i >= start)
        {
            Slot* slot = m_slots.at(i);
            not_null_ptr<ItemInstance> slotItem = slot->getItem();
            if (slot->isActive() && slotItem->isEmpty() && slot->mayPlace(item))
            {
                not_null_ptr<ItemInstance> placed = item->copy();
                int limit = std::min(slot->getMaxStackSize(placed), placed->getMaxStackSize());
                if (limit < placed->getCount())
                {
                    placed->setCount(limit);
                    item->shrink(limit);
                }
                else
                {
                    item->setCount(0);
                }
                slot->set(placed);
                slot->setChanged();
                moved = true;
                break;
            }
            if (reverse)
                --i;
            else
                ++i;
        }
    }
    return moved;
}

bool AbstractContainerMenu::moveWholeResultTo(not_null_ptr<ItemInstance> item, int start, int end)
{
    // Use the same reverse order and the same first empty destination as
    // moveItemStackTo, without consuming part of a recipe's output.
    int mergeSpace = 0;
    int firstEmpty = 0;
    for (int index = end - 1; index >= start; --index)
    {
        Slot* slot = getSlot(index);
        if (slot == NULL || !slot->isActive() || !slot->mayPlace(item))
            continue;
        const auto target = slot->getItem();
        const int limit = std::min(slot->getMaxStackSize(item), item->getMaxStackSize());
        if (target->isEmpty() && firstEmpty == 0)
            firstEmpty = limit;
        else if (!target->isEmpty() && item->isStackable() && stackAsdAsd(item, target))
            mergeSpace += std::max(0, limit - target->getCount());
    }
    return mergeSpace + firstEmpty >= item->getCount()
           && moveItemStackTo(item, start, end, true, true, true);
}

bool AbstractContainerMenu::isOverrideResultClick(int, int)
{
    return false;
}
int AbstractContainerMenu::getQuickcraftMask(int header, int type)
{
    return (header & 3) | ((type & 3) << 2);
}

int AbstractContainerMenu::getRedstoneSignalFromContainer(boost::shared_ptr<Container> container)
{
    if (container.get() == NULL)
        return 0;
    int filled = 0;
    float fill = 0.0f;
    unsigned int i;
    for (i = 0; i < container->getContainerSize(); ++i)
    {
        not_null_ptr<ItemInstance> item = container->getItem(i);
        if (!item->isEmpty())
        {
            int limit = container->getMaxStackSize();
            if (item->getMaxStackSize() < limit)
                fill += (float)item->getCount() / (float)item->getMaxStackSize();
            else
                fill += (float)item->getCount() / (float)limit;
            ++filled;
        }
    }
    fill = fill / (float)container->getContainerSize();
    return Mth::floor(fill * 14.0f) + (filled > 0 ? 1 : 0);
}

int AbstractContainerMenu::getRedstoneSignalFromBlockEntity(boost::shared_ptr<BlockEntity> entity)
{
    if (eTYPE_DERIVED_FROM(BlockEntityType::CONTAINER, entity->GetType()))
        return getRedstoneSignalFromContainer(boost::dynamic_pointer_cast<Container>(entity));
    return 0;
}
bool AbstractContainerMenu::isValidIngredient(not_null_ptr<ItemInstance>, int)
{
    return true;
}
void AbstractContainerMenu::clearQuickCraftPreview()
{
    m_uiQuickCraftActive = false;
    m_uiQuickCraftMode = 0;
    m_uiQuickCraftRemaining = 0;
    m_uiQuickCraftSlots.clear();
}

bool AbstractContainerMenu::HasQuickCraftPreview(int slotIndex)
{
    return m_uiQuickCraftActive && m_uiQuickCraftSlots.size() > 1
           && (slotIndex == -1 || m_uiQuickCraftSlots.find(getSlot(slotIndex)) != m_uiQuickCraftSlots.end());
}

not_null_ptr<ItemInstance> AbstractContainerMenu::GetQuickCraftItem(int playerIndex, int slotIndex)
{
    if (!HasQuickCraftPreview(slotIndex))
        return ItemInstance::EMPTY;
    auto player = Minecraft::GetInstance()->mLocalPlayers[playerIndex];
    if (player == NULL)
        return ItemInstance::EMPTY;
    const auto carried = player->mInventory->getCarried();
    if (carried->isEmpty())
        return ItemInstance::EMPTY;

    if (slotIndex == -1)
    {
        if (m_uiQuickCraftRemaining <= 0)
            return ItemInstance::EMPTY;
        auto preview = carried->copy();
        preview->setCount(m_uiQuickCraftRemaining);
        preview->mUnknown = 1;
        return preview;
    }
    Slot* slot = getSlot(slotIndex);
    if (!canQuickCraftInto(slot, carried))
        return ItemInstance::EMPTY;
    auto preview = carried->copy();
    preview->setCount(getQuickCraftSlotCount(static_cast<int>(m_uiQuickCraftSlots.size()),
                                             m_uiQuickCraftMode, carried, slot));
    return preview;
}
bool AbstractContainerMenu::IsSmallInventory()
{
    bool small = false;
    if (gApp.GetGameHostOption(eGameHostOption_MiniGame)
        && Minecraft::GetInstance()->GetMiniGame()->IsSmallInventoryEnabled())
    {
        small = true;
    }
    return small;
}
bool AbstractContainerMenu::matches(AbstractContainerMenu* first, AbstractContainerMenu* second)
{
    if (first == NULL || second == NULL)
        return false;
    if (first->m_slots.size() != second->m_slots.size())
        return false;
    for (unsigned int index = 0; index < first->m_slots.size(); ++index)
    {
        not_null_ptr<ItemInstance> firstItem = first->m_slots.at(index)->getItem();
        not_null_ptr<ItemInstance> secondItem = second->m_slots.at(index)->getItem();
        if (!ItemInstance::matches(firstItem, secondItem, true))
        {
            return false;
        }
    }
    return true;
}
