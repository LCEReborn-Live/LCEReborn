#include "game/ui/UIScene_FriendsMenu.hpp"

#if LCE_PLATFORM_PC && !LCE_PLATFORM_SWITCH

#include <cstdint>
#include <cstring>
#include <cwchar>

#include "game/client/audio/SoundEvents.hpp"
#include "game/core/CConsoleMinecraftApp.hpp"
#include "game/core/CMinecraftApp.hpp"
#include "game/core/ConsoleUIController.hpp"
#include "game/core/ExtraStrings.hpp"
#include "game/core/L10N.hpp"
#include "game/core/StringFormat.hpp"
#include "game/core/StringIds.hpp"
#include "game/core/System.hpp"
#include "game/minigame/EMiniGameId.hpp"
#include "game/network/CGameNetworkManager.hpp"
#include "game/network/CPlatformNetworkManager.hpp"
#include "game/ui/FJ_LoadCreateJoinMenu.hpp"
#include "game/ui/UIGroup.hpp"
#include "game/ui/UILayer.hpp"
#include "game/ui/UIString.hpp"
#include "game/ui/fuiFile.hpp"
#include "game/ui/fuiRenderNode.hpp"
#include "platform/CInput.hpp"

extern CConsoleMinecraftApp gApp;
extern CInput* g_pInput;
extern CPlatformNetworkManager* g_pPlatformNetworkManager;

namespace
{
const long long kStatusTimeMs = 8000;
const unsigned int kOnlineIdLength = 32;
const unsigned int kPasswordLength = 100;
std::string s_inviteSession;

std::wstring EscapeHtml(const std::wstring& text)
{
    std::wstring result;
    for (wchar_t c : text)
    {
        switch (c)
        {
        case L'&': result += L"&amp;"; break;
        case L'<': result += L"&lt;"; break;
        case L'>': result += L"&gt;"; break;
        case L'"': result += L"&quot;"; break;
        default: result += c; break;
        }
    }
    return result;
}

std::wstring ColourText(const wchar_t* colour, const std::wstring& text)
{
    return std::wstring(L"<font color=\"") + colour + L"\">" + text + L"</font>";
}

std::wstring Text(int id)
{
    return L10N::GetString(id);
}

std::wstring FormatText(int id, const std::wstring& value)
{
    std::wstring text = Text(id);
    const size_t at = text.find(L"%ls");
    if (at != std::wstring::npos)
        text.replace(at, 3, value);
    return text;
}

std::wstring GetProfileText(const std::wstring& status, const std::wstring& about)
{
    std::wstring text;
    if (!status.empty())
        text = ColourText(L"#55FFFF", EscapeHtml(status));
    std::wstring lines = EscapeHtml(about);
    for (size_t pos = lines.find(L'\n'); pos != std::wstring::npos; pos = lines.find(L'\n', pos + 4))
        lines.replace(pos, 1, L"<br>");
    if (!lines.empty())
    {
        if (!text.empty())
            text += L"<br>";
        text += ColourText(L"#AAAAAA", lines);
    }
    return text;
}

std::wstring ErrorText(PcNetwork::EError error, const std::wstring& detail)
{
    if (!detail.empty())
        return detail;
    switch (error)
    {
    case PcNetwork::eError_Unreachable: return Text(IDS_CONNECT_UNREACHABLE);
    case PcNetwork::eError_NotApproved: return Text(IDS_SIGN_IN_NOT_APPROVED);
    default: return Text(IDS_CONNECT_ERROR);
    }
}

std::wstring SignInErrorText()
{
    PcNetwork::EError error = PcNetwork::eError_None;
    const std::wstring detail = PcNetwork::GetSignInError(&error);
    return ErrorText(error, detail);
}

bool IsSigningIn()
{
    const PcNetwork::ESignInState state = PcNetwork::GetSignInState();
    return state == PcNetwork::eSignInState_Starting || state == PcNetwork::eSignInState_Waiting;
}

void SetTooltips(int playerId, int a, int b, int x, int y)
{
    gConsoleUIController.SetTooltips(playerId, a, b, x, y, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, false,
                                     false);
}
}

UIScene_FriendsMenu::UIScene_FriendsMenu(int playerId, void* data, UILayer* layer) : UIScene(playerId, layer)
{
    m_mode = static_cast<EMode>(reinterpret_cast<uintptr_t>(data));
    m_listCount = m_mode == eMode_Friends ? eControl_ListCount : 1;
    m_activeList = eControl_FriendsList;
    m_statusTime = 0;
    m_requestedText = eText_None;
    m_pendingText = eText_None;
    m_ignoreInput = false;
    m_focusChanged = false;
    m_addAccount = false;
    m_currentSessions = NULL;
    m_joinSceneData = JoinSceneData();
    for (int i = 0; i < eControl_ListCount; ++i)
        m_focus[i] = 0;

    initialiseMovie();
    PcNetwork::RequestSync();
    InitControls();
}

UIScene_FriendsMenu::~UIScene_FriendsMenu()
{
    DeleteSessions();
}

