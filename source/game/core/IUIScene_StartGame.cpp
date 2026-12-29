#include "game/core/IUIScene_StartGame.hpp"
#include "game/core/StringIds.hpp"

#include <algorithm>
#include <cwchar>
#include <string>
#include <vector>

#include "game/client/audio/SoundEvents.hpp"
#include "game/client/render/DLCTexturePack.hpp"
#include "game/client/render/TexturePack.hpp"
#include "game/client/render/TexturePackRepository.hpp"
#include "game/core/CConsoleMinecraftApp.hpp"
#include "game/core/CMinecraftApp.hpp"
#include "game/core/ClientMasterGameMode.hpp"
#include "game/core/ConsoleUIController.hpp"
#include "game/core/DLCManager.hpp"
#include "game/core/DLCPack.hpp"
#include "game/core/ExtraStrings.hpp"
#include "game/core/Difficulty.hpp"
#include "game/core/GameSettings.hpp"
#include "game/core/GameType.hpp"
#include "game/core/L10N.hpp"
#include "game/core/Minecraft.hpp"
#include "game/core/RiderPositionOverrides.hpp"
#include "game/core/StringConversion.hpp"
#include "game/core/SuperflatConfig.hpp"
#include "game/core/System.hpp"
#include "game/core/UnityClient6.hpp"
#include "game/minigame/MiniGameDef.hpp"
#include "game/minigame/MiniGameOptionCache.hpp"
#include "game/network/CGameNetworkManager.hpp"
#include "game/ui/UIScene_OnlineSettingsMenu.hpp"
#include "game/ui/UIScene_QuadrantSignin.hpp"
#include "game/ui/UIGroup.hpp"
#include "game/ui/UILayer.hpp"
#include "game/ui/UIString.hpp"
#include "game/ui/fuiFile.hpp"
#include "game/ui/fuiRenderNode.hpp"
#include "game/ui/fuiRenderNodeTimeline.hpp"
#include "game/util/Random.hpp"
#include "game/world/LevelGenerationOptions.hpp"
#include "game/world/LevelRules.hpp"
#include "game/world/LevelRuleset.hpp"
#include "platform/CProfile.hpp"
#include "platform/CStorage.hpp"
#include "platform/pc/Log.hpp"
#include "game/ui/UIScene_FullscreenProgress.hpp"
#include "game/world/LevelData.hpp"
#include "vendor/_ConnectionProgressParams.hpp"
#include "vendor/_LoadingInputParams.hpp"
#include "vendor/_NetworkGameInitData.hpp"

extern C_4JProfile* gProfile;
extern MiniGameOptionCache gMiniGameOptionCache;

namespace
{
const Logger kWorldFlowLog("World flow");
struct StartGameSceneData
{
    int reserved0;
    int saveIndex;
    LevelGenerationOptions* generationOptions;
    void* reserved12;
    EMiniGameId miniGameId;
};

}

IUIScene_StartGame::IUIScene_StartGame(int sceneType, void* data, UILayer* layer, bool customGame)
    : UIScene(sceneType, layer),
      m_texturePackList(),
      m_mainPanel(),
      m_texturePackName(),
      m_texturePackDescription(),
      m_texturePackIcon(),
      m_texturePackComparison(),
      m_difficultySlider(),
      m_gameModeSlider(),
      m_onlineGameCheckBox(),
      m_launchData(),
      m_texturePacks(),
      m_worldName()
{
    const StartGameSceneData* sceneData = static_cast<const StartGameSceneData*>(data);
    m_worldName = L"";
    m_customGame = customGame;
    m_state629 = true;
    m_saveIndex = 0;
    m_state62C = false;
    m_state62B = false;
    m_saveCorrupt = false;
    m_state614 = 0;
    m_touchBoxRebuild = false;
    m_isCreative = false;
    m_actionPending = false;
    m_matchmakingSearchPending = false;
    m_matchmakingSearchPlayerMask = 0;
    m_signInPending = false;
    m_gameTypeId = GameType::SURVIVAL->getId();
    m_pendingSlot = -1;
    m_onlineFocused = false;
    for (int index = 0; index < kPreviewCount; ++index)
        m_previewShown[index] = true;
    m_seed = 0;
    m_difficulty = 0;
    m_launchData.mNaturalRegeneration = true;
    m_launchData.mPad = sceneType;
    m_levelGenerationOptions = sceneData->generationOptions;
    m_saveIndex = sceneData->saveIndex;
    m_launchData.mTNT = true;
    m_launchData.mDoDaylightCycle = true;
    m_launchData.mNewWorld = false;
    m_launchData.mMobGriefing = true;
    m_launchData.mBonusChest = false;
    m_launchData.mDoTileDrops = true;
    m_launchData.mDoMobSpawning = true;
    m_launchData.mKeepInventory = false;
    m_launchData.mStructures = true;
    m_launchData.mFlatWorld = false;
    m_launchData.mDoMobLoot = true;
    m_launchData.mHostPrivileges = false;
    m_launchData.mBedrockBridging = false;
    m_launchData.mFireSpreads = true;
    m_launchData.mPvP = true;
    m_launchData.mTrustPlayers = true;

    const EMiniGameId miniGameId = sceneData->miniGameId;
    if (miniGameId == eMiniGameId_Any || sceneData->generationOptions == NULL)
    {
        if (m_customGame && sceneData->generationOptions != NULL)
        {
            m_launchData.mValue44 = 0;
        }
    }
    else
    {
        m_launchData.mHostMiniGame = true;
        gApp.getLevelRules()->getRulesByType(LevelRules::GetRuleTypeForMiniGame(miniGameId),
                                             &m_launchData.mLevelRulesetGroups);
        if (miniGameId != eMiniGameId_Lobby)
        {
            unsigned int mapSelection = 0xFFFFFFFFU;
            switch (miniGameId)
            {
            case eMiniGameId_Battle:
                mapSelection = GameSettings::GetBattleMiniGameMapSelection(m_playerId);
                break;
            case eMiniGameId_Tumble:
                mapSelection = GameSettings::GetTumbleMiniGameMapSelection();
                break;
            case eMiniGameId_Glide:
                mapSelection = GameSettings::GetGlideMiniGameMapSelection(m_playerId);
                break;
            default:
                break;
            }
            if (~mapSelection != 0)
            {
                std::vector<LevelRules::LevelRulesetGroup*>::iterator it = m_launchData.mLevelRulesetGroups.begin();
                while (it != m_launchData.mLevelRulesetGroups.end())
                {
                    LevelRules::LevelRulesetGroup* group = *it;
                    LevelGenerationOptions* options = group->rulesets.front()->getGenerationOptions();
                    if ((~mapSelection & (1U << options->getThemeId())) != 0)
                    {
                        it = m_launchData.mLevelRulesetGroups.erase(it);
                    }
                    else
                    {
                        ++it;
                    }
                }
                if (m_launchData.mLevelRulesetGroups.empty())
                {
                    m_launchData.mHostMiniGame = true;
                    gApp.getLevelRules()->getRulesByType(static_cast<LevelRules::ELevelRuleType>(miniGameId),
                                                         &m_launchData.mLevelRulesetGroups);
                }
            }
        }
        MiniGameDef::SetPlayerSettings(gMiniGameOptionCache.getPreviousOptions(m_playerId, sceneData->miniGameId));
    }

    bool onlineSetting = GameSettings::GetGameSettings(m_playerId, eGameSetting_Online) != 0;
    m_launchData.mOnlineSettingChangedBySystem = false;
    bool allowedOnline = gProfile->IsSignedInLive(m_playerId) && gProfile->AllowedToPlayMultiplayer(m_playerId);
    m_onlineEnabled = allowedOnline;
    if (allowedOnline)
    {
        m_launchData.mOnlineGame = onlineSetting;
        if (onlineSetting)
        {
            m_launchData.mInviteOnly = GameSettings::GetGameSettings(m_playerId, eGameSetting_InviteOnly) != 0;
            m_launchData.mAllowFriendsOfFriends =
                GameSettings::GetGameSettings(m_playerId, eGameSetting_FriendsOfFriends) != 0;
            m_selectedSlot = 0;
            addTimer(0, 100);
        }
        else
        {
            m_selectedSlot = 0;
            m_launchData.mAllowFriendsOfFriends = false;
            m_launchData.mInviteOnly = false;
            addTimer(0, 100);
        }
    }
    else
    {
        m_launchData.mInviteOnly = false;
        m_launchData.mAllowFriendsOfFriends = false;
        m_launchData.mOnlineGame = false;
        if (onlineSetting)
        {
            m_launchData.mOnlineSettingChangedBySystem = true;
        }
        m_selectedSlot = 0;
        addTimer(0, 100);
    }
}

