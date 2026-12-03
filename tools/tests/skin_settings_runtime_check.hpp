#pragma once

#include <cstdio>
#include <filesystem>

#include "game/core/DLCPack.hpp"
#include "game/core/DLCSkinFile.hpp"
#include "game/ui/UIScene_SettingsListMenu.hpp"
#include "game/ui/UIScene_SkinSelectMenu.hpp"
#include "platform/pc/PcPaths.hpp"
#include "vendor/SKIN_BOX.hpp"

static int PollSkinSettingsRegression()
{
    static int frame = 0;
    static int phase = 0;
    static int openedAt = 0;
    ++frame;
    if (frame == 1)
        std::setvbuf(stdout, nullptr, _IONBF, 0);
    if (frame > 1000)
        return 90 + phase;

    if (phase == 0 && frame >= 20)
    {
        gApp.StartInstallDLCProcess(0);
        phase = 1;
    }
    if (phase == 1 && gApp.DLCInstallProcessCompleted())
    {
        GameSettings::SetPlayerSkin(0, 31u, true);
        GameSettings::SetPlayerFavoriteSkin(0, 0, 31u);
        GameSettings::SetPlayerFavoriteSkin(0, 1, 3u);
        GameSettings::SetPlayerFavoriteSkinsPos(0, 1);
        GameSettings::SetPlayerFavoriteSkin(0, 1, 0xffffffffu);
        if (!gConsoleUIController.NavigateToScene(0, EUIScene_SkinSelectMenu, nullptr,
                                                 EUILayer_Scene, EUIGroup_PlayerDefault))
            return 1;
        openedAt = frame;
        phase = 2;
    }
    if (phase == 2 && frame - openedAt > 6)
    {
        auto* scene = dynamic_cast<UIScene_SkinSelectMenu*>(gConsoleUIController.FindScene(EUIScene_SkinSelectMenu));
        if (!scene || GameSettings::GetPlayerSkinId(0) != 0
            || GameSettings::GetPlayerFavoriteSkinsCount(0) != 0
            || GameSettings::GetPlayerFavoriteSkinsPos(0) != 0)
            return 2;
        bool handled = false;
        scene->handleInput(0, EControllerActions_MenuCancel, false, true, false, handled);
        phase = 3;
    }
    if (phase == 3 && !gConsoleUIController.FindScene(EUIScene_SkinSelectMenu))
    {
        auto* pack = new DLCPack(L"Nested skin regression");
        pack->SetPackId(0xf816);
        auto* first = new DLCPack(L"First");
        auto* second = new DLCPack(L"Second");
        pack->addChildPack(first);
        pack->addChildPack(second);
        auto* topSkin = pack->addFile(DLCManager::eDLCType_Skin, L"dlcskin00981201.png");
        auto* firstSkin = first->addFile(DLCManager::eDLCType_Skin, L"dlcskin00981202.png");
        auto* secondSkin = static_cast<DLCSkinFile*>(second->addFile(DLCManager::eDLCType_Skin, L"dlcskin00981203.png"));
        secondSkin->addParameter(DLCManager::eDLCParameterType_Box, L"UNKNOWNBOX 0 0 0 2 2 2 0 0 0 0");
        secondSkin->addParameter(DLCManager::eDLCParameterType_Box, L"HEAD -1.5 0 0 2 2 2 24 0");
        secondSkin->addParameter(DLCManager::eDLCParameterType_Offset, L"HEAD Y -0.5");
        secondSkin->addParameter(DLCManager::eDLCParameterType_XMLVersion, L"3");
        const auto* boxes = secondSkin->getAdditionalBoxes();
        const auto adjustments = secondSkin->getSkinAdjustments();
        if (boxes->size() != 1 || boxes->front()->x != -1.5f || boxes->front()->width != 2
            || boxes->front()->xTexOffs != 24 || boxes->front()->delta != 0.0f
            || adjustments.mHeadY != -0.5f || adjustments.mXMLVersion != 3)
            return 11;

        static SKIN_BOX unknownBox{};
        static std::vector<SKIN_BOX*> invalidBoxes{&unknownBox};
        const unsigned int invalidSkinId = CMinecraftApp::getSkinIdFromPath(L"dlcskin00981204.png");
        if (!gApp.SetAdditionalSkinBoxes(invalidSkinId, &invalidBoxes, secondSkin->getSkinAdjustments())->empty())
            return 12;
        bool found = false;
        if (pack->getSkinCount() != 3 || pack->getSkinFile(0) != topSkin || pack->getSkinFile(1) != firstSkin
            || pack->getSkinFile(2) != secondSkin || pack->getSkinFile(3u)
            || pack->getSkinIndexAt(secondSkin->getPath(), found) != 2 || !found)
            return 3;
        gApp.mDLCManager.addPack(pack);
        GameSettings::SetPlayerSkin(0, secondSkin->getPath());
        if (!gConsoleUIController.NavigateToScene(0, EUIScene_SkinSelectMenu, nullptr,
                                                 EUILayer_Scene, EUIGroup_PlayerDefault))
            return 4;
        openedAt = frame;
        phase = 4;
    }
    if (phase == 4 && frame - openedAt > 6)
    {
        auto* scene = dynamic_cast<UIScene_SkinSelectMenu*>(gConsoleUIController.FindScene(EUIScene_SkinSelectMenu));
        if (!scene || GameSettings::GetPlayerSkinName(0) != L"dlcskin00981203.png")
            return 5;
        scene->InputActionOK(0);
        if (GameSettings::GetPlayerSkinName(0) != L"dlcskin00981203.png")
            return 6;
        bool handled = false;
        scene->handleInput(0, EControllerActions_MenuCancel, false, true, false, handled);
        phase = 5;
    }
    if (phase == 5 && !gConsoleUIController.FindScene(EUIScene_SkinSelectMenu))
    {
        if (!gConsoleUIController.NavigateToScene(0, EUIScene_SettingsListMenu,
                new UIScene_SettingsListMenu::InitData{1}, EUILayer_Scene, EUIGroup_PlayerDefault))
            return 7;
        openedAt = frame;
        phase = 6;
    }
    if (phase == 6 && frame - openedAt > 6)
    {
        auto* scene = dynamic_cast<UIScene_SettingsListMenu*>(gConsoleUIController.FindScene(EUIScene_SettingsListMenu));
        if (!scene)
            return 8;
        auto* storage = static_cast<CStorage*>(gStorage);
        storage->FinishSettingsWrites();
        scene->handleSliderElementMove(0, 10, 61);
        bool handled = false;
        scene->handleInput(0, EControllerActions_MenuCancel, false, true, false, handled);
        if (!handled || !storage->IsOptionsWriteInProgressOrPending(0))
            return 9;
        storage->CheckForProfileUpdatesRequired();
        GameSettings::SetGameSettings(0, eGameSetting_MusicVolume, 23);
        GameSettings::CheckGameSettingsChanged(true, 0);
        storage->FinishSettingsWrites();

        const auto path = std::filesystem::path(PcSaveRoot()) / "options" / (storage->GetOptionsFilename(0) + ".dat");
        auto backup = path;
        backup += ".bak";
        std::error_code error;
        std::filesystem::rename(path, backup, error);
        if (error)
            return 10;
        GameSettings::SetGameSettings(0, eGameSetting_MusicVolume, 99);
        GameSettings::ClearGameSettingsChangedFlag(0);
        storage->ReadFromProfile(0, 0);
        phase = 7;
    }
    if (phase == 7 && GameSettings::GetGameSettings(0, eGameSetting_MusicVolume) == 23)
    {
        std::puts("PASS: skin menus render with old favorites and nested DLC; the latest settings reload from disk");
        return 0;
    }
    return -1;
}