void UIScene_FriendsMenu::Open(int playerId, EMode mode)
{
    gConsoleUIController.NavigateToScene(playerId, EUIScene_FriendsMenu,
                                         reinterpret_cast<void*>(static_cast<uintptr_t>(mode)), EUILayer_Scene,
                                         EUIGroup_PlayerDefault);
}

void UIScene_FriendsMenu::OpenInvite(int playerId, const std::string& sessionId)
{
    s_inviteSession = sessionId;
    Open(playerId, eMode_Invites);
}

int UIScene_FriendsMenu::getSceneType()
{
    return EUIScene_FriendsMenu;
}

std::wstring UIScene_FriendsMenu::getMoviePath()
{
    switch (m_mode)
    {
    case eMode_Friends: return L"ConnectMenu";
    case eMode_SendInvites: return L"ConnectInviteMenu";
    default: return L"ConnectAccountMenu";
    }
}

UIControl* UIScene_FriendsMenu::GetMainPanel()
{
    return m_mode == eMode_Friends ? NULL : &m_controlMainPanel;
}

unsigned int UIScene_FriendsMenu::mapElementsAndNames()
{
    fuiRenderNode* root = m_movie->getRootNode();
    const auto map = [this](UIControl& control, fuiRenderNode* parent, const char* name) {
        control.setupControl(this, parent, std::string(name));
        m_controls.push_back(&control);
    };
    if (m_mode == eMode_Friends)
    {
        map(m_lists[eControl_FriendsList], root, "SavesList");
        map(m_lists[eControl_RequestsList], root, "JoinList");
        map(m_labelTitles[eControl_FriendsList], root, "SavesListTitle");
        map(m_labelTitles[eControl_RequestsList], root, "JoinListTitle");
        map(m_labelNoRequests, root, "NoGames");
        map(m_labelSidebar, root, "SidebarText");
        map(m_controlTimers[eControl_FriendsList], root, "SavesTimer");
        map(m_controlTimers[eControl_RequestsList], root, "JoinTimer");
        return 1;
    }
    map(m_labelTitles[eControl_FriendsList], root, "LoadGameTabTitle");
    map(m_controlMainPanel, root, "LoadGame");
    fuiRenderNode* panel = m_controlMainPanel.getFuiRenderNode();
    map(m_lists[eControl_FriendsList], panel, "LoadGameList");
    if (m_mode != eMode_SendInvites)
        map(m_labelSidebar, panel, "SidebarText");
    map(m_controlTimers[eControl_FriendsList], panel, "LoadGameTimer");
    return 1;
}

void UIScene_FriendsMenu::InitControls()
{
    for (int i = 0; i < m_listCount; ++i)
    {
        m_lists[i].init(i);
        m_controlTimers[i].setVisible(false);
        m_items[i].clear();
    }
    if (m_mode != eMode_SendInvites)
        m_labelSidebar.init(UIString(L""));
    m_sidebar.clear();
    m_title = GetTitle();
    m_labelTitles[eControl_FriendsList].init(UIString(m_title));

    if (m_mode == eMode_Friends)
    {
        m_labelTitles[eControl_RequestsList].init(UIString(Text(IDS_FRIEND_REQUESTS)));
        m_labelNoRequests.init(UIString(Text(IDS_NO_FRIEND_REQUESTS)));
        m_labelNoRequests.setVisible(false);
    }
    else
    {
        FJ_LoadCreateJoinMenu* movie = static_cast<FJ_LoadCreateJoinMenu*>(m_movie->getRootNode()->getFuiNode());
        movie->ShowSaveSizeBar(false);
        movie->SetActiveTab(0);
    }
    UpdateLists();
    gConsoleUIController.TouchBoxRebuild(this);
}

const UIScene_FriendsMenu::ListItem* UIScene_FriendsMenu::GetFocusedItem() const
{
    const std::vector<ListItem>& items = m_items[m_activeList];
    const int focus = m_focus[m_activeList];
    return focus >= 0 && focus < static_cast<int>(items.size()) ? &items[focus] : NULL;
}

void UIScene_FriendsMenu::updateTooltips()
{
    int a = -1;
    int x = -1;
    int y = -1;
    const ListItem* item = GetFocusedItem();
    const EItem type = item != NULL ? item->type : eItem_None;
    switch (type)
    {
    case eItem_None:
        break;
    case eItem_Friend:
        if (PcNetwork::IsHosting())
            a = IDS_TOOLTIPS_INVITE_FRIENDS;
        break;
    case eItem_Invite:
        a = IDS_TOOLTIPS_SELECT;
        x = IDS_TOOLTIPS_DECLINE;
        break;
    case eItem_Account:
        if (!IsCurrentAccount(item->onlineId))
            a = IDS_TOOLTIPS_SELECT;
        else if (!gApp.GetGameStarted())
            x = IDS_SIGN_OUT;
        break;
    default:
        a = IDS_TOOLTIPS_SELECT;
        break;
    }
    if (m_mode == eMode_Friends)
    {
        if (m_activeList == eControl_FriendsList)
            x = type == eItem_Friend ? IDS_FRIEND_OPTIONS : IDS_ACCOUNT_MANAGEMENT;
        if (PcNetwork::IsSignedIn())
            y = IDS_WORLD_INVITES;
    }
    SetTooltips(m_playerId, a, IDS_TOOLTIPS_BACK, x, y);
}

