#include "inventory_equipment_runtime_check.hpp"
#include "game/item/Recipe.hpp"
#include "game/item/Recipes.hpp"
#include "game/ui/UIScene_CraftingMenu.hpp"
#include "game/world/block/Blocks.hpp"
#include "game/world/block/BlockId.hpp"
#include "game/world/block/PlanksBlock.hpp"

#include <set>

class CraftingSelectionAccess : public IUIScene_CraftingMenu
{
public:
    static void Select(IUIScene_CraftingMenu& menu, int column, int row)
    {
        menu.*&CraftingSelectionAccess::m_horizontalSlot = column;
        (menu.*&CraftingSelectionAccess::ResetRecipeVariant)(row);
        menu.UpdateSlotsAndHighlight();
    }

    static void Group(IUIScene_CraftingMenu& menu, int group)
    {
        menu.*&CraftingSelectionAccess::m_currentGroup = group;
        menu.*&CraftingSelectionAccess::m_recipePage = 0;
        menu.*&CraftingSelectionAccess::m_horizontalSlot = 0;
        menu.CheckRecipesAvailable();
        Select(menu, 0, 0);
        (menu.*&CraftingSelectionAccess::UpdateRecipeGroupText)();
        menu.UpdateHTab();
    }
    static int SelectedRecipe(IUIScene_CraftingMenu& menu)
    {
        const int column = menu.*&CraftingSelectionAccess::m_horizontalSlot;
        const int row = (menu.*&CraftingSelectionAccess::m_verticalSlots)[menu.*&CraftingSelectionAccess::m_verticalColumn];
        return menu.GetRecipeId(column, menu.GetRecipeCount(column) > 1 ? row : 0);
    }

    static int FamilyCount(IUIScene_CraftingMenu& menu)
    {
        return static_cast<int>((menu.*&CraftingSelectionAccess::m_recipeFamilies).size());
    }

    static int SelectedColumn(IUIScene_CraftingMenu& menu)
    {
        return menu.*&CraftingSelectionAccess::m_horizontalSlot;
    }
};

static void CaptureCraftingPage(UIScene_CraftingMenu& scene, const char* filename)
{
    const char* folder = std::getenv("LCE_CRAFTING_CAPTURE_DIR");
    if (!folder)
        return;
    const float background[] = {0.15f, 0.2f, 0.25f, 1.0f};
    for (int frame = 0; frame < 3; ++frame)
    {
        scene.tick();
        gFui->tick();
        gRenderer->StartFrame();
        gRenderer->SetClearColour(background);
        gRenderer->Clear(3);
        gConsoleUIController.render();
    }
    SaveUiImage(std::string(folder) + "/" + filename, true);
}
