#ifndef PLATFORM_PC_PCNETWORK_HPP
#define PLATFORM_PC_PCNETWORK_HPP

#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace PcNetwork
{
const unsigned int kSessionVersion = 0x8881;
const char* const kAddressPrefix = "relay:";

enum ESignInState
{
    eSignInState_SignedOut,
    eSignInState_Starting,
    eSignInState_Waiting,
    eSignInState_SignedIn,
    eSignInState_Failed
};

enum EError
{
    eError_None,
    eError_Unreachable,
    eError_Failed,
    eError_NotApproved
};

enum EInviteState
{
    eInviteState_None,
    eInviteState_Sending,
    eInviteState_Sent,
    eInviteState_Failed
};

enum ENotification
{
    eNotification_Invite,
    eNotification_FriendRequest,
    eNotification_FriendRequestSent,
    eNotification_FriendRequestFailed,
    eNotification_InviteSent,
    eNotification_InviteFailed
};

enum ERankFilter
{
    eRankFilter_Friends,
    eRankFilter_MyScore,
    eRankFilter_Overall
};

struct Friend
{
    std::wstring onlineId;
    std::wstring activity;
    std::wstring detail;
    std::wstring about;
    std::wstring status;
    bool online = false;
};

struct FriendRequest
{
    std::wstring onlineId;
    std::vector<std::wstring> mutuals;
};

struct Invite
{
    std::string id;
    std::string sessionId;
    std::wstring from;
    std::wstring title;
};

struct Session
{
    std::string id;
    std::wstring host;
    std::wstring title;
    bool miniGame = false;
    bool publicMatch = false;
    bool known = false;
    unsigned int players = 0;
    unsigned int maxPlayers = 0;
    unsigned int hostSettings = 0;
    unsigned int texturePack = 0;
    unsigned int subTexturePack = 0;
};

struct Account
{
    std::wstring onlineId;
    std::wstring about;
    std::wstring status;
    bool banned = false;
    bool known = false;
};

struct Notification
{
    ENotification type = eNotification_Invite;
    std::wstring onlineId;
    std::wstring detail;
    EError error = eError_None;
};

struct HostInfo
{
    std::wstring title;
    bool miniGame = false;
    bool inviteOnly = false;
    bool friendsOfFriends = false;
    bool publicMatch = false;
    bool joinable = false;
    unsigned int players = 1;
    unsigned int maxPlayers = 1;
    unsigned int hostSettings = 0;
    unsigned int texturePack = 0;
    unsigned int subTexturePack = 0;

    bool operator==(const HostInfo& other) const;
};

struct Score
{
    int board = 0;
    int difficulty = 0;
    std::vector<unsigned int> values;
};

struct Rank
{
    std::wstring onlineId;
    unsigned int rank = 0;
    std::vector<unsigned int> values;
};

struct RankRequest
{
    std::atomic<bool> done{false};
    std::atomic<bool> cancelled{false};
    bool succeeded = false;
    unsigned int total = 0;
    std::vector<Rank> ranks;
};

void Start(const std::string& url, const std::string& accountFile);
void Shutdown();
std::wstring GetHostName();
void RequestSync();
void SetPresence(const std::wstring& detail);

bool BeginSignIn();
bool BeginPasswordSignIn(const std::wstring& onlineId, const std::wstring& password);
void CancelSignIn();
void SignOut();
bool SwitchAccount(const std::wstring& onlineId);
bool IsSignedIn();
ESignInState GetSignInState();
std::wstring GetSignInCode();
std::wstring GetSignInError(EError* error);
std::wstring GetOnlineId();
std::string GetPlayerUuid();
std::vector<Account> GetSavedAccounts();

std::vector<Friend> GetFriends();
std::vector<FriendRequest> GetFriendRequests();
std::vector<Invite> GetInvites();
std::vector<Session> GetSessions();
bool GetAvatar(const std::wstring& onlineId, std::string* image);
void SendFriendRequest(const std::wstring& onlineId);
void AnswerFriendRequest(const std::wstring& onlineId, bool accept);
void RemoveFriend(const std::wstring& onlineId);
void DeclineInvite(const std::string& id);
bool PopNotification(Notification* notification);

void TickHost(const HostInfo& info);
void StopHosting();
bool IsHosting();
bool SendInvite(const std::wstring& onlineId);
EInviteState GetInviteState(const std::wstring& onlineId);
bool TakeGuest(intptr_t* handle);
bool ConnectSession(const std::string& sessionId, const std::function<bool()>& cancelled, intptr_t* handle);

void SetAchievements(const std::vector<int>& unlocked);
void SubmitScores(const std::vector<Score>& scores);
std::shared_ptr<RankRequest> ReadRanks(int board, int difficulty, ERankFilter filter, unsigned int start,
                                       unsigned int count);
}

#endif