void UIScene_FriendsMenu::updateComponents()
{
    const bool inGame = gApp.GetGameStarted() != 0;
    m_layer->showComponent(m_playerId, EUIScene_Panorama, !inGame);
    if (inGame)
        m_layer->showComponent(m_playerId, EUIScene_MenuBackground, true);
    m_layer->showComponent(m_playerId, EUIScene_Logo, false);
}

void UIScene_FriendsMenu::handleGainFocus(bool navigatedBack)
{
    UIScene::handleGainFocus(navigatedBack);
    updateTooltips();
}

void UIScene_FriendsMenu::handleReload()
{
    InitControls();
}

void UIScene_FriendsMenu::handleDestroy()
{
    if (m_pendingText != eText_None)
        g_pInput->DestroyKeyboard();
}

void UIScene_FriendsMenu::handleFocusChange(int controlId, int childId)
{
    if (controlId < 0 || controlId >= m_listCount)
        return;
    m_activeList = controlId;
    m_focus[controlId] = childId;
    m_lists[controlId].updateChildFocus(childId);
    m_focusChanged = true;
}

void UIScene_FriendsMenu::handleInitFocus(int controlId, int childId)
{
    handleFocusChange(controlId, childId);
}

void UIScene_FriendsMenu::tick()
{
    UIScene::tick();
    if (m_requestedText != eText_None && m_pendingText == eText_None)
        RequestText(m_requestedText);
    UpdateLists();
    if (m_mode == eMode_Invites && !s_inviteSession.empty() && hasFocus(m_playerId))
    {
        const std::string session = s_inviteSession;
        s_inviteSession.clear();
        JoinSession(session);
    }
    if (m_focusChanged)
    {
        m_focusChanged = false;
        if (hasFocus(m_playerId))
            updateTooltips();
    }
}

bool UIScene_FriendsMenu::IsCurrentAccount(const std::wstring& onlineId) const
{
    return PcNetwork::IsSignedIn() && onlineId == PcNetwork::GetOnlineId();
}

std::wstring UIScene_FriendsMenu::GetAvatarTexture(const std::wstring& onlineId)
{
    const auto found = m_avatarTextures.find(onlineId);
    if (found != m_avatarTextures.end())
        return found->second;
    std::string image;
    if (!PcNetwork::GetAvatar(onlineId, &image) || image.empty())
        return L"";
    const std::wstring name = L"FriendHead_" + onlineId;
    unsigned char* data = new unsigned char[image.size()];
    std::memcpy(data, image.data(), image.size());
    registerSubstitutionTexture(name, data, static_cast<unsigned int>(image.size()), true);
    m_avatarTextures[onlineId] = name;
    return name;
}

UIScene_FriendsMenu::ListItem UIScene_FriendsMenu::MakeItem(EItem type, int labelId)
{
    ListItem item;
    item.type = type;
    item.label = Text(labelId);
    return item;
}

UIScene_FriendsMenu::ListItem UIScene_FriendsMenu::MakePlayer(EItem type, const std::wstring& onlineId)
{
    ListItem item;
    item.type = type;
    item.label = onlineId;
    item.onlineId = onlineId;
    item.icon = GetAvatarTexture(onlineId);
    return item;
}

void UIScene_FriendsMenu::UpdateLists()
{
    std::vector<ListItem> items[eControl_ListCount];
    std::vector<ListItem>& main = items[eControl_FriendsList];
    const bool signingIn = IsSigningIn();

    if (m_mode == eMode_Accounts)
    {
        if (signingIn)
        {
            m_addAccount = false;
            main.push_back(MakeItem(eItem_CancelSignIn, IDS_CONFIRM_CANCEL));
        }
        else if (m_addAccount)
        {
            main.push_back(MakeItem(eItem_SignInBrowser, IDS_SIGN_IN_BROWSER));
            main.push_back(MakeItem(eItem_SignInOnlineId, IDS_SIGN_IN_ONLINE_ID));
        }
        else
        {
            main.push_back(MakeItem(eItem_AddAccount, IDS_ADD_ACCOUNT));
            for (const PcNetwork::Account& account : PcNetwork::GetSavedAccounts())
                main.push_back(MakePlayer(eItem_Account, account.onlineId));
        }
    }
    else if (m_mode == eMode_Invites)
    {
        for (const PcNetwork::Invite& invite : PcNetwork::GetInvites())
        {
            ListItem item = MakePlayer(eItem_Invite, invite.from);
            item.inviteId = invite.id;
            item.sessionId = invite.sessionId;
            main.push_back(item);
        }
    }
    else if (signingIn)
    {
        main.push_back(MakeItem(eItem_CancelSignIn, IDS_CONFIRM_CANCEL));
    }
    else if (!PcNetwork::IsSignedIn())
    {
        main.push_back(MakeItem(eItem_SignInBrowser, IDS_SIGN_IN_BROWSER));
        if (m_mode == eMode_Friends)
            main.push_back(MakeItem(eItem_SignInOnlineId, IDS_SIGN_IN_ONLINE_ID));
    }
    else if (m_mode == eMode_SendInvites)
    {
        main.push_back(MakeItem(eItem_AddFriend, IDS_ADD_FRIEND));
        if (PcNetwork::IsHosting())
            AddFriends(main);
    }
    else
    {
        main.push_back(MakeItem(eItem_AddFriend, IDS_ADD_FRIEND));
        AddFriends(main);
        for (const PcNetwork::FriendRequest& request : PcNetwork::GetFriendRequests())
            items[eControl_RequestsList].push_back(MakePlayer(eItem_Request, request.onlineId));
    }

    for (int i = 0; i < m_listCount; ++i)
        UpdateList(i, items[i]);
    if (m_mode == eMode_Friends)
        m_labelNoRequests.setVisible(items[eControl_RequestsList].empty());
    UpdateTitle();
    UpdateSidebar();
}

