#ifndef GAME_ITEM_LEGACYCRAFTINGLAYOUT_HPP
#define GAME_ITEM_LEGACYCRAFTINGLAYOUT_HPP

#include <algorithm>

// Evidence and provisional vertical positions: docs/crafting/ps4-1.95-layout.tsv.
// Kept separate from recipe registration and the packet's recipe ID.
namespace LegacyCraftingLayout
{
struct Entry { int recipe, item, aux, tab, family, vertical; };
inline const Entry* find(int recipe)
{
    static const Entry entries[] = {
#include "game/item/LegacyCraftingLayout.inc"
    };
    const auto* end = entries + sizeof(entries) / sizeof(entries[0]);
    const auto* entry = std::lower_bound(entries, end, recipe,
        [](const Entry& current, int id) { return current.recipe < id; });
    return entry != end && entry->recipe == recipe ? entry : nullptr;
}
}
#endif