IUIScene_StartGame::~IUIScene_StartGame()
{
}

unsigned int IUIScene_StartGame::GetCustomGameModeID()
{
    return m_launchData.mMiniGameId;
}

unsigned int IUIScene_StartGame::mapElementsAndNames()
{
    UIScene::mapElementsAndNames();
    fuiRenderNode* currentNode = m_movie->getRootNode();
    {
        m_mainPanel.setupControl(this, currentNode, std::string("MainPanel"));
        m_controls.push_back(&m_mainPanel);
    }
    {
        fuiRenderNode* parentNode = currentNode;
        currentNode = m_mainPanel.getFuiRenderNode();
        {
            m_texturePackName.setupControl(this, currentNode, std::string("TexturePackName"));
            m_controls.push_back(&m_texturePackName);
        }
        {
            m_texturePackDescription.setupControl(this, currentNode, std::string("TexturePackDescription"));
            m_controls.push_back(&m_texturePackDescription);
        }
        {
            m_texturePackIcon.setupControl(this, currentNode, std::string("Icon"));
            m_controls.push_back(&m_texturePackIcon);
        }
        {
            m_texturePackComparison.setupControl(this, currentNode, std::string("ComparisonPic"));
            m_controls.push_back(&m_texturePackComparison);
        }
        currentNode = parentNode;
    }
    return 1;
}

bool IUIScene_StartGame::SortTexturePacks(const TEXTUREPACKSORTSTRUCT& first, const TEXTUREPACKSORTSTRUCT& second)
{
    return second.sortValue < first.sortValue;
}

void IUIScene_StartGame::UpdateTexturePackDescription(int packId)
{
    if (!m_launchData.mHostMiniGame && !m_launchData.mJoinMiniGame)
    {
        TexturePack* pack = Minecraft::GetInstance()->mTexturePackRepository->getTexturePackById(packId);
        if (pack != NULL)
        {
            m_texturePackName.setLabel(UIString(pack->getName()), false, false);
            m_texturePackDescription.setLabel(UIString(pack->getDesc1()), false, false);
            unsigned int size = 0;
            wchar_t buffer[64];
            pack->getPackIcon(size);
            swprintf(buffer, 0x40, L"tpack%08x", pack->getId());
            m_texturePackIcon.setTextureName(buffer, true);
            const void* comparison = pack->getPackComparison(size);
            if (size == 0 || comparison == NULL)
            {
                m_texturePackComparison.setTextureName(L"", true);
            }
            else
            {
                swprintf(buffer, 0x40, L"texturePackComparison%08x", pack->getId());
                registerSubstitutionTexture(buffer, reinterpret_cast<unsigned char*>(const_cast<void*>(comparison)),
                                            size, false);
                m_texturePackComparison.setTextureName(buffer, true);
            }
        }
    }
    else
    {
        Minecraft::GetInstance()->GetMiniGame();
        std::wstring image = MiniGameDef::getComparisonImageForGameMode(
            static_cast<EMiniGameId>(GetCustomGameModeID()));
        if (!gApp.hasArchiveFile(image, false))
        {
            m_texturePackComparison.setTextureName(L"", true);
        }
        else
        {
            arrayWithLength<unsigned char> file = gApp.getArchiveFile(image, false);
            if (file.length != 0 && file.data != NULL)
            {
                registerSubstitutionTexture(image, file.data, file.length, true);
            }
            m_texturePackComparison.setTextureName(image, true);
        }
    }
}

namespace
{
fuiRenderNode* FindDescendant(fuiRenderNode* node, const char* name)
{
    if (node == NULL)
        return NULL;
    if (node->getNodeFromPath(name) == node)
        return node;
    fuiRenderNodeTimeline* timeline = static_cast<fuiRenderNodeTimeline*>(node->asTimeline());
    if (timeline == NULL)
        return NULL;
    for (int child = 0; child < timeline->getNumChildren(); ++child)
    {
        fuiRenderNode* found = FindDescendant(timeline->getChildAt(child), name);
        if (found != NULL)
            return found;
    }
    return NULL;
}
}

void IUIScene_StartGame::UpdateOnlineFocus(int focus)
{
    const bool focused = !m_launchData.mHostMiniGame && !m_launchData.mJoinMiniGame
                         && focus == m_onlineGameCheckBox.getId();
    if (focused == m_onlineFocused)
        return;
    m_onlineFocused = focused;
    m_texturePackIcon.setVisible(!focused);
    static const char* const kPreviewNodes[] = {"ComparisonPic", "ComparisonPicBG", "DefaultPack_Comparison",
                                                "Pack_Comparison", "MinecraftIcon"};
    fuiRenderNode* root = m_movie->getRootNode();
    fuiRenderNode* picture = m_texturePackComparison.getFuiRenderNode();
    fuiRenderNode* panel = picture != NULL ? picture->getParent() : NULL;
    for (int index = 0; index < kPreviewCount; ++index)
    {
        fuiRenderNode* node = panel != NULL ? panel->findNode(kPreviewNodes[index]) : NULL;
        if (node == NULL)
            node = FindDescendant(root, kPreviewNodes[index]);
        if (node == NULL)
            continue;
        if (focused)
        {
            m_previewShown[index] = node->isVisible();
            node->setVisibility(false);
        }
        else
        {
            node->setVisibility(m_previewShown[index]);
        }
    }
    fuiRenderNodeTimeline* siblings =
        panel != NULL ? static_cast<fuiRenderNodeTimeline*>(panel->asTimeline()) : NULL;
    for (int child = 0; siblings != NULL && child < siblings->getNumChildren(); ++child)
    {
        fuiRenderNode* node = siblings->getChildAt(child);
        if (node != picture && node->getName()[0] == '\0' && node->asTimeline() == NULL
            && node->getX() == picture->getX() && node->getY() == picture->getY())
            node->setVisibility(!focused);
    }
    if (focused)
        RefreshOnlineSummary();
    else if (m_selectedSlot >= 0 && m_selectedSlot < static_cast<int>(m_texturePacks.size()))
        UpdateTexturePackDescription(m_texturePacks[m_selectedSlot].packId);
    updateTooltips();
}