void UIScene_FriendsMenu::AddFriends(std::vector<ListItem>& items)
{
    const std::vector<PcNetwork::Friend> friends = PcNetwork::GetFriends();
    for (int online = 1; online >= 0; --online)
        for (const PcNetwork::Friend& entry : friends)
            if (entry.online == (online == 1))
                items.push_back(MakePlayer(eItem_Friend, entry.onlineId));
}

void UIScene_FriendsMenu::UpdateList(int list, const std::vector<ListItem>& items)
{
    std::vector<ListItem>& current = m_items[list];
    bool rebuild = items.size() != current.size();
    for (size_t i = 0; i < items.size() && !rebuild; ++i)
        rebuild = items[i].type != current[i].type || items[i].onlineId != current[i].onlineId
                  || items[i].inviteId != current[i].inviteId;

    if (rebuild)
    {
        int selection = list == m_activeList ? m_focus[list] : 0;
        m_lists[list].clearList();
        for (const ListItem& item : items)
            m_lists[list].addItem(item.label, item.icon);
        if (selection >= static_cast<int>(items.size()))
            selection = static_cast<int>(items.size()) - 1;
        if (selection < 0)
            selection = 0;
        current = items;
        m_focus[list] = selection;
        if (list == m_activeList)
        {
            if (items.empty() && list != eControl_FriendsList)
            {
                m_activeList = eControl_FriendsList;
                m_focus[eControl_FriendsList] = 0;
                SetFocusToElement(eControl_FriendsList);
                m_lists[eControl_FriendsList].setCurrentSelection(0, false, true);
                m_lists[eControl_FriendsList].updateChildFocus(0);
            }
            else if (!items.empty())
            {
                m_lists[list].setCurrentSelection(selection, false, true);
                m_lists[list].updateChildFocus(selection);
            }
            if (hasFocus(m_playerId))
                updateTooltips();
        }
        gConsoleUIController.TouchBoxRebuild(this);
        return;
    }

    for (size_t i = 0; i < items.size(); ++i)
    {
        if (items[i].label != current[i].label)
            m_lists[list].setButtonLabel(static_cast<int>(i), items[i].label);
        if (items[i].icon != current[i].icon)
            m_lists[list].setTextureName(static_cast<int>(i), items[i].icon);
    }
    current = items;
}

std::wstring UIScene_FriendsMenu::GetTitle()
{
    switch (m_mode)
    {
    case eMode_Friends: return Text(IDS_FRIENDS);
    case eMode_Accounts: return Text(IDS_ACCOUNT_MANAGEMENT);
    case eMode_Invites: return Text(IDS_WORLD_INVITES);
    default: break;
    }
    if (IsSigningIn())
    {
        const std::wstring code = PcNetwork::GetSignInCode();
        return code.empty() ? Text(IDS_SIGNING_IN) : FormatText(IDS_SIGN_IN_CODE, code);
    }
    if (PcNetwork::IsSignedIn())
        return Text(PcNetwork::IsHosting() ? static_cast<int>(IDS_TOOLTIPS_INVITE_FRIENDS)
                                           : static_cast<int>(IDS_INVITE_HOST_ONLY));
    return Text(PcNetwork::GetSignInState() == PcNetwork::eSignInState_Failed ? IDS_SIGN_IN_FAILED : IDS_LCE_NETWORK);
}

void UIScene_FriendsMenu::UpdateTitle()
{
    const std::wstring title = GetTitle();
    if (title == m_title)
        return;
    m_title = title;
    m_labelTitles[eControl_FriendsList].setLabel(UIString(title), false, false);
}