static int PollSkinSettingsRestartRegression()
{
    static int frame = 0;
    if (GameSettings::GetGameSettings(0, eGameSetting_MusicVolume) == 23)
    {
        std::puts("PASS: a fresh game process restores the saved volume");
        return 0;
    }
    return ++frame < 1000 ? -1 : 1;
}

static int PollReportedSkinRegression()
{
    static int frame = 0;
    static int openedAt = 0;
    ++frame;
    if (frame == 20)
        gApp.StartInstallDLCProcess(0);
    if (frame >= 20 && openedAt == 0 && gApp.DLCInstallProcessCompleted())
    {
        const std::wstring skinPath = L"dlcskin00006127.png";
        auto* pack = gApp.mDLCManager.getPackContainingSkin(skinPath);
        if (!pack)
            return 1;
        auto* chris = static_cast<DLCSkinFile*>(pack->getSkinFile(L"dlcskin00006100.png"));
        auto* golem = static_cast<DLCSkinFile*>(pack->getSkinFile(skinPath));
        if (!chris || chris->getSkinAdjustments().mAnimFlags != 0x40000
            || !golem || golem->getSkinAdjustments().mAnimFlags != 0x48449010
            || golem->getSkinAdjustments().mXMLVersion != 1 || golem->getAdditionalBoxesCount() != 3)
            return 5;
        GameSettings::SetPlayerSkin(0, skinPath);
        if (!gConsoleUIController.NavigateToScene(0, EUIScene_SkinSelectMenu, nullptr,
                                                 EUILayer_Scene, EUIGroup_PlayerDefault))
            return 2;
        openedAt = frame;
    }
    if (openedAt != 0 && frame - openedAt > 6)
    {
        const auto skinId = CMinecraftApp::getSkinIdFromPath(L"dlcskin00006127.png");
        if (!gConsoleUIController.FindScene(EUIScene_SkinSelectMenu) || !gApp.GetAdditionalModelParts(skinId))
            return 3;
        std::puts("PASS: the skin 6127 preview renders with the original pack");
        return 0;
    }
    return frame < 1000 ? -1 : 4;
}