void IUIScene_StartGame::RefreshOnlineSummary()
{
    if (!m_onlineFocused)
        return;
    m_texturePackName.setLabel(UIString(L10N::GetString(IDS_ONLINE_GAME)), false, false);
    m_texturePackDescription.setLabel(UIString(UIScene_OnlineSettingsMenu::Summary()), false, false);
}

bool IUIScene_StartGame::OpenOnlineSettings(int action, bool pressed)
{
    if (action != EControllerActions_MenuX || !m_onlineFocused)
        return false;
    if (pressed)
        UIScene_OnlineSettingsMenu::Open(m_playerId, UIScene_OnlineSettingsMenu::eMode_BeforeLoad);
    return true;
}

int IUIScene_StartGame::OnlineSettingsTooltip() const
{
    return m_onlineFocused ? static_cast<int>(IDS_LCE_ONLINE_SETTINGS) : -1;
}

void IUIScene_StartGame::OrganizeTexturePacks()
{
    Minecraft* minecraft = Minecraft::GetInstance();
    unsigned int count = minecraft->mTexturePackRepository->getTexturePackCount();
    m_texturePacks.resize(count, TEXTUREPACKSORTSTRUCT());
    m_texturePacks[0].sortValue = 1000;
    m_texturePacks[0].packId = 0;
    int sortValue = 999;
    unsigned int index;
    for (index = 1; index < count; ++index)
    {
        TexturePack* pack = minecraft->mTexturePackRepository->getTexturePackByIndex(index);
        m_texturePacks[index].sortValue = sortValue;
        --sortValue;
        m_texturePacks[index].packId = pack->getId();
    }
    std::sort(m_texturePacks.begin(), m_texturePacks.end(), SortTexturePacks);
    for (index = 0; index < count; ++index)
    {
        TexturePack* pack = minecraft->mTexturePackRepository->getTexturePackById(m_texturePacks[index].packId);
        if (m_texturePacks[index].packId == m_launchData.mTexturePackId)
        {
            m_selectedSlot = index;
        }
        unsigned int size = 0;
        const void* icon = pack->getPackIcon(size);
        if (size != 0 && icon != NULL)
        {
            wchar_t buffer[64];
            swprintf(buffer, 0x40, L"tpack%08x", pack->getId());
            registerSubstitutionTexture(buffer, reinterpret_cast<unsigned char*>(const_cast<void*>(icon)), size, false);
            m_texturePackList.addPack(index, buffer, false);
        }
    }
    UpdateTexturePackDescription(m_launchData.mTexturePackId);
    m_texturePackList.selectSlot(m_selectedSlot);
}

void IUIScene_StartGame::_init()
{
    if (gApp.StartInstallDLCProcess(m_playerId) != 0)
    {
        m_actionPending = true;
        return;
    }
    m_actionPending = false;
    if (m_levelGenerationOptions == NULL || !m_levelGenerationOptions->isGameModeLobby())
    {
        OrganizeTexturePacks();
        return;
    }
    UpdateTexturePackDescription(0);
}

void IUIScene_StartGame::RequestPrivMessageBox()
{
    int parameters[1];
    parameters[0] = IDS_CONFIRM_OK;
    int pad = gProfile->GetPrimaryPad();
    if (m_launchData.mJoinMiniGame)
    {
        gConsoleUIController.RequestAlertMessage(0x456F1349, 0x2FAC754A, parameters, 1, pad, NULL, NULL, NULL, true);
        return;
    }
    gConsoleUIController.RequestAlertMessage(0x252AB13F, -0x3B844EA3, parameters, 1, pad, NULL, NULL, NULL, true);
}

void IUIScene_StartGame::FindAndJoinGame(unsigned int playerMask)
{
    if (m_matchmakingSearchPending)
        return;
    EMiniGameId miniGameId = m_launchData.mMiniGameId;
    if (m_launchData.mMiniGameId != eMiniGameId_Any)
    {
        gApp.SetGameHostOption(eGameHostOption_MiniGame, 1);
        gApp.SetFirstMiniGameType((MiniGameDef::GetCustomGameModeById(m_launchData.mMiniGameId, true)->GetId()));
    }
    unsigned int* values = NULL;
    unsigned int* ids = NULL;
    unsigned int count = MiniGameDef::GetCustomGameModeById(m_launchData.mMiniGameId, true)
                             ->CalculateJoiningMatchmakingData(&m_launchData, &values, &ids);
    unsigned int result = CGameNetworkManager::sInstance.FindAndJoinGame(static_cast<int>(playerMask), miniGameId,
                                                                         count, values, ids);
    delete values;
    delete ids;
    if (result == 1 && !m_matchmakingSearchPlayerMask)
    {
        m_matchmakingSearchPending = true;
        m_matchmakingSearchPlayerMask = playerMask ? playerMask : 1;
        _ConnectionProgressParams* progress = new _ConnectionProgressParams();
        progress->m_playerId = m_playerId;
        progress->m_stringId = IDS_MG_FIND_MATCH;
        progress->m_miniGameId = miniGameId;
        gConsoleUIController.NavigateToScene(m_playerId, EUIScene_ConnectingProgress, progress, EUILayer_Scene,
                                             EUIGroup_PlayerDefault);
        addTimer(2, 3000);
        return;
    }
    gApp.SetLiveLinkRequired(false);
    switch (result)
    {
    case 2:
    {
        int parameters[1];
        parameters[0] = IDS_CONFIRM_OK;
        gConsoleUIController.RequestErrorMessage(IDS_CONNECTION_FAILED, -0x479419FD, parameters, 1,
                                                 gProfile->GetPrimaryPad(), NULL, NULL, NULL, true);
        gConsoleUIController.NavigateToHomeMenu(false);
        Minecraft::GetInstance()->SetJoiningFromFriendsTabOrInvite(false);
        break;
    }
    case 3:
    {
        int parameters[1];
        parameters[0] = IDS_CONFIRM_OK;
        gConsoleUIController.RequestErrorMessage(IDS_CONNECTION_FAILED, -0x554D4923, parameters, 1,
                                                 gProfile->GetPrimaryPad(), NULL, NULL, NULL, true);
        gConsoleUIController.NavigateToHomeMenu(false);
        Minecraft::GetInstance()->SetJoiningFromFriendsTabOrInvite(false);
        break;
    }
    case 4:
    {
        int parameters[1];
        parameters[0] = IDS_CONFIRM_OK;
        gConsoleUIController.RequestErrorMessage(0x252AB13F, -0x33A5A6F1, parameters, 1, gProfile->GetPrimaryPad(),
                                                 NULL, NULL, NULL, true);
        gConsoleUIController.NavigateToHomeMenu(false);
        Minecraft::GetInstance()->SetJoiningFromFriendsTabOrInvite(false);
        break;
    }
    case 1:
    {
        int parameters[1] = { IDS_CONFIRM_OK };
        gConsoleUIController.RequestAlertMessage(IDS_MG_FIND_MATCH, IDS_NO_GAMES_FOUND, parameters, 1,
                                                 gProfile->GetPrimaryPad(), NULL, NULL, NULL, true);
        m_actionPending = false;
        m_matchmakingSearchPlayerMask = 0;
        Minecraft::GetInstance()->SetJoiningFromFriendsTabOrInvite(false);
        break;
    }
    case 0:
        telemetryManagerInstance->PrepareMiniGameHostOptions(m_playerId, &m_launchData,
                                                             eTelemetryJoinMethod_Matchmaking);
        Minecraft::GetInstance()->SetJoiningFromFriendsTabOrInvite(false);
        break;
    default:
        gConsoleUIController.NavigateBack(m_playerId, false, EUIScene_None, EUILayer_Count);
        Minecraft::GetInstance()->SetJoiningFromFriendsTabOrInvite(false);
        break;
    }
}