std::wstring UIScene_FriendsMenu::GetSidebar()
{
    std::wstring title;
    std::wstring body;
    const std::wstring gap = L"<br><br>";
    const std::wstring host = ColourText(L"#55FFFF", EscapeHtml(PcNetwork::GetHostName()));
    const bool failed = PcNetwork::GetSignInState() == PcNetwork::eSignInState_Failed;
    const ListItem* item = GetFocusedItem();

    if (IsSigningIn())
    {
        const std::wstring code = PcNetwork::GetSignInCode();
        title = Text(IDS_SIGNING_IN);
        if (code.empty())
            body = Text(IDS_SIGNING_IN_TEXT);
        else
            body = Text(IDS_SIGN_IN_APPROVE_TEXT) + gap
                   + FormatText(IDS_SIGN_IN_CODE, L"<b>" + EscapeHtml(code) + L"</b>") + gap + host;
    }
    else if (m_mode == eMode_Accounts)
    {
        if (failed)
            body = Text(IDS_SIGN_IN_FAILED) + L"<br>" + EscapeHtml(SignInErrorText()) + gap;
        if (item == NULL || item->type == eItem_AddAccount)
        {
            title = Text(IDS_ADD_ACCOUNT);
            body += Text(IDS_ADD_ACCOUNT_TEXT) + gap + host;
        }
        else if (item->type == eItem_Account)
        {
            title = EscapeHtml(item->onlineId);
            for (const PcNetwork::Account& account : PcNetwork::GetSavedAccounts())
            {
                if (account.onlineId != item->onlineId)
                    continue;
                if (account.known)
                    body += (account.banned ? ColourText(L"#FF5555", Text(IDS_ACCOUNT_BANNED))
                                            : ColourText(L"#55FF55", Text(IDS_ACCOUNT_ACTIVE)))
                            + L"<br>";
                if (IsCurrentAccount(account.onlineId))
                    body += Text(IDS_ACCOUNT_CURRENT_TEXT);
                else
                    body += Text(gApp.GetGameStarted() ? IDS_ACCOUNT_SWITCH_INGAME_TEXT : IDS_ACCOUNT_SWITCH_TEXT);
                const std::wstring profile = GetProfileText(account.status, account.about);
                if (!profile.empty())
                    body += gap + profile;
                break;
            }
        }
        else
        {
            const bool browser = item->type == eItem_SignInBrowser;
            title = Text(browser ? IDS_SIGN_IN_BROWSER : IDS_SIGN_IN_ONLINE_ID);
            body += Text(browser ? IDS_SIGN_IN_BROWSER_TEXT : IDS_SIGN_IN_ONLINE_ID_TEXT) + gap + host;
        }
    }
    else if (m_mode == eMode_Invites)
    {
        if (item == NULL)
        {
            title = Text(IDS_NO_WORLD_INVITES_TITLE);
            body = Text(IDS_NO_WORLD_INVITES_TEXT);
        }
        else
        {
            title = EscapeHtml(item->onlineId);
            body = Text(IDS_WORLD_INVITE_TEXT);
            for (const PcNetwork::Invite& invite : PcNetwork::GetInvites())
            {
                if (invite.id != item->inviteId)
                    continue;
                if (!invite.title.empty())
                    body += L"<br>" + ColourText(L"#55FF55", EscapeHtml(invite.title));
                break;
            }
        }
    }
    else if (!PcNetwork::IsSignedIn())
    {
        if (failed)
        {
            title = Text(IDS_SIGN_IN_FAILED);
            body = EscapeHtml(SignInErrorText()) + gap;
        }
        else
        {
            title = Text(item != NULL && item->type == eItem_SignInBrowser ? IDS_SIGN_IN_BROWSER
                                                                          : IDS_SIGN_IN_ONLINE_ID);
        }
        body += Text(IDS_SIGN_IN_TEXT) + gap + host;
    }
    else if (m_activeList == eControl_FriendsList)
    {
        if (item == NULL || item->type == eItem_AddFriend)
        {
            title = Text(IDS_ADD_FRIEND);
            body = Text(IDS_ADD_FRIEND_TEXT);
        }
        else
        {
            title = EscapeHtml(item->onlineId);
            for (const PcNetwork::Friend& entry : PcNetwork::GetFriends())
            {
                if (entry.onlineId != item->onlineId)
                    continue;
                body = GetProfileText(entry.status, entry.about);
                if (!body.empty())
                    body += gap;
                if (!entry.online)
                {
                    body += ColourText(L"#FF5555", Text(IDS_FRIEND_OFFLINE));
                }
                else
                {
                    body += ColourText(L"#55FF55", Text(IDS_FRIEND_ONLINE));
                    const std::wstring& presence = entry.detail.empty() ? entry.activity : entry.detail;
                    if (!presence.empty())
                        body += L"<br>" + EscapeHtml(presence);
                }
                break;
            }
            if (PcNetwork::IsHosting())
            {
                int inviteText = IDS_INVITE_TEXT;
                switch (PcNetwork::GetInviteState(item->onlineId))
                {
                case PcNetwork::eInviteState_Sending: inviteText = IDS_INVITE_SENDING_TEXT; break;
                case PcNetwork::eInviteState_Sent: inviteText = IDS_INVITE_SENT_TEXT; break;
                case PcNetwork::eInviteState_Failed: inviteText = IDS_INVITE_FAILED_TEXT; break;
                default: break;
                }
                body += gap + Text(inviteText);
            }
        }
    }
    else if (item != NULL)
    {
        title = EscapeHtml(item->onlineId);
        body = Text(IDS_FRIEND_REQUEST_TEXT);
        for (const PcNetwork::FriendRequest& request : PcNetwork::GetFriendRequests())
        {
            if (request.onlineId != item->onlineId || request.mutuals.empty())
                continue;
            body += gap + Text(IDS_MUTUAL_FRIENDS) + L" ";
            for (size_t i = 0; i < request.mutuals.size(); ++i)
            {
                if (i > 0)
                    body += L", ";
                body += EscapeHtml(request.mutuals[i]);
            }
            break;
        }
    }

    std::wstring html;
    if (!m_status.empty() && System::processTimeInMilliSecs() - m_statusTime < kStatusTimeMs)
        html = EscapeHtml(m_status) + gap;
    return html + L"<font size=\"20\">" + title + L"</font>" + gap + body;
}

