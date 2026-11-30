#include "platform/pc/PcCreativeHotbars.hpp"

#include <memory>

#include "game/core/NbtIo.hpp"
#include "game/data/CompoundTag.hpp"
#include "game/item/ItemInstance.hpp"
#include "game/world/generation/MultiPlayerGameMode.hpp"

bool PcCreativeHotbars::save(int pad, int preset, Inventory& inventory)
{
    if (!Inventory::isHotbarSlot(preset))
        return false;

    CompoundTag tag;
    for (int i = 0; i < Inventory::HOTBAR_SIZE; ++i)
    {
        const auto item = inventory.getItem(i);
        if (!item->isEmpty())
            tag.put(std::to_wstring(i), item->save(new CompoundTag()));
    }
    const auto data = NbtIo::compress(&tag);
    const std::unique_ptr<unsigned char[]> bytes(data.data);
    return WritePcCreativeHotbar(pad, preset, bytes.get(), data.length);
}

bool PcCreativeHotbars::load(int pad, int preset, Hotbar& items)
{
    if (!Inventory::isHotbarSlot(preset))
        return false;

    std::vector<unsigned char> data;
    if (!ReadPcCreativeHotbar(pad, preset, data))
        return false;
    std::unique_ptr<CompoundTag> tag(NbtIo::readChecked({data.data(), static_cast<unsigned int>(data.size())}));
    if (!tag)
        return false;

    Hotbar loaded;
    for (int i = 0; i < Inventory::HOTBAR_SIZE; ++i)
    {
        loaded[i] = ItemInstance::EMPTY;
        const auto key = std::to_wstring(i);
        if (!tag->contains(key, Tag::TAG_COMPOUND))
            continue;
        not_null_ptr<ItemInstance> item(new ItemInstance(tag->getCompound(key)));
        if (item->isEmpty() || item->getCount() > item->getMaxStackSize())
            return false;
        loaded[i] = item;
    }
    items = std::move(loaded);
    return true;
}

void PcCreativeHotbars::setSlot(Inventory& inventory, MultiPlayerGameMode& mode, int index,
                                const not_null_ptr<ItemInstance>& item)
{
    if (mode.isCreative() && Inventory::isHotbarSlot(index))
    {
        inventory.setItem(index, item);
        mode.handleCreativeModeItemAdd(item, Inventory::INVENTORY_SIZE + index);
    }
}

bool PcCreativeHotbars::restore(int pad, int preset, Inventory& inventory, MultiPlayerGameMode& mode)
{
    Hotbar items;
    if (!mode.isCreative() || !load(pad, preset, items))
        return false;

    for (int i = 0; i < Inventory::HOTBAR_SIZE; ++i)
        setSlot(inventory, mode, i, items[i]);
    return true;
}