void IUIScene_StartGame::HostGame(unsigned int playerMask)
{
    _NetworkGameInitData* initData = new _NetworkGameInitData();
    if (m_customGame)
    {
        if (m_levelGenerationOptions == NULL)
        {
            initData->m_recordLevelResume = 1;
            gApp.ClearTerrainFeaturePosition();
        }
        else
        {
            gStorage->ResetSaveData();
            CGameNetworkManager::sInstance.SetWorldThumbnail(NULL, 0);
            gStorage->SetSaveTitle(m_levelGenerationOptions->getDefaultSaveName().c_str());
            gApp.ClearTerrainFeaturePosition();
        }
    }
    else
    {
        {
            std::wstring saveName;
            saveName.assign(m_worldName, 0, std::wstring::npos);
            gStorage->ResetSaveData();
            CGameNetworkManager::sInstance.SetWorldThumbnail(NULL, 0);
            gStorage->SetSaveTitle(saveName.c_str());
            std::wstring seedText;
            if (m_launchData.mSeed.size() != 0)
            {
                seedText.assign(m_launchData.mSeed, 0, std::wstring::npos);
            }
            else
            {
                seedText.assign(L"", wcslen(L""));
            }
            if (seedText.size() != 0)
            {
                const unsigned int length = seedText.size();
                bool numeric = length != 0;
                unsigned int i;
                for (i = 0; i < length; ++i)
                {
                    if ((seedText.at(i) < L'0' || seedText.at(i) > L'9') && (i != 0 || seedText.at(0) != L'-'))
                    {
                        numeric = false;
                        break;
                    }
                }
                if (numeric)
                {
                    m_seed = _fromString<long long>(seedText);
                }
                else
                {
                    int hash = 0;
                    for (i = 0; i < length; ++i)
                    {
                        hash = hash * 31 + seedText.at(i);
                    }
                    m_seed = hash;
                }
            }
            else if (m_launchData.mFindBalancedSeed)
            {
                initData->m_findSeed = true;
            }
            else
            {
                Random* random = new Random(System::processTimeInNanoSecs());
                m_seed = random->nextLong();
            }
        }
        gApp.ClearTerrainFeaturePosition();
    }

    bool onlineGame = false;
    if (gProfile->IsSignedInLive(gProfile->GetPrimaryPad()) && (m_launchData.mOnlineGame || m_launchData.mMatchmaking)
        && !m_launchData.mTimeTrial)
    {
        onlineGame = true;
    }
    initData->m_seed = m_seed;
    initData->m_levelGenerationOptions = m_levelGenerationOptions;
    initData->m_texturePackId = m_launchData.mTexturePackId;
    initData->m_saveData = 0;
    initData->m_gameType = m_gameTypeId;
    {
        // Mini-games and their lobby can use the programmer art textures instead of the default pack.
        TexturePackRepository* texturePacks = Minecraft::GetInstance()->mTexturePackRepository;
        texturePacks->selectTexturePackById(m_launchData.mHostMiniGame
                                                ? texturePacks->resolveMiniGamePackId(m_launchData.mTexturePackId)
                                                : m_launchData.mTexturePackId,
                                            false);
    }
    gApp.SetGameHostOption(eGameHostOption_Difficulty, m_difficulty);
    gApp.SetGameHostOption(eGameHostOption_FriendsOfFriends, m_launchData.mAllowFriendsOfFriends);
    gApp.SetGameHostOption(eGameHostOption_Gamertags,
                           GameSettings::GetGameSettings(m_playerId, eGameSetting_DisplayMii));
    gApp.SetGameHostOption(eGameHostOption_GameType, m_gameTypeId);
    gApp.SetGameHostOption(eGameHostOption_LevelType, m_launchData.mFlatWorld);
    gApp.SetGameHostOption(eGameHostOption_Structures, m_launchData.mStructures);
    gApp.SetGameHostOption(eGameHostOption_BonusChest, m_launchData.mBonusChest);
    gApp.SetGameHostOption(eGameHostOption_PvP, m_launchData.mPvP);
    gApp.SetGameHostOption(eGameHostOption_TrustPlayers, m_launchData.mTrustPlayers);
    gApp.SetGameHostOption(eGameHostOption_FireSpreads, m_launchData.mFireSpreads);
    gApp.SetGameHostOption(eGameHostOption_TNT, m_launchData.mTNT);
    gApp.SetGameHostOption(eGameHostOption_HostCanFly, m_launchData.mHostPrivileges);
    gApp.SetGameHostOption(eGameHostOption_HostCanChangeHunger, m_launchData.mHostPrivileges);
    gApp.SetGameHostOption(eGameHostOption_HostCanBeInvisible, m_launchData.mHostPrivileges);
    gApp.SetGameHostOption(eGameHostOption_MobGriefing, m_launchData.mMobGriefing);
    gApp.SetGameHostOption(eGameHostOption_KeepInventory, m_launchData.mKeepInventory);
    gApp.SetGameHostOption(eGameHostOption_DoMobSpawning, m_launchData.mDoMobSpawning);
    gApp.SetGameHostOption(eGameHostOption_DoMobLoot, m_launchData.mDoMobLoot);
    gApp.SetGameHostOption(eGameHostOption_DoTileDrops, m_launchData.mDoTileDrops);
    gApp.SetGameHostOption(eGameHostOption_NaturalRegeneration, m_launchData.mNaturalRegeneration);
    gApp.SetGameHostOption(eGameHostOption_DoDaylightCycle, m_launchData.mDoDaylightCycle);
    gApp.SetGameHostOption(eGameHostOption_DoWeatherCycle, m_launchData.mDoWeatherCycle);
    gApp.SetExtraGameData(eGameExtraData_BedrockBridging, m_launchData.mBedrockBridging ? 1U : 0U);
    if (m_launchData.mFlatWorld)
    {
        initData->m_levelTypeOptions = new SuperflatConfig(m_launchData.mSuperflatConfig);
    }
    if (!m_customGame)
    {
        initData->m_xzSize = LevelData::getWorldSizeWidth(m_launchData.mWorldSize);
        initData->m_hellScale = LevelData::getWorldSizeHellScale(m_launchData.mWorldSize);
        initData->m_biomeScale = m_launchData.mBiomeScale;
        initData->m_biomeCentreXChunk = m_launchData.mBiomeCentreXChunk;
        initData->m_biomeCentreZChunk = m_launchData.mBiomeCentreZChunk;
    }
    gApp.SetResetNether(m_launchData.mResetNether);
    gApp.SetResetEnd(m_launchData.mResetEnd);
    gApp.SetGameHostOption(eGameHostOption_GameType, m_gameTypeId);
    unsigned char gameType = static_cast<unsigned char>(m_gameTypeId);
    if (m_launchData.mHostMiniGame || m_launchData.mJoinMiniGame)
    {
        gApp.SetGameHostOption(eGameHostOption_MiniGame, 1);
        gameType = static_cast<unsigned char>(GameType::LOBBY->getId());
    }
    EMiniGameId hostMiniGameId = eMiniGameId_Any;
    if (m_launchData.mMiniGameId != eMiniGameId_Any)
    {
        hostMiniGameId = m_launchData.mMiniGameId;
    }
    unsigned int matchmakingCount = 0;
    unsigned int* matchmakingValues = NULL;
    if (m_launchData.mMiniGameId != eMiniGameId_Any)
    {
        MiniGameDef* definition = MiniGameDef::GetCustomGameModeById(m_launchData.mMiniGameId, true);
        gApp.SetFirstMiniGameType(definition->GetId());
        Minecraft::GetInstance()->GetClientMasterGameMode()->Setup(definition->GetId());
        definition->SetGameSettingsFromMatchmakingFilter(&m_launchData);
        if (m_launchData.mMatchmaking)
        {
            matchmakingCount = definition->CalculateHostingMatchmakingData(&m_launchData, &matchmakingValues);
        }
        initData->m_ruleGroups.insert(initData->m_ruleGroups.begin(), m_launchData.mLevelRulesetGroups.begin(),
                                      m_launchData.mLevelRulesetGroups.end());
    }
    CGameNetworkManager::sInstance.HostGame(static_cast<int>(playerMask), onlineGame, m_launchData.mInviteOnly,
                                            gameType, hostMiniGameId, matchmakingCount, matchmakingValues);
    delete matchmakingValues;
    initData->m_hostOptions = gApp.GetGameHostOption(eGameHostOption_All);
    initData->m_miniGameHostOptions = MiniGameDef::GetCustomGameModeById(m_launchData.mMiniGameId, true)
                                          ->GetHostOption(eCustomGameModeHostOption_All);
    CGameNetworkManager::sInstance.FakeLocalPlayerJoined();
    _LoadingInputParams* params = new _LoadingInputParams();
    params->m_threadProc = &CGameNetworkManager::RunNetworkGameThreadProc;
    params->m_threadParam = initData;
    if (m_launchData.mMiniGameId != eMiniGameId_Any)
    {
        params->m_miniGameId = m_launchData.mMiniGameId;
    }
    gApp.SetAutosaveTimerTime();
    FullscreenProgressState* state = new FullscreenProgressState;
    params->m_completionData = state;
    state->closeMode = 3;
    state->playerId = 0;
    gConsoleUIController.NavigateToScene(gProfile->GetPrimaryPad(), EUIScene_FullscreenProgress, params, EUILayer_Scene,
                                         EUIGroup_PlayerDefault);
    telemetryManagerInstance->PrepareMiniGameHostOptions(gProfile->GetPrimaryPad(), &m_launchData,
                                                         eTelemetryJoinMethod_Host);
    Minecraft::GetInstance()->SetJoiningFromFriendsTabOrInvite(false);
}