void UIScene_FriendsMenu::UpdateSidebar()
{
    if (m_mode == eMode_SendInvites)
        return;
    const std::wstring html = GetSidebar();
    if (html == m_sidebar)
        return;
    m_sidebar = html;
    m_labelSidebar.setLabel(UIString(html), true, true);
}

void UIScene_FriendsMenu::SetStatus(const std::wstring& status)
{
    m_status = status;
    m_statusTime = System::processTimeInMilliSecs();
    UpdateSidebar();
}

void UIScene_FriendsMenu::GetNotificationText(const PcNetwork::Notification& notification, std::wstring* title,
                                              std::wstring* desc)
{
    *desc = notification.onlineId;
    switch (notification.type)
    {
    case PcNetwork::eNotification_Invite:
        *title = Text(IDS_GAME_INVITE);
        break;
    case PcNetwork::eNotification_FriendRequest:
        *title = Text(IDS_FRIEND_REQUEST);
        break;
    case PcNetwork::eNotification_FriendRequestSent:
        *title = Text(IDS_FRIEND_REQUEST_SENT);
        break;
    case PcNetwork::eNotification_InviteSent:
        *title = Text(IDS_INVITE_SENT);
        break;
    case PcNetwork::eNotification_FriendRequestFailed:
        *title = Text(IDS_FRIEND_REQUEST_FAILED);
        *desc = ErrorText(notification.error, notification.detail);
        break;
    case PcNetwork::eNotification_InviteFailed:
        *title = Text(IDS_INVITE_FAILED);
        *desc = ErrorText(notification.error, notification.detail);
        break;
    }
}

void UIScene_FriendsMenu::ShowNotification(const PcNetwork::Notification& notification)
{
    const int groups[] = {EUIGroup_Fullscreen, EUIGroup_PlayerDefault};
    for (int group : groups)
    {
        UIScene* scene = gConsoleUIController.GetTopScene(0, EUILayer_Scene, static_cast<EUIGroup>(group));
        if (scene == NULL || scene->getSceneType() != EUIScene_FriendsMenu)
            continue;
        std::wstring title;
        std::wstring desc;
        GetNotificationText(notification, &title, &desc);
        static_cast<UIScene_FriendsMenu*>(scene)->SetStatus(title + L": " + desc);
        return;
    }
}

void* UIScene_FriendsMenu::CallbackContext()
{
    return reinterpret_cast<void*>(static_cast<uintptr_t>(GetCallbackUniqueId()));
}

UIScene_FriendsMenu* UIScene_FriendsMenu::FromContext(void* context)
{
    UIScene* scene =
        gConsoleUIController.GetSceneFromCallbackId(static_cast<unsigned int>(reinterpret_cast<uintptr_t>(context)));
    return scene != NULL && scene->getSceneType() == EUIScene_FriendsMenu ? static_cast<UIScene_FriendsMenu*>(scene)
                                                                         : NULL;
}

void UIScene_FriendsMenu::RequestText(EText text)
{
    int title = IDS_ADD_FRIEND;
    if (text == eText_OnlineId)
        title = IDS_ONLINE_ID;
    else if (text == eText_Password)
        title = IDS_PASSWORD;
    m_ignoreInput = true;
    m_requestedText = text;
    m_pendingText = text;
    if (g_pInput->RequestKeyboard(L10N::GetString(title), L"", m_playerId,
                                  text == eText_Password ? kPasswordLength : kOnlineIdLength, &KeyboardReturned,
                                  CallbackContext(), C_4JInput::EKeyboardMode_0)
        != 0)
        m_pendingText = eText_None;
    else
        m_requestedText = eText_None;
}

int UIScene_FriendsMenu::KeyboardReturned(void* context, bool accepted)
{
    gConsoleUIController.EnterCallbackIdCriticalSection();
    UIScene_FriendsMenu* scene = FromContext(context);
    if (scene != NULL)
        scene->TextReturned(accepted);
    gConsoleUIController.LeaveCallbackIdCriticalSection();
    return 0;
}

