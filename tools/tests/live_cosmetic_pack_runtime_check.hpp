#include "game/core/DLCPack.hpp"
#include "game/core/DLCSkinFile.hpp"

static int RunLiveCosmeticPackRegression()
{
    gApp.StartInstallDLCProcess(0);
    for (int attempt = 0; attempt < 5000 && !gApp.DLCInstallProcessCompleted(); ++attempt)
    {
        gStorage->Tick();
        PcPumpEvents();
        Sleep(1);
    }
    if (!gApp.DLCInstallProcessCompleted())
    {
        std::puts("FAIL: DLC mounting did not finish");
        return 1;
    }
    const unsigned int expectedPackIds[] = {0x4000002a, 0x4000002b, 0x4000002c};
    const wchar_t* const names[] = {L"LCE-Live-Cosmetics-42.pck", L"LCE-Live-Cosmetics-43.pck",
                                   L"LCE-Live-Cosmetics-44.pck"};
    for (int index = 0; index < 3; ++index)
    {
        DLCPack* pack = gApp.mDLCManager.getPack(names[index]);
        if (!pack || pack->GetPackId() != expectedPackIds[index] ||
            gApp.mDLCManager.getPackFromPackID(expectedPackIds[index]) != pack ||
            pack->getSkinCount() != (index == 2 ? 0 : 1) ||
            pack->getDLCItemsCount(DLCManager::eDLCType_Cape) != (index == 0 ? 0 : 1))
        {
            std::printf("FAIL: Live pack %d did not mount under its own ID with the expected assets\n", 42 + index);
            return 2;
        }
        if (index != 2)
        {
            auto* skin = static_cast<DLCSkinFile*>(pack->getSkinFile(0u));
            if (!skin || !skin->isFree() || !gApp.IsFileInMemoryTextures(skin->getPath()))
            {
                std::printf("FAIL: Live skin for account %d could not be selected\n", 42 + index);
                return 3;
            }
        }
    }
    std::puts("PASS: distinct selectable Live skin packs and cape-only pack mount from launcher output");
    return 0;
}