void IUIScene_StartGame::StartGame(unsigned int playerMask)
{
    LOG_INFO(kWorldFlowLog, "event=start_game player_mask=%u save_index=%d online=%d join_minigame=%d",
             playerMask, m_saveIndex, m_launchData.mOnlineGame ? 1 : 0, m_launchData.mJoinMiniGame ? 1 : 0);
    if (m_launchData.mJoinMiniGame)
    {
        FindAndJoinGame(playerMask);
        return;
    }
    HostGame(playerMask);
}

int IUIScene_StartGame::StartGame_SignInReturned(void* context, bool signedIn, int)
{
    IUIScene_StartGame* scene = static_cast<IUIScene_StartGame*>(context);
    if (!signedIn)
    {
        scene->m_actionPending = false;
        return 0;
    }
    if (!gProfile->IsSignedIn(scene->m_playerId))
    {
        return 0;
    }
    int primaryPad = gProfile->GetPrimaryPad();
    bool multiplayerBlocked = false;
    unsigned int playerMask = 0;
    bool allSignedInLive = gProfile->IsSignedInLive(primaryPad);
    bool onlineGame = false;
    if (gProfile->IsSignedInLive(gProfile->GetPrimaryPad())
        && (scene->m_launchData.mOnlineGame || scene->m_launchData.mMatchmaking) && !scene->m_launchData.mTimeTrial)
    {
        onlineGame = true;
    }
    bool localMultiplayer = gApp.IsLocalMultiplayerAvailable();
    int index;
    for (index = 0; index < 4; ++index)
    {
        if (gProfile->IsSignedIn(index) && (index == primaryPad || localMultiplayer))
        {
            if (allSignedInLive)
            {
                gProfile->IsSignedInLive(index);
            }
            if (!gProfile->AllowedToPlayMultiplayer(index))
            {
                multiplayerBlocked = true;
            }
            playerMask |= CGameNetworkManager::GetLocalPlayerMask(index);
            allSignedInLive = allSignedInLive && gProfile->IsSignedInLive(index);
        }
    }
    if (onlineGame && !allSignedInLive)
    {
        scene->m_actionPending = false;
        int parameters[1];
        parameters[0] = IDS_CONFIRM_OK;
        gConsoleUIController.RequestAlertMessage(-0x75DE76B5, -0x47C8FDB2, parameters, 1, gProfile->GetPrimaryPad(),
                                                 NULL, NULL, NULL, true);
        return 0;
    }
    bool ugcRestricted = scene->IsUGCRestrictedMode();
    if (!allSignedInLive || !onlineGame || (!multiplayerBlocked && !ugcRestricted))
    {
        scene->StartGame(playerMask);
        return 0;
    }
    scene->m_actionPending = false;
    scene->setVisible(true);
    if (!ugcRestricted)
    {
        scene->RequestPrivMessageBox();
        return 0;
    }
    gConsoleUIController.RequestUGCMessageBox(-1, -1, -1, NULL, NULL);
    return 0;
}