void UIScene_FriendsMenu::TextReturned(bool accepted)
{
    const EText type = m_pendingText;
    m_pendingText = eText_None;
    m_ignoreInput = false;

    wchar_t entered[128] = {};
    if (accepted)
        g_pInput->GetText(entered, 127);
    std::wstring text = entered;
    std::wmemset(entered, 0, 128);
    const size_t start = text.find_first_not_of(L" \t");
    const size_t end = text.find_last_not_of(L" \t");
    text = start == std::wstring::npos ? std::wstring() : text.substr(start, end - start + 1);

    if (type == eText_AddFriend && !text.empty())
    {
        PcNetwork::SendFriendRequest(text);
        SetStatus(FormatText(IDS_FRIEND_REQUEST_SENDING, text));
    }
    else if (type == eText_OnlineId && !text.empty())
    {
        m_pendingOnlineId = text;
        m_requestedText = eText_Password;
        m_ignoreInput = true;
    }
    else if (type == eText_Password)
    {
        if (!text.empty())
        {
            PcNetwork::BeginPasswordSignIn(m_pendingOnlineId, text);
            std::wmemset(&text[0], 0, text.size());
        }
        m_pendingOnlineId.clear();
    }
}

void UIScene_FriendsMenu::handleInput(int playerId, int action, bool repeat, bool pressed, bool released,
                                      bool& handled)
{
    if (m_ignoreInput)
        return;
    gConsoleUIController.AnimateKeyPress(m_playerId, action, repeat, pressed, released);
    switch (action)
    {
    case EControllerActions_MenuCancel:
        if (pressed)
        {
            if (m_addAccount)
            {
                m_addAccount = false;
                UpdateLists();
            }
            else
            {
                navigateBack();
            }
            handled = true;
        }
        break;
    case EControllerActions_MenuLeft:
    case EControllerActions_MenuRight:
        if (m_mode == eMode_Friends
            && (m_activeList != eControl_FriendsList || !m_items[eControl_RequestsList].empty()))
            sendInputToMovie(action, repeat, pressed, released);
        break;
    case EControllerActions_MenuX:
        if (pressed)
        {
            const ListItem* item = GetFocusedItem();
            if (m_mode == eMode_Accounts)
            {
                if (item != NULL && item->type == eItem_Account && IsCurrentAccount(item->onlineId)
                    && !gApp.GetGameStarted())
                {
                    gConsoleUIController.PlayUISFX(SoundEvents::UI_PRESS);
                    PcNetwork::SignOut();
                }
            }
            else if (m_mode == eMode_Friends && item != NULL && item->type == eItem_Friend)
            {
                gConsoleUIController.PlayUISFX(SoundEvents::UI_PRESS);
                ShowFriendOptions(item->onlineId);
            }
            else if (m_mode == eMode_Friends && m_activeList == eControl_FriendsList)
            {
                gConsoleUIController.PlayUISFX(SoundEvents::UI_PRESS);
                Open(m_playerId, eMode_Accounts);
            }
            else if (item != NULL && item->type == eItem_Invite)
            {
                gConsoleUIController.PlayUISFX(SoundEvents::UI_PRESS);
                PcNetwork::DeclineInvite(item->inviteId);
            }
            handled = true;
        }
        break;
    case EControllerActions_MenuY:
        if (pressed && !repeat && m_mode == eMode_Friends && PcNetwork::IsSignedIn())
        {
            gConsoleUIController.PlayUISFX(SoundEvents::UI_PRESS);
            Open(m_playerId, eMode_Invites);
            handled = true;
        }
        break;
    case EControllerActions_MenuOk:
    case EControllerActions_MenuUp:
    case EControllerActions_MenuDown:
    case EControllerActions_MenuPageUp:
    case EControllerActions_MenuPageDown:
        sendInputToMovie(action, repeat, pressed, released);
        break;
    default:
        break;
    }
}

void UIScene_FriendsMenu::handlePress(int controlId, int childId)
{
    if (m_ignoreInput || controlId < 0 || controlId >= m_listCount || childId < 0
        || childId >= static_cast<int>(m_items[controlId].size()))
        return;
    const ListItem item = m_items[controlId][childId];
    gConsoleUIController.PlayUISFX(SoundEvents::UI_PRESS);
    switch (item.type)
    {
    case eItem_SignInBrowser:
        PcNetwork::BeginSignIn();
        break;
    case eItem_SignInOnlineId:
        RequestText(eText_OnlineId);
        break;
    case eItem_CancelSignIn:
        PcNetwork::CancelSignIn();
        break;
    case eItem_AddFriend:
        RequestText(eText_AddFriend);
        break;
    case eItem_Friend:
        if (PcNetwork::IsHosting())
            PcNetwork::SendInvite(item.onlineId);
        break;
    case eItem_Request:
        ShowRequestOptions(item.onlineId);
        break;
    case eItem_Invite:
        JoinSession(item.sessionId);
        break;
    case eItem_AddAccount:
        m_addAccount = true;
        break;
    case eItem_Account:
        if (!gApp.GetGameStarted() && !IsCurrentAccount(item.onlineId))
            PcNetwork::SwitchAccount(item.onlineId);
        break;
    default:
        break;
    }
}

