#ifndef GAME_UI_UISCENE_FRIENDSMENU_HPP
#define GAME_UI_UISCENE_FRIENDSMENU_HPP

#include "platform/Platform.hpp"

#if LCE_PLATFORM_PC && !LCE_PLATFORM_SWITCH

#include <map>
#include <string>
#include <vector>

#include "game/core/IUIScene_LoadCreateJoin.hpp"
#include "game/ui/UIControl.hpp"
#include "game/ui/UIControl_HTMLLabel.hpp"
#include "game/ui/UIControl_Label.hpp"
#include "game/ui/UIControl_SaveList.hpp"
#include "game/ui/UIScene.hpp"
#include "platform/pc/PcNetwork.hpp"

class UILayer;
struct FriendSessionInfo;

class UIScene_FriendsMenu : public UIScene
{
public:
    enum EMode
    {
        eMode_Friends,
        eMode_Accounts,
        eMode_Invites,
        eMode_SendInvites
    };

    UIScene_FriendsMenu(int playerId, void* data, UILayer* layer);
    virtual ~UIScene_FriendsMenu();

    static void Open(int playerId, EMode mode);
    static void OpenInvite(int playerId, const std::string& sessionId);
    static void ShowNotification(const PcNetwork::Notification& notification);
    static void GetNotificationText(const PcNetwork::Notification& notification, std::wstring* title,
                                    std::wstring* desc);

    virtual int getSceneType();
    virtual unsigned int mapElementsAndNames();
    virtual std::wstring getMoviePath();
    virtual UIControl* GetMainPanel();
    virtual void tick();
    virtual void updateTooltips();
    virtual void updateComponents();
    virtual void handleGainFocus(bool navigatedBack);
    virtual void handleReload();
    virtual void handleDestroy();
    virtual void handleFocusChange(int controlId, int childId);
    virtual void handleInitFocus(int controlId, int childId);
    virtual void handleInput(int playerId, int action, bool repeat, bool pressed, bool released, bool& handled);
    virtual void handlePress(int controlId, int childId);

private:
    enum EControls
    {
        eControl_FriendsList,
        eControl_RequestsList,
        eControl_ListCount
    };

    enum EItem
    {
        eItem_None,
        eItem_SignInBrowser,
        eItem_SignInOnlineId,
        eItem_CancelSignIn,
        eItem_AddFriend,
        eItem_Friend,
        eItem_Request,
        eItem_Invite,
        eItem_Account,
        eItem_AddAccount
    };

    enum EText
    {
        eText_None,
        eText_AddFriend,
        eText_OnlineId,
        eText_Password
    };

    struct ListItem
    {
        EItem type = eItem_None;
        std::wstring label;
        std::wstring onlineId;
        std::wstring icon;
        std::string inviteId;
        std::string sessionId;
    };

    static ListItem MakeItem(EItem type, int labelId);
    ListItem MakePlayer(EItem type, const std::wstring& onlineId);
    void InitControls();
    void UpdateLists();
    void UpdateList(int list, const std::vector<ListItem>& items);
    std::wstring GetTitle();
    void UpdateTitle();
    std::wstring GetSidebar();
    void UpdateSidebar();
    const ListItem* GetFocusedItem() const;
    bool IsCurrentAccount(const std::wstring& onlineId) const;
    std::wstring GetAvatarTexture(const std::wstring& onlineId);
    void AddFriends(std::vector<ListItem>& items);
    void SetStatus(const std::wstring& status);
    void RequestText(EText text);
    void TextReturned(bool accepted);
    void ShowRequestOptions(const std::wstring& onlineId);
    void ShowFriendOptions(const std::wstring& onlineId);
    bool GetFriendSession(const std::wstring& onlineId, std::string* sessionId) const;
    void JoinSession(const std::string& sessionId);
    void DeleteSessions();
    void* CallbackContext();
    static UIScene_FriendsMenu* FromContext(void* context);
    static int KeyboardReturned(void* context, bool accepted);
    static int RequestOptionsReturned(void* context, int pad, C4JStorage::EMessageResult result);
    static int FriendOptionsReturned(void* context, int pad, C4JStorage::EMessageResult result);
    static int RemoveFriendReturned(void* context, int pad, C4JStorage::EMessageResult result);

    UIControl_SaveList m_lists[eControl_ListCount];
    UIControl_Label m_labelTitles[eControl_ListCount];
    UIControl_Label m_labelNoRequests;
    UIControl_HTMLLabel m_labelSidebar;
    UIControl m_controlTimers[eControl_ListCount];
    UIControl m_controlMainPanel;

    EMode m_mode;
    int m_listCount;
    int m_activeList;
    int m_focus[eControl_ListCount];
    std::vector<ListItem> m_items[eControl_ListCount];
    std::wstring m_title;
    std::wstring m_sidebar;
    std::wstring m_status;
    long long m_statusTime;
    EText m_requestedText;
    EText m_pendingText;
    std::wstring m_pendingOnlineId;
    std::wstring m_selectedOnlineId;
    bool m_ignoreInput;
    bool m_focusChanged;
    bool m_addAccount;
    std::map<std::wstring, std::wstring> m_avatarTextures;
    std::vector<FriendSessionInfo*>* m_currentSessions;
    JoinSceneData m_joinSceneData;
};

#endif

#endif