void IUIScene_StartGame::tick()
{
    UIScene::tick();
    if (m_pendingSlot >= 0)
    {
        UpdateTexturePackDescription(m_texturePacks[m_pendingSlot].packId);
        int slot = m_pendingSlot;
        m_pendingSlot = -1;
        m_selectedSlot = slot;
        gConsoleUIController.PlayUISFX(SoundEvents::UI_SCROLL);
    }
    if (m_signInPending)
    {
        UIScene_QuadrantSignin::SignInInfo request;
        request.callback = StartGame_SignInReturned;
        request.context = this;
        request.onlineGame = m_launchData.mOnlineGame;
        request.returnToHome = false;
        m_signInPending = false;
        gConsoleUIController.NavigateToScene(gProfile->GetPrimaryPad(), EUIScene_QuadrantSignin, &request,
                                             EUILayer_Scene, EUIGroup_PlayerDefault);
    }
}

void IUIScene_StartGame::handleReload()
{
    if (m_selectedSlot != -1)
    {
        UpdateTexturePackDescription(m_texturePacks[m_selectedSlot].packId);
        m_texturePackList.selectSlot(m_selectedSlot);
    }
}

void IUIScene_StartGame::handleSelectionChanged(int selection)
{
    m_pendingSlot = selection;
}

void IUIScene_StartGame::handleSliderMove(int id, int value)
{
    switch (id)
    {
    case 2:
        m_difficulty = value;
        m_difficultySlider.handleSliderMove(value);
        if (!m_customGame)
        {
            GameSettings::SetGameSettings(m_playerId, eGameSetting_Difficulty, static_cast<unsigned char>(value));
        }
        wchar_t buffer[256];
        swprintf(buffer, 0x100, L"%ls: %ls", L10N::GetString(IDS_SLIDER_DIFFICULTY),
                 L10N::GetString(Difficulty::byId(value)->getKey()));
        m_difficultySlider.setLabel(UIString(buffer), false, false);
        break;
    case 1:
        m_gameModeSlider.handleSliderMove(value);
        switch (value)
        {
        case 0:
            m_gameModeSlider.setLabel(UIString(L10N::GetString(IDS_GAMEMODE_SURVIVAL)), false, false);
            m_gameTypeId = GameType::SURVIVAL->getId();
            m_isCreative = false;
            break;
        case 1:
            m_gameModeSlider.setLabel(UIString(L10N::GetString(IDS_GAMEMODE_CREATIVE)), false, false);
            m_gameTypeId = GameType::CREATIVE->getId();
            m_isCreative = true;
            break;
        case 2:
            m_gameModeSlider.setLabel(UIString(L10N::GetString(IDS_GAMEMODE_ADVENTURE)), false, false);
            m_gameTypeId = GameType::ADVENTURE->getId();
            m_isCreative = false;
            break;
        }
        break;
    }
}

void IUIScene_StartGame::handleTouchBoxRebuild()
{
    m_touchBoxRebuild = true;
}

void IUIScene_StartGame::handleTimerComplete(int timerId)
{
    if (timerId == 2 && m_matchmakingSearchPending)
    {
        m_matchmakingSearchPending = false;
        if (gConsoleUIController.IsSceneInStack(m_playerId, EUIScene_ConnectingProgress))
            gConsoleUIController.NavigateBack(m_playerId, false, EUIScene_None, EUILayer_Count);
        FindAndJoinGame(m_matchmakingSearchPlayerMask);
        return;
    }
    if (m_touchBoxRebuild)
    {
        GetMainPanel()->UpdateControl();
        gConsoleUIController.TouchBoxRebuild(this);
        m_touchBoxRebuild = false;
    }
    if (timerId == 0)
    {
        bool allowedOnline = gProfile->IsSignedInLive(m_playerId) && gProfile->AllowedToPlayMultiplayer(m_playerId);
        if (allowedOnline != m_onlineEnabled)
        {
            if (allowedOnline)
            {
                m_launchData.mOnlineGame = GameSettings::GetGameSettings(m_playerId, eGameSetting_Online) != 0;
                if (m_launchData.mOnlineGame)
                {
                    m_launchData.mInviteOnly = GameSettings::GetGameSettings(m_playerId, eGameSetting_InviteOnly) != 0;
                    m_launchData.mAllowFriendsOfFriends =
                        GameSettings::GetGameSettings(m_playerId, eGameSetting_FriendsOfFriends) != 0;
                    m_onlineGameCheckBox.SetEnable(allowedOnline);
                    m_onlineGameCheckBox.setChecked(m_launchData.mOnlineGame);
                    m_onlineEnabled = allowedOnline;
                }
                else
                {
                    m_launchData.mAllowFriendsOfFriends = false;
                    m_launchData.mInviteOnly = false;
                    m_onlineGameCheckBox.SetEnable(allowedOnline);
                    m_onlineGameCheckBox.setChecked(m_launchData.mOnlineGame);
                    m_onlineEnabled = allowedOnline;
                }
            }
            else
            {
                m_launchData.mAllowFriendsOfFriends = false;
                m_launchData.mInviteOnly = false;
                m_launchData.mOnlineGame = false;
                m_onlineGameCheckBox.SetEnable(allowedOnline);
                m_onlineGameCheckBox.setChecked(m_launchData.mOnlineGame);
                m_onlineEnabled = allowedOnline;
            }
        }
    }
}

void IUIScene_StartGame::HandleDLCMountingComplete()
{
    if ((m_levelGenerationOptions == NULL || !m_levelGenerationOptions->isGameModeLobby()) && m_texturePacks.empty())
    {
        OrganizeTexturePacks();
        m_selectedSlot = 0;
    }
    else
    {
        Minecraft* minecraft = Minecraft::GetInstance();
        m_texturePackList.clearSlots();
        unsigned int count = minecraft->mTexturePackRepository->getTexturePackCount();
        unsigned int index;
        for (index = 0; index < count; ++index)
        {
            TexturePack* pack = minecraft->mTexturePackRepository->getTexturePackByIndex(index);
            unsigned int size = 0;
            const void* icon = pack->getPackIcon(size);
            if (size != 0 && icon != NULL)
            {
                wchar_t buffer[64];
                swprintf(buffer, 0x40, L"tpack%08x", pack->getId());
                registerSubstitutionTexture(buffer, reinterpret_cast<unsigned char*>(const_cast<void*>(icon)), size,
                                            false);
                m_texturePackList.addPack(index, buffer, false);
            }
        }
        m_state614 = 0;
        m_selectedSlot = 0;
    }
    if (m_texturePacks.empty())
    {
        UpdateTexturePackDescription(0);
    }
    else
    {
        UpdateTexturePackDescription(m_texturePacks[0].packId);
    }
    m_texturePackList.selectSlot(m_selectedSlot);
    m_actionPending = false;
    gApp.mDLCManager.checkForCorruptDLCAndAlert(true);
}