void UIScene_FriendsMenu::ShowRequestOptions(const std::wstring& onlineId)
{
    m_selectedOnlineId = onlineId;
    std::wstring text = onlineId + L"\n\n%ls";
    int buttons[] = {IDS_CONFIRM_CANCEL, IDS_TOOLTIPS_ACCEPT, IDS_BUTTON_DENY};
    gConsoleUIController.RequestAlertMessage(IDS_FRIEND_REQUEST, IDS_FRIEND_REQUEST_OPTIONS_TEXT, buttons, 3,
                                             m_playerId, &RequestOptionsReturned, CallbackContext(), &text[0], true);
}

int UIScene_FriendsMenu::RequestOptionsReturned(void* context, int, C4JStorage::EMessageResult result)
{
    UIScene_FriendsMenu* scene = FromContext(context);
    if (scene == NULL)
        return 0;
    if (result == C4JStorage::EMessageResult_Decline)
        PcNetwork::AnswerFriendRequest(scene->m_selectedOnlineId, true);
    else if (result == C4JStorage::EMessageResult_ThirdOption)
        PcNetwork::AnswerFriendRequest(scene->m_selectedOnlineId, false);
    return 0;
}

void UIScene_FriendsMenu::ShowFriendOptions(const std::wstring& onlineId)
{
    m_selectedOnlineId = onlineId;
    std::wstring text = onlineId + L"\n\n%ls";
    std::string sessionId;
    int buttons[] = {IDS_CONFIRM_CANCEL, IDS_REMOVE_FRIEND, IDS_JOIN_WORLD};
    gConsoleUIController.RequestAlertMessage(IDS_FRIEND_OPTIONS, IDS_FRIEND_OPTIONS_TEXT, buttons,
                                             GetFriendSession(onlineId, &sessionId) ? 3 : 2, m_playerId,
                                             &FriendOptionsReturned, CallbackContext(), &text[0], true);
}

int UIScene_FriendsMenu::FriendOptionsReturned(void* context, int, C4JStorage::EMessageResult result)
{
    UIScene_FriendsMenu* scene = FromContext(context);
    if (scene == NULL)
        return 0;
    if (result == C4JStorage::EMessageResult_Decline)
    {
        std::wstring text = scene->m_selectedOnlineId + L"\n\n%ls";
        int buttons[] = {IDS_CONFIRM_CANCEL, IDS_CONFIRM_OK};
        gConsoleUIController.RequestAlertMessage(IDS_REMOVE_FRIEND, IDS_REMOVE_FRIEND_TEXT, buttons, 2,
                                                 scene->m_playerId, &RemoveFriendReturned, context, &text[0], true);
    }
    else if (result == C4JStorage::EMessageResult_ThirdOption)
    {
        std::string sessionId;
        scene->GetFriendSession(scene->m_selectedOnlineId, &sessionId);
        scene->JoinSession(sessionId);
    }
    return 0;
}

int UIScene_FriendsMenu::RemoveFriendReturned(void* context, int, C4JStorage::EMessageResult result)
{
    UIScene_FriendsMenu* scene = FromContext(context);
    if (scene != NULL && result == C4JStorage::EMessageResult_Decline)
        PcNetwork::RemoveFriend(scene->m_selectedOnlineId);
    return 0;
}

bool UIScene_FriendsMenu::GetFriendSession(const std::wstring& onlineId, std::string* sessionId) const
{
    if (gApp.GetGameStarted())
        return false;
    for (const PcNetwork::Session& session : PcNetwork::GetSessions())
    {
        if (session.host != onlineId)
            continue;
        *sessionId = session.id;
        return true;
    }
    return false;
}

void UIScene_FriendsMenu::JoinSession(const std::string& sessionId)
{
    DeleteSessions();
    if (!sessionId.empty())
    {
        CGameNetworkManager::sInstance.ForceFriendsSessionRefresh();
        const unsigned int id = g_pPlatformNetworkManager->RememberServerAddress(PcNetwork::kAddressPrefix + sessionId);
        m_currentSessions = CGameNetworkManager::sInstance.GetSessionList(m_playerId, 1, false);
        for (FriendSessionInfo* session : *m_currentSessions)
        {
            if (session->m_sessionId != id)
                continue;
            m_joinSceneData.session = session;
            m_joinSceneData.userIndex = m_playerId;
            m_joinSceneData.miniGames = session->m_gameSessionData.m_miniGameId != eMiniGameId_Any;
            gConsoleUIController.NavigateToScene(m_playerId, EUIScene_JoinMenu, &m_joinSceneData, EUILayer_Scene,
                                                 EUIGroup_PlayerDefault);
            return;
        }
    }
    int buttons[] = {IDS_CONFIRM_OK};
    gConsoleUIController.RequestErrorMessage(IDS_CONNECTION_FAILED, IDS_DISCONNECTED_SERVER_QUIT, buttons, 1,
                                             m_playerId, NULL, NULL, NULL, true);
}

void UIScene_FriendsMenu::DeleteSessions()
{
    if (m_currentSessions == NULL)
        return;
    for (FriendSessionInfo* session : *m_currentSessions)
    {
        delete[] session->m_displayName;
        delete session;
    }
    delete m_currentSessions;
    m_currentSessions = NULL;
}

#endif
