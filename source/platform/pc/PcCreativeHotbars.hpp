#ifndef PLATFORM_PC_PCCREATIVEHOTBARS_HPP
#define PLATFORM_PC_PCCREATIVEHOTBARS_HPP

#include <array>
#include <cstddef>
#include <vector>

#include "game/item/Inventory.hpp"

class MultiPlayerGameMode;

constexpr size_t PC_CREATIVE_HOTBAR_MAX_BYTES = 256 * 1024;
bool ReadPcCreativeHotbar(int pad, int preset, std::vector<unsigned char>& contents);
bool WritePcCreativeHotbar(int pad, int preset, const void* data, size_t size);

namespace PcCreativeHotbars
{
using Hotbar = std::array<not_null_ptr<ItemInstance>, Inventory::HOTBAR_SIZE>;

bool save(int pad, int preset, Inventory& inventory);
bool load(int pad, int preset, Hotbar& items);
void setSlot(Inventory& inventory, MultiPlayerGameMode& mode, int index, const not_null_ptr<ItemInstance>& item);
bool restore(int pad, int preset, Inventory& inventory, MultiPlayerGameMode& mode);
}

#endif