void IUIScene_StartGame::UpdateCurrentTexturePack(int slot)
{
    m_selectedSlot = slot;
    TexturePack* pack = Minecraft::GetInstance()->mTexturePackRepository->getTexturePackById(
        m_texturePacks[slot].packId);
    if (pack != NULL)
    {
        m_launchData.mTexturePackId = pack->getId();
    }
}

void IUIScene_StartGame::CheckPermissionsAndContinue(bool fromLoad)
{
    int primaryPad = gProfile->GetPrimaryPad();
    bool multiplayerBlocked = false;
    bool allSignedInLive = true;
    bool onlineGame = (m_launchData.mOnlineGame || m_launchData.mMatchmaking) && !m_launchData.mTimeTrial;
    bool localMultiplayer = gApp.IsLocalMultiplayerAvailable();
    LOG_INFO(kWorldFlowLog,
             "event=check_permissions from_load=%d online=%d local_multiplayer=%d signed_in_live=%d save_index=%d",
             fromLoad ? 1 : 0, onlineGame ? 1 : 0, localMultiplayer ? 1 : 0,
             gProfile->IsSignedInLive(primaryPad) ? 1 : 0, m_saveIndex);
    int index;
    for (index = 0; index < 4; ++index)
    {
        if (gProfile->IsSignedIn(index) && (index == primaryPad || localMultiplayer))
        {
            if (allSignedInLive)
            {
                gProfile->IsSignedInLive(index);
            }
            if (!gProfile->AllowedToPlayMultiplayer(index))
            {
                multiplayerBlocked = true;
            }
            allSignedInLive = allSignedInLive && gProfile->IsSignedInLive(index);
        }
    }
    if (onlineGame && !allSignedInLive)
    {
        LOG_WARN(kWorldFlowLog, "event=launch_blocked reason=not_all_players_signed_in_live");
        m_actionPending = false;
        int parameters[1];
        parameters[0] = IDS_CONFIRM_OK;
        gConsoleUIController.RequestAlertMessage(-0x75DE76B5, -0x47C8FDB2, parameters, 1, gProfile->GetPrimaryPad(),
                                                 NULL, NULL, NULL, true);
        return;
    }
    bool ugcRestricted = IsUGCRestrictedMode();
    if (onlineGame)
    {
        if (ugcRestricted)
        {
            LOG_WARN(kWorldFlowLog, "event=launch_blocked reason=ugc_restricted_online");
            setVisible(true);
            gConsoleUIController.RequestUGCMessageBox(-1, -1, -1, NULL, NULL);
            m_actionPending = false;
            return;
        }
    }
    else if (!m_launchData.mJoinMiniGame)
    {
        LOG_INFO(kWorldFlowLog, "event=launch_permissions_passed mode=offline");
        StartGame(0);
        return;
    }
    if (allSignedInLive && gApp.IsLocalMultiplayerAvailable() && fromLoad)
    {
        if (ugcRestricted)
        {
            m_actionPending = false;
            gConsoleUIController.RequestUGCMessageBox(-1, -1, -1, NULL, NULL);
            return;
        }
        if (gApp.IsDrcPreventingSplitscreen())
        {
            int parameters[2];
            parameters[0] = 0x1A65D275;
            parameters[1] = 0x7A458ED2;
            gConsoleUIController.RequestAlertMessage(0x337F2CFC, 0x6F86265B, parameters, 2, gProfile->GetPrimaryPad(),
                                                     WiiUDRCWarningReturned, this, NULL, true);
            return;
        }
        m_signInPending = true;
        LOG_INFO(kWorldFlowLog, "event=launch_waiting_for_local_signin");
        return;
    }
    if (onlineGame && allSignedInLive && (ugcRestricted || multiplayerBlocked))
    {
        LOG_WARN(kWorldFlowLog, "event=launch_blocked reason=%s", ugcRestricted ? "ugc_restricted" : "multiplayer_privilege");
        m_actionPending = false;
        setVisible(true);
        if (!ugcRestricted)
        {
            RequestPrivMessageBox();
            return;
        }
        gConsoleUIController.RequestUGCMessageBox(-1, -1, -1, NULL, NULL);
        return;
    }
    LOG_INFO(kWorldFlowLog, "event=launch_permissions_passed mode=online");
    StartGame(0);
}

int IUIScene_StartGame::WiiUDRCWarningReturned(void* context, int, C4JStorage::EMessageResult result)
{
    IUIScene_StartGame* scene = static_cast<IUIScene_StartGame*>(context);
    if (result != C4JStorage::EMessageResult_Decline && result == C4JStorage::EMessageResult_Accept)
    {
        scene->CheckPermissionsAndContinue(false);
    }
    scene->m_actionPending = false;
    return 0;
}

void IUIScene_StartGame::StartSharedLaunchFlow()
{
    LOG_INFO(kWorldFlowLog, "event=launch_flow_begin save_index=%d", m_saveIndex);
    Minecraft* minecraft = Minecraft::GetInstance();
    m_actionPending = true;
    if (!m_launchData.mHostMiniGame && !m_launchData.mJoinMiniGame)
    {
        if (!m_launchData.mOnlineSettingChangedBySystem)
        {
            int online = 1;
            if (!m_launchData.mOnlineGame && !m_launchData.mMatchmaking)
            {
                online = 0;
            }
            GameSettings::SetGameSettings(m_playerId, eGameSetting_Online, online);
        }
        GameSettings::SetGameSettings(m_playerId, eGameSetting_InviteOnly, m_launchData.mInviteOnly);
        GameSettings::SetGameSettings(m_playerId, eGameSetting_FriendsOfFriends, m_launchData.mAllowFriendsOfFriends);
        GameSettings::CheckGameSettingsChanged(true, m_playerId);
    }
    else
    {
        gMiniGameOptionCache.updateCachedOptions(m_playerId, m_launchData.mMiniGameId, m_launchData.mPlayerSettings);
        GameSettings::CheckGameSettingsChanged(true, m_playerId);
    }
    if (m_customGame)
    {
        gApp.SetGameHostOption(eGameHostOption_WasntSaveOwner, m_state629 ? 0 : 1);
    }
    RiderPositionOverrides::ClearOverrides();
    checkStateAndStartGame();
}

