#include "game/item/Recipe.hpp"
#include "game/item/ItemInstance.hpp"
#include "game/item/Item.hpp"
#include "game/item/Items.hpp"
#include "game/data/CompoundTag.hpp"
#include "game/core/DyeColor.hpp"
#include <functional>
#include <algorithm>

bool Recipe::Choice::matches(ItemInstance* item) const
{
    if (item == NULL || item->isEmpty() || Item::getId(item->getItem()) != id)
        return false;
    if (aux != -1 && aux != item->getAuxValue()
        && !(aux == 0 && item->isDamageableItem())
        && !(item->getItem() == Items::dye && DyeColor::matchesDyeIngredient(aux, item->getAuxValue())))
        return false;
    return tag == NULL || (item->getTag() != NULL && tag->equals(item->getTag()));
}

bool Recipe::Ingredient::matches(ItemInstance* item) const
{
    for (const Choice& choice : choices)
        if (choice.matches(item)) return true;
    return false;
}

Recipe::Ingredient Recipe::ingredientFor(ItemInstance* item, int slot) const
{
    Ingredient result;
    result.gridSlot = slot;
    if (item == NULL || item->isEmpty()) return result;
    int id = Item::getId(item->getItem()), aux = item->getAuxValue();
    for (const Alternative& alternative : mAlternatives)
        if (alternative.id == id && alternative.aux == aux)
        {
            result.choices = alternative.choices;
            return result;
        }
    result.choices.push_back(Choice(id, aux, item->getTag()));
    return result;
}

void Recipe::replaceIngredient(int id, int aux, const std::vector<Choice>& choices)
{
    for (auto& alternative : mAlternatives)
        if (alternative.id == id && alternative.aux == aux)
        {
            alternative.choices = choices;
            return;
        }
    mAlternatives.push_back({id, aux, choices});
}

Recipe::Allocation Recipe::allocate(const std::vector<Ingredient>& requirements,
                                    const std::vector<ItemInstance*>& items, bool onePerSlot)
{
    Allocation plan;
    plan.slots.assign(requirements.size(), -1);
    std::vector<std::vector<int> > owners(items.size());
    // Capacitated bipartite matching: displace an earlier broad requirement when
    // a later narrow requirement needs its slot. Counting each ingredient alone
    // or greedily consuming stacks both fail for overlapping alternatives.
    std::function<bool(int, std::vector<bool>&)> assign = [&](int unit, std::vector<bool>& visited) {
        for (unsigned int slot = 0; slot < items.size(); ++slot)
        {
            if (visited[slot] || !requirements[unit].matches(items[slot])) continue;
            visited[slot] = true;
            int capacity = onePerSlot ? 1 : items[slot]->getCount();
            if (static_cast<int>(owners[slot].size()) < capacity)
            {
                owners[slot].push_back(unit);
                plan.slots[unit] = slot;
                return true;
            }
            for (unsigned int occupant = 0; occupant < owners[slot].size(); ++occupant)
            {
                int displaced = owners[slot][occupant];
                if (assign(displaced, visited))
                {
                    owners[slot][occupant] = unit;
                    plan.slots[unit] = slot;
                    return true;
                }
            }
        }
        return false;
    };
    plan.complete = true;
    for (unsigned int unit = 0; unit < requirements.size(); ++unit)
    {
        std::vector<bool> visited(items.size(), false);
        if (!assign(unit, visited)) plan.complete = false;
    }
    for (unsigned int unit = 0; unit < requirements.size(); ++unit)
        if (plan.slots[unit] < 0) plan.missing |= 1 << requirements[unit].gridSlot;
    return plan;
}

bool Recipe::displayInSimpleCrafting()
{
    return mDisplayInSimpleCrafting;
}