int IUIScene_StartGame::DeleteSaveDataReturned(void* context, bool)
{
    gApp.SetCorruptSaveDeleted(true);
    static_cast<IUIScene_StartGame*>(context)->navigateBack();
    return 0;
}

int IUIScene_StartGame::DeleteSaveDialogReturned(void* context, int, C4JStorage::EMessageResult result)
{
    IUIScene_StartGame* scene = static_cast<IUIScene_StartGame*>(context);
    if (result == C4JStorage::EMessageResult_Decline)
    {
        if (SAVE_INFO* save = scene->FindSelectedSave())
        {
            gStorage->DeleteSaveData(save, DeleteSaveDataReturned, scene);
            return 0;
        }
    }
    scene->m_actionPending = false;
    return 0;
}

int IUIScene_StartGame::LoadDataComplete(void* context)
{
    IUIScene_StartGame* scene = static_cast<IUIScene_StartGame*>(context);
    LOG_INFO(kWorldFlowLog, "event=save_load_complete corrupt=%d save_index=%d", scene->m_saveCorrupt ? 1 : 0,
             scene->m_saveIndex);
    if (!scene->m_saveCorrupt)
    {
        scene->CheckPermissionsAndContinue(true);
        return 0;
    }
    scene->m_actionPending = false;
#if LCE_PLATFORM_SWITCH
    int button = IDS_CONFIRM_OK;
    wchar_t message[] = L"Could not read the selected world. See latest.log for details.";
    gConsoleUIController.RequestAlertMessage(IDS_LOAD, -1, &button, 1, scene->m_playerId, nullptr, nullptr,
                                             message, true);
#else
    int parameters[2];
    parameters[0] = IDS_CONFIRM_CANCEL;
    parameters[1] = IDS_CONFIRM_OK;
    gConsoleUIController.RequestAlertMessage(-0x75879076, -0x637D3399, parameters, 2, scene->m_playerId,
                                             DeleteSaveDialogReturned, scene, NULL, true);
#endif
    return 0;
}

int IUIScene_StartGame::LoadSaveDataReturned(void* context, bool corrupt, bool complete)
{
    IUIScene_StartGame* scene = static_cast<IUIScene_StartGame*>(context);
    LOG_INFO(kWorldFlowLog, "event=save_load_callback corrupt=%d complete=%d save_index=%d", corrupt ? 1 : 0,
             complete ? 1 : 0, scene->m_saveIndex);
    scene->m_saveCorrupt = corrupt;
    if (complete)
    {
        LoadDataComplete(context);
    }
    else
    {
        scene->m_actionPending = false;
    }
    return 0;
}

SAVE_INFO* IUIScene_StartGame::FindSelectedSave()
{
    SAVE_DETAILS* details = gStorage->ReturnSavesInfo();
    if (!details || !details->saves || m_saveFilename.empty())
        return nullptr;
    for (int index = 0; index < details->count; ++index)
    {
        if (m_saveFilename == details->saves[index].filename)
            return &details->saves[index];
    }
    return nullptr;
}

int IUIScene_StartGame::CheckCreativeReturned(void* context, int, C4JStorage::EMessageResult result)
{
    IUIScene_StartGame* scene = static_cast<IUIScene_StartGame*>(context);
    if (result == C4JStorage::EMessageResult_Accept)
    {
        if (scene->m_levelGenerationOptions != NULL)
        {
            scene->m_saveCorrupt = false;
            LoadDataComplete(scene);
        }
        else if (scene->m_customGame && !scene->m_launchData.mJoinMiniGame)
        {
            SAVE_INFO* save = scene->FindSelectedSave();
            if (save)
            {
                LOG_INFO(kWorldFlowLog, "event=save_load_requested filename=%s", save->filename);
                if (gStorage->LoadSaveData(save, LoadSaveDataReturned, scene) == C4JStorage::ESaveGame_Load)
                    return 0;
            }
            const char* reason = save ? "storage_busy" : "save_not_found";
            LOG_WARN(kWorldFlowLog, "event=save_load_rejected filename=%s reason=%s", scene->m_saveFilename.c_str(),
                     reason);
            scene->m_actionPending = false;
            int button = IDS_CONFIRM_OK;
            wchar_t missing[] = L"The selected world is no longer available.";
            wchar_t busy[] = L"Save storage is busy. Try again.";
            gConsoleUIController.RequestAlertMessage(IDS_LOAD, -1, &button, 1, scene->m_playerId, nullptr, nullptr,
                                                     save ? busy : missing, true);
        }
        else
        {
            scene->CheckPermissionsAndContinue(true);
        }
    }
    else
    {
        scene->m_actionPending = false;
    }
    return 0;
}

void IUIScene_StartGame::LaunchGame()
{
    int parameters[2];
    parameters[0] = IDS_CONFIRM_OK;
    parameters[1] = IDS_CONFIRM_CANCEL;
    if (!m_isCreative)
    {
        if (m_state62C)
        {
            gConsoleUIController.RequestAlertMessage(IDS_TITLE_START_GAME, 0x7BC65289, parameters, 2, m_playerId,
                                                     CheckCreativeReturned, this, NULL, true);
            return;
        }
        if (m_state62B)
        {
            gConsoleUIController.RequestAlertMessage(IDS_TITLE_START_GAME, IDS_CONFIRM_START_SAVEDINCREATIVE,
                                                     parameters, 2, m_playerId, CheckCreativeReturned, this, NULL,
                                                     true);
            return;
        }
    }
    else
    {
        if (!m_state62B || m_state62C)
        {
            gConsoleUIController.RequestAlertMessage(IDS_TITLE_START_GAME, IDS_CONFIRM_START_CREATIVE, parameters, 2,
                                                     m_playerId, CheckCreativeReturned, this, NULL, true);
            return;
        }
    }
    if (m_launchData.mFlatWorld && !m_state62B)
    {
        gConsoleUIController.RequestAlertMessage(IDS_TITLE_START_GAME, -0x6C429A80, parameters, 2, m_playerId,
                                                 CheckCreativeReturned, this, NULL, true);
        return;
    }
    if (m_launchData.mHostPrivileges)
    {
        gConsoleUIController.RequestAlertMessage(IDS_TITLE_START_GAME, 0x020D77D5, parameters, 2, m_playerId,
                                                 CheckCreativeReturned, this, NULL, true);
        return;
    }
    CheckCreativeReturned(this, m_playerId, C4JStorage::EMessageResult_Accept);
}

int IUIScene_StartGame::getCurrentTextureSelectorIndex(int packId)
{
    if (m_texturePacks.empty())
    {
        return 0;
    }
    int result = 0;
    int count = Minecraft::GetInstance()->mTexturePackRepository->getTexturePackCount();
    int index;
    for (index = 0; index < count; ++index)
    {
        if (m_texturePacks[index].packId == packId)
        {
            result = index;
            break;
        }
    }
    return result;
}
