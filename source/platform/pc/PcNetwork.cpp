#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <shellapi.h>
#include <wincrypt.h>
#include <winhttp.h>

#include "platform/pc/PcNetwork.hpp"

#include <algorithm>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <deque>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <mutex>
#include <set>
#include <thread>
#include <utility>

#include "platform/pc/Log.hpp"
#include "platform/pc/PcJson.hpp"

namespace PcNetwork
{
namespace
{
const Logger sLog("Network");

const unsigned long long kSyncInterval = 5000;
const unsigned long long kSignInInterval = 2000;
const unsigned long long kSignInLifetime = 10 * 60 * 1000;
const unsigned long long kInviteLifetime = 10 * 60 * 1000;
const unsigned long long kRelayTimeout = 5000;
const unsigned long long kControlTimeout = 35000;
const unsigned long long kRelayRetry = 2000;
const unsigned long long kJoinTimeout = 20000;
const unsigned long long kProfileInterval = 60000;
const size_t kMaxResponse = 4 * 1024 * 1024;
const size_t kMaxLine = 256;
const size_t kMaxAvatarFetches = 16;
const size_t kMaxTitle = 64;
const size_t kMaxDetail = 128;
const unsigned int kMaxSmallStat = 0xffff;

const int kAchievementIds[] = {
    0,  1,  2,  3,  4,  5,  6,  7,  8,  9,  10, 11, 12, 13, 14, 15, 16, 17, 18, 19, -1, -1, 20,
    21, 22, -1, 24, 25, -1, 26, 27, 28, 29, 30, 31, 32, 33, 34, 35, 36, 37, 38, 39, 40, 41, 42,
    43, 44, 45, 46, 47, 48, 49, 50, -1, -1, -1, -1, -1, -1, 51, 52, 53, 54, 55, 56, 57, 58, 59,
    60, 61, 62, 63, 64, 65, 66, 67, 74, 70, 72, 69, 73, 71, 68, 75, 76, 77, 78, 79, 80, 81,
};

struct SavedAccount
{
    std::string token;
    std::wstring onlineId;
    std::string xuid;
    std::string avatar;
    std::wstring about;
    std::wstring status;
    bool banned = false;
    bool known = false;
    unsigned long long refreshed = 0;
};

struct InviteStatus
{
    EInviteState state = eInviteState_None;
    unsigned long long tick = 0;
};

struct State
{
    std::mutex lock;
    std::mutex joinLock;
    std::condition_variable wakeSignal;
    bool wake = false;
    std::atomic<bool> running{false};
    std::thread syncThread;
    HINTERNET http = NULL;

    std::string url;
    std::wstring host;
    INTERNET_PORT port = 0;
    bool secure = false;
    int relayPort = 0;
    std::filesystem::path accountPath;

    std::string token;
    std::wstring onlineId;
    std::wstring presence;
    ESignInState signInState = eSignInState_SignedOut;
    std::wstring signInCode;
    std::wstring signInError;
    EError signInErrorType = eError_None;
    std::atomic<unsigned int> signInAttempt{0};
    std::vector<SavedAccount> accounts;

    std::vector<Friend> friends;
    std::vector<FriendRequest> requests;
    std::vector<Invite> invites;
    std::vector<Session> sessions;
    std::set<std::string> seenInvites;
    std::set<std::wstring> seenRequests;
    std::deque<Notification> notifications;
    std::map<std::wstring, std::string> avatarPaths;
    std::map<std::string, std::string> avatarImages;
    std::map<std::wstring, InviteStatus> inviteStates;

    bool hosting = false;
    HostInfo hostInfo;
    std::string hostToken;
    std::atomic<unsigned int> hostSession{0};
    unsigned int publishedSession = 0;
    std::vector<SOCKET> guests;

    std::vector<int> achievements;
    std::vector<int> sentAchievements;
    std::map<std::pair<int, int>, std::vector<unsigned int>> scores;
    std::map<std::string, std::string> tickets;
};

State& S()
{
    static State* state = new State;
    return *state;
}

typedef std::lock_guard<std::mutex> Guard;

unsigned long long Now()
{
    return GetTickCount64();
}

std::wstring ToWide(const std::string& text)
{
    const int length = MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), NULL, 0);
    std::wstring result(length > 0 ? length : 0, L'\0');
    if (length > 0)
        MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), &result[0], length);
    return result;
}

std::string ToUtf8(const std::wstring& text)
{
    const int length =
        WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), NULL, 0, NULL, NULL);
    std::string result(length > 0 ? length : 0, '\0');
    if (length > 0)
        WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), &result[0], length, NULL, NULL);
    return result;
}

std::wstring Shorten(const std::wstring& text, size_t length)
{
    std::wstring result = text.substr(0, length);
    if (!result.empty() && result.back() >= 0xd800 && result.back() < 0xdc00)
        result.pop_back();
    return result;
}

const JsonValue& Field(const JsonValue& value, const wchar_t* name)
{
    static const JsonValue empty;
    const auto found = value.members.find(name);
    return found == value.members.end() ? empty : found->second;
}

std::wstring Text(const JsonValue& value)
{
    return value.type == JsonValue::String ? value.text : std::wstring();
}

std::string Narrow(const JsonValue& value)
{
    return ToUtf8(Text(value));
}

bool Flag(const JsonValue& value)
{
    return value.type == JsonValue::Boolean && value.text == L"true";
}

unsigned int Number(const JsonValue& value)
{
    if (value.type != JsonValue::Number || value.text.empty()
        || value.text.find_first_not_of(L"0123456789") != std::wstring::npos)
        return 0;
    const unsigned long long number = std::wcstoull(value.text.c_str(), NULL, 10);
    return number <= 0xffffffffULL ? static_cast<unsigned int>(number) : 0xffffffffU;
}

std::string Quote(const std::string& text)
{
    return PcJsonQuote(ToWide(text));
}

const char* Bool(bool value)
{
    return value ? "true" : "false";
}

void Wake()
{
    State& s = S();
    {
        Guard guard(s.lock);
        s.wake = true;
    }
    s.wakeSignal.notify_all();
}

void SaveAccounts()
{
    State& s = S();
    if (s.accounts.empty())
    {
        std::error_code error;
        std::filesystem::remove(s.accountPath, error);
        return;
    }
    std::string text = "{\"url\":" + Quote(s.url) + ",\"token\":" + Quote(s.token)
        + ",\"onlineId\":" + PcJsonQuote(s.onlineId) + ",\"accounts\":[";
    for (size_t index = 0; index < s.accounts.size(); ++index)
    {
        const SavedAccount& account = s.accounts[index];
        text += std::string(index > 0 ? "," : "") + "{\"token\":" + Quote(account.token)
            + ",\"onlineId\":" + PcJsonQuote(account.onlineId) + ",\"xuid\":" + Quote(account.xuid) + "}";
    }
    text += "]}";

    DATA_BLOB input = {static_cast<DWORD>(text.size()), reinterpret_cast<BYTE*>(&text[0])};
    DATA_BLOB output = {};
    const bool sealed =
        CryptProtectData(&input, NULL, NULL, NULL, NULL, CRYPTPROTECT_UI_FORBIDDEN, &output) != FALSE;
    SecureZeroMemory(&text[0], text.size());
    if (!sealed)
    {
        LOG_WARN(sLog, "The sign in could not be saved (%lu)", GetLastError());
        return;
    }
    std::filesystem::path temporary = s.accountPath;
    temporary += ".tmp";
    std::ofstream file(temporary, std::ios::binary | std::ios::trunc);
    file.write(reinterpret_cast<const char*>(output.pbData), output.cbData);
    file.close();
    LocalFree(output.pbData);
    std::error_code error;
    if (!file.fail())
        std::filesystem::rename(temporary, s.accountPath, error);
    if (file.fail() || error)
        LOG_WARN(sLog, "The sign in could not be saved");
}

void LoadAccounts()
{
    State& s = S();
    std::ifstream file(s.accountPath, std::ios::binary);
    if (!file)
        return;
    std::string data((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
    if (data.empty() || data.size() > 256 * 1024)
        return;

    DATA_BLOB input = {static_cast<DWORD>(data.size()), reinterpret_cast<BYTE*>(&data[0])};
    DATA_BLOB output = {};
    if (!CryptUnprotectData(&input, NULL, NULL, NULL, NULL, CRYPTPROTECT_UI_FORBIDDEN, &output))
        return;
    std::string text(reinterpret_cast<const char*>(output.pbData), output.cbData);
    SecureZeroMemory(output.pbData, output.cbData);
    LocalFree(output.pbData);

    JsonValue saved;
    if (!PcJsonParse(text, saved) || Narrow(Field(saved, L"url")) != s.url)
        return;
    for (const JsonValue& entry : Field(saved, L"accounts").items)
    {
        SavedAccount account;
        account.token = Narrow(Field(entry, L"token"));
        account.onlineId = Text(Field(entry, L"onlineId"));
        account.xuid = Narrow(Field(entry, L"xuid"));
        if (!account.token.empty() && !account.onlineId.empty())
            s.accounts.push_back(account);
    }
    const std::string token = Narrow(Field(saved, L"token"));
    for (const SavedAccount& account : s.accounts)
    {
        if (account.token != token)
            continue;
        s.token = account.token;
        s.onlineId = account.onlineId;
        s.signInState = eSignInState_SignedIn;
    }
}

void ResetAccountState()
{
    State& s = S();
    s.friends.clear();
    s.requests.clear();
    s.invites.clear();
    s.sessions.clear();
    s.seenInvites.clear();
    s.seenRequests.clear();
    s.inviteStates.clear();
    s.avatarPaths.clear();
    s.notifications.clear();
    s.hostToken.clear();
    s.publishedSession = 0;
    s.sentAchievements.clear();
    s.scores.clear();
    s.tickets.clear();
}

SavedAccount* FindAccount(const std::string& token)
{
    for (SavedAccount& account : S().accounts)
        if (account.token == token)
            return &account;
    return NULL;
}

void ReadAccount(SavedAccount& account, const JsonValue& me, bool banned)
{
    const std::wstring onlineId = Text(Field(me, L"onlineId"));
    if (!onlineId.empty())
        account.onlineId = onlineId;
    const std::string xuid = Narrow(Field(me, L"xuid"));
    if (!xuid.empty())
        account.xuid = xuid;
    account.avatar = Narrow(Field(me, L"avatar"));
    account.about = Text(Field(me, L"about"));
    account.status = Text(Field(me, L"status"));
    account.banned = banned || Flag(Field(me, L"banned"));
    account.known = true;
    account.refreshed = Now();
}

void UseAccount(const SavedAccount& chosen)
{
    State& s = S();
    const SavedAccount account = chosen;
    for (size_t index = 0; index < s.accounts.size(); ++index)
    {
        if (s.accounts[index].onlineId == account.onlineId
            || (!account.xuid.empty() && s.accounts[index].xuid == account.xuid))
        {
            s.accounts.erase(s.accounts.begin() + index);
            break;
        }
    }
    s.accounts.insert(s.accounts.begin(), account);
    if (s.token != account.token)
        ResetAccountState();
    s.token = account.token;
    s.onlineId = account.onlineId;
    s.signInState = eSignInState_SignedIn;
    SaveAccounts();
}

void ClearAccount(const std::string& token)
{
    State& s = S();
    Guard guard(s.lock);
    if (s.token == token)
    {
        s.token.clear();
        s.onlineId.clear();
        s.signInState = eSignInState_SignedOut;
        ResetAccountState();
    }
    for (size_t index = 0; index < s.accounts.size(); ++index)
    {
        if (s.accounts[index].token == token)
        {
            s.accounts.erase(s.accounts.begin() + index);
            break;
        }
    }
    SaveAccounts();
}

std::string GetToken()
{
    State& s = S();
    Guard guard(s.lock);
    return s.token;
}

int SendRequest(const wchar_t* verb, const std::string& path, const std::string* body, const std::string& token,
                std::string* response)
{
    State& s = S();
    if (s.http == NULL)
        return 0;
    HINTERNET connection = WinHttpConnect(s.http, s.host.c_str(), s.port, 0);
    if (connection == NULL)
        return 0;

    int status = 0;
    HINTERNET request = WinHttpOpenRequest(connection, verb, ToWide(path).c_str(), NULL, WINHTTP_NO_REFERER,
                                           WINHTTP_DEFAULT_ACCEPT_TYPES, s.secure ? WINHTTP_FLAG_SECURE : 0);
    if (request != NULL)
    {
        DWORD redirects = WINHTTP_OPTION_REDIRECT_POLICY_NEVER;
        WinHttpSetOption(request, WINHTTP_OPTION_REDIRECT_POLICY, &redirects, sizeof(redirects));
        std::wstring headers;
        if (body != NULL)
            headers += L"Content-Type: application/json\r\n";
        if (!token.empty())
            headers += L"Authorization: Bearer " + ToWide(token) + L"\r\n";
        const DWORD size = body != NULL ? static_cast<DWORD>(body->size()) : 0;
        if (WinHttpSendRequest(request, headers.empty() ? WINHTTP_NO_ADDITIONAL_HEADERS : headers.c_str(),
                               static_cast<DWORD>(headers.size()),
                               body != NULL ? const_cast<char*>(body->data()) : WINHTTP_NO_REQUEST_DATA, size, size, 0)
            && WinHttpReceiveResponse(request, NULL))
        {
            DWORD code = 0;
            DWORD codeSize = sizeof(code);
            WinHttpQueryHeaders(request, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                                WINHTTP_HEADER_NAME_BY_INDEX, &code, &codeSize, WINHTTP_NO_HEADER_INDEX);
            std::string text;
            char buffer[8192];
            DWORD read = 0;
            bool complete = false;
            while (text.size() < kMaxResponse && WinHttpReadData(request, buffer, sizeof(buffer), &read))
            {
                if (read == 0)
                {
                    complete = true;
                    break;
                }
                text.append(buffer, read);
            }
            if (complete)
            {
                status = static_cast<int>(code);
                if (response != NULL)
                    response->swap(text);
            }
        }
        else
        {
            LOG_DEBUG(sLog, "%s failed (%lu)", path.c_str(), GetLastError());
        }
        WinHttpCloseHandle(request);
    }
    WinHttpCloseHandle(connection);
    return status;
}

int Post(const std::string& path, const std::string& body, const std::string& token, JsonValue* response)
{
    std::string text;
    const int status = SendRequest(L"POST", "/api/game" + path, &body, token, &text);
    if (response != NULL && !PcJsonParse(text, *response))
        *response = JsonValue();
    return status;
}

std::wstring ErrorMessage(const JsonValue& response)
{
    return Text(Field(Field(response, L"error"), L"message"));
}

EError ErrorType(int status)
{
    return status == 0 ? eError_Unreachable : eError_Failed;
}

bool WaitWhile(const std::function<bool()>& current, unsigned long long milliseconds)
{
    const unsigned long long start = Now();
    while (S().running && current())
    {
        if (Now() - start >= milliseconds)
            return true;
        Sleep(50);
    }
    return false;
}

SOCKET ConnectRelay(const std::function<bool()>& current)
{
    State& s = S();
    int port = 0;
    {
        Guard guard(s.lock);
        port = s.relayPort;
    }
    if (port <= 0)
        return INVALID_SOCKET;

    addrinfo hints = {};
    addrinfo* addresses = NULL;
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    hints.ai_protocol = IPPROTO_TCP;
    if (getaddrinfo(ToUtf8(s.host).c_str(), std::to_string(port).c_str(), &hints, &addresses) != 0)
        return INVALID_SOCKET;

    SOCKET result = INVALID_SOCKET;
    for (addrinfo* address = addresses; address != NULL && result == INVALID_SOCKET; address = address->ai_next)
    {
        const SOCKET candidate = socket(address->ai_family, address->ai_socktype, address->ai_protocol);
        if (candidate == INVALID_SOCKET)
            continue;
        u_long nonBlocking = 1;
        ioctlsocket(candidate, FIONBIO, &nonBlocking);
        bool connected = connect(candidate, address->ai_addr, static_cast<int>(address->ai_addrlen)) == 0;
        if (!connected && WSAGetLastError() == WSAEWOULDBLOCK)
        {
            const unsigned long long start = Now();
            while (s.running && current() && Now() - start < kRelayTimeout)
            {
                fd_set writable;
                fd_set failed;
                FD_ZERO(&writable);
                FD_ZERO(&failed);
                FD_SET(candidate, &writable);
                FD_SET(candidate, &failed);
                timeval wait = {0, 100000};
                if (select(0, NULL, &writable, &failed, &wait) != 0)
                {
                    connected = FD_ISSET(candidate, &writable) != 0;
                    break;
                }
            }
        }
        if (!connected)
        {
            closesocket(candidate);
            continue;
        }
        nonBlocking = 0;
        ioctlsocket(candidate, FIONBIO, &nonBlocking);
        const int enabled = 1;
        setsockopt(candidate, IPPROTO_TCP, TCP_NODELAY, reinterpret_cast<const char*>(&enabled), sizeof(enabled));
        setsockopt(candidate, SOL_SOCKET, SO_KEEPALIVE, reinterpret_cast<const char*>(&enabled), sizeof(enabled));
        result = candidate;
    }
    freeaddrinfo(addresses);
    return result;
}

bool SendLine(SOCKET handle, const std::string& line)
{
    const std::string text = line + "\n";
    size_t offset = 0;
    while (offset < text.size())
    {
        const int sent = send(handle, text.data() + offset, static_cast<int>(text.size() - offset), 0);
        if (sent <= 0)
            return false;
        offset += static_cast<size_t>(sent);
    }
    return true;
}

bool ReadLine(SOCKET handle, std::string* line, unsigned long long timeout, const std::function<bool()>& current)
{
    line->clear();
    const unsigned long long start = Now();
    while (S().running && current() && Now() - start < timeout)
    {
        fd_set readable;
        FD_ZERO(&readable);
        FD_SET(handle, &readable);
        timeval wait = {0, 100000};
        const int ready = select(0, &readable, NULL, NULL, &wait);
        if (ready == SOCKET_ERROR)
            return false;
        if (ready == 0)
            continue;
        char value = 0;
        if (recv(handle, &value, 1, 0) != 1)
            return false;
        if (value == '\n')
            return true;
        if (value != '\r')
            line->push_back(value);
        if (line->size() > kMaxLine)
            return false;
    }
    return false;
}

void AcceptGuest(unsigned int session, std::string id)
{
    State& s = S();
    const std::function<bool()> current = [&s, session] { return s.hostSession == session; };
    const SOCKET handle = ConnectRelay(current);
    if (handle == INVALID_SOCKET)
        return;
    std::string line;
    if (SendLine(handle, "ACCEPT " + id) && ReadLine(handle, &line, kRelayTimeout, current) && line == "OK")
    {
        Guard guard(s.lock);
        if (s.hosting && s.hostSession == session)
        {
            s.guests.push_back(handle);
            return;
        }
    }
    closesocket(handle);
}

void HostLoop(unsigned int session)
{
    State& s = S();
    const std::function<bool()> current = [&s, session] { return s.hostSession == session; };
    while (s.running && current())
    {
        std::string token;
        {
            Guard guard(s.lock);
            token = s.hostToken;
        }
        if (token.empty())
        {
            Sleep(100);
            continue;
        }
        const SOCKET control = ConnectRelay(current);
        if (control != INVALID_SOCKET)
        {
            std::string line;
            if (SendLine(control, "HOST " + token) && ReadLine(control, &line, kRelayTimeout, current) && line == "OK")
            {
                LOG_INFO(sLog, "Friends can join over the relay");
                while (ReadLine(control, &line, kControlTimeout, current))
                {
                    if (line == "PING")
                    {
                        if (!SendLine(control, "PONG"))
                            break;
                    }
                    else if (line.compare(0, 5, "JOIN ") == 0)
                    {
                        const size_t split = line.find(' ', 5);
                        const std::string id =
                            line.substr(5, split == std::string::npos ? std::string::npos : split - 5);
                        std::thread(AcceptGuest, session, token + " " + id).detach();
                    }
                }
            }
            closesocket(control);
        }
        WaitWhile(current, kRelayRetry);
    }
}

SOCKET ConnectTicket(const std::string& ticket, const std::function<bool()>& current)
{
    const SOCKET relay = ConnectRelay(current);
    if (relay == INVALID_SOCKET)
        return INVALID_SOCKET;
    std::string line;
    if (!SendLine(relay, "CONNECT " + ticket) || !ReadLine(relay, &line, kJoinTimeout, current) || line != "OK")
    {
        LOG_WARN(sLog, "The relay did not reach the host: %s", line.c_str());
        closesocket(relay);
        return INVALID_SOCKET;
    }
    return relay;
}

SOCKET OpenSession(const std::string& sessionId, const std::function<bool()>& current)
{
    std::string saved;
    {
        State& s = S();
        Guard guard(s.lock);
        const auto found = s.tickets.find(sessionId);
        if (found != s.tickets.end())
            saved = found->second;
        s.tickets.erase(sessionId);
    }
    if (!saved.empty())
    {
        const SOCKET relay = ConnectTicket(saved, current);
        if (relay != INVALID_SOCKET)
        {
            Guard guard(S().lock);
            S().tickets[sessionId] = saved;
            return relay;
        }
        if (!current())
            return INVALID_SOCKET;
    }

    const std::string token = GetToken();
    if (token.empty())
        return INVALID_SOCKET;
    std::string inviteId;
    {
        State& s = S();
        Guard guard(s.lock);
        for (const Invite& invite : s.invites)
            if (invite.sessionId == sessionId)
                inviteId = invite.id;
    }

    JsonValue response;
    int status = 0;
    if (!inviteId.empty())
        status = Post("/invites/" + inviteId + "/accept", "{}", token, &response);
    if (status != 200)
        status = Post("/join", "{\"sessionId\":" + Quote(sessionId) + "}", token, &response);
    const std::string ticket = status == 200 ? Narrow(Field(response, L"ticket")) : std::string();
    if (ticket.empty())
    {
        LOG_WARN(sLog, "Not allowed to join the game (%d)", status);
        return INVALID_SOCKET;
    }

    {
        Guard guard(S().lock);
        if (S().token == token)
            S().tickets[sessionId] = ticket;
    }
    return ConnectTicket(ticket, current);
}

void RunAction(std::string path, std::string body, int notification, std::wstring onlineId)
{
    const std::string token = GetToken();
    if (token.empty())
        return;
    std::thread([path, body, token, notification, onlineId] {
        State& s = S();
        JsonValue response;
        const int status = Post(path, body, token, &response);
        if (notification >= 0)
        {
            Guard guard(s.lock);
            if (s.token == token)
            {
                Notification result;
                result.onlineId = onlineId;
                result.type = status == 200 ? eNotification_FriendRequestSent : eNotification_FriendRequestFailed;
                if (status != 200)
                {
                    result.detail = ErrorMessage(response);
                    result.error = ErrorType(status);
                }
                s.notifications.push_back(result);
            }
        }
        Wake();
    }).detach();
}

std::string OnlineIdBody(const std::wstring& onlineId)
{
    return "{\"onlineId\":" + PcJsonQuote(onlineId) + "}";
}

bool StartSignIn()
{
    State& s = S();
    Guard guard(s.lock);
    if (!s.running || s.signInState == eSignInState_Starting || s.signInState == eSignInState_Waiting)
        return false;
    s.signInState = eSignInState_Starting;
    s.signInCode.clear();
    s.signInError.clear();
    s.signInErrorType = eError_None;
    return true;
}

void FailSignIn(unsigned int attempt, const std::wstring& message, EError error)
{
    State& s = S();
    Guard guard(s.lock);
    if (s.signInAttempt != attempt)
        return;
    s.signInState = eSignInState_Failed;
    s.signInCode.clear();
    s.signInError = message;
    s.signInErrorType = error;
}

void FinishSignIn(unsigned int attempt, const SavedAccount& account)
{
    State& s = S();
    Guard guard(s.lock);
    if (s.signInAttempt != attempt)
        return;
    s.signInCode.clear();
    UseAccount(account);
}

void BrowserSignIn(unsigned int attempt)
{
    State& s = S();
    JsonValue response;
    const int status = Post("/link/start", "{\"deviceName\":\"Minecraft\"}", "", &response);
    const std::wstring linkId = status == 201 ? Text(Field(response, L"linkId")) : std::wstring();
    const std::wstring secret = Text(Field(response, L"pollSecret"));
    const std::wstring code = Text(Field(response, L"code"));
    const std::wstring verifyUrl = Text(Field(response, L"verifyUrl"));
    const bool web = verifyUrl.compare(0, 8, L"https://") == 0 || verifyUrl.compare(0, 7, L"http://") == 0;
    if (linkId.empty() || secret.empty() || code.empty() || !web)
    {
        FailSignIn(attempt, L"", eError_Unreachable);
        return;
    }
    {
        Guard guard(s.lock);
        if (s.signInAttempt != attempt)
            return;
        s.signInState = eSignInState_Waiting;
        s.signInCode = code;
    }
    ShellExecuteW(NULL, L"open", verifyUrl.c_str(), NULL, NULL, SW_SHOWNORMAL);

    SavedAccount account;
    const std::string body = "{\"linkId\":" + PcJsonQuote(linkId) + ",\"pollSecret\":" + PcJsonQuote(secret) + "}";
    const unsigned long long start = Now();
    while (Now() - start < kSignInLifetime
           && WaitWhile([&s, attempt] { return s.signInAttempt == attempt; }, kSignInInterval))
    {
        JsonValue poll;
        const int pollStatus = Post("/link/poll", body, "", &poll);
        if (pollStatus == 0 || pollStatus == 429 || pollStatus >= 500)
            continue;
        const std::wstring linkStatus = Text(Field(poll, L"status"));
        if (linkStatus == L"pending")
            continue;
        if (linkStatus == L"approved")
        {
            account.token = Narrow(Field(poll, L"token"));
            ReadAccount(account, Field(poll, L"me"), false);
        }
        break;
    }
    if (account.token.empty() || account.onlineId.empty())
        FailSignIn(attempt, L"", eError_NotApproved);
    else
        FinishSignIn(attempt, account);
    Wake();
}

void PasswordSignIn(unsigned int attempt, std::string body)
{
    JsonValue response;
    const int status = Post("/login", body, "", &response);
    SecureZeroMemory(&body[0], body.size());
    SavedAccount account;
    if (status == 200)
    {
        account.token = Narrow(Field(response, L"token"));
        ReadAccount(account, Field(response, L"me"), false);
    }
    if (account.token.empty() || account.onlineId.empty())
        FailSignIn(attempt, ErrorMessage(response), ErrorType(status));
    else
        FinishSignIn(attempt, account);
    Wake();
}

std::string SessionBody(const HostInfo& info)
{
    return "{\"title\":" + PcJsonQuote(Shorten(info.title, kMaxTitle)) + ",\"kind\":\""
        + (info.miniGame ? "minigame" : "world") + "\",\"inviteOnly\":" + Bool(info.inviteOnly)
        + ",\"friendsOfFriends\":" + Bool(info.friendsOfFriends) + ",\"publicMatch\":" + Bool(info.publicMatch)
        + ",\"joinable\":" + Bool(info.joinable) + ",\"players\":" + std::to_string(std::min(info.players, 255u))
        + ",\"maxPlayers\":" + std::to_string(std::min(std::max(info.maxPlayers, 1u), 255u))
        + ",\"netVersion\":" + std::to_string(kSessionVersion) + ",\"hostSettings\":"
        + std::to_string(info.hostSettings) + ",\"texturePack\":" + std::to_string(info.texturePack)
        + ",\"subTexturePack\":" + std::to_string(info.subTexturePack) + "}";
}

void ApplySync(const std::string& token, const JsonValue& response, bool published, unsigned int session,
               std::vector<Notification>* fresh)
{
    State& s = S();
    std::map<std::wstring, std::string> avatars;
    const JsonValue& me = Field(response, L"me");
    if (me.type == JsonValue::Object)
        avatars[Text(Field(me, L"onlineId"))] = Narrow(Field(me, L"avatar"));

    std::vector<Friend> friends;
    for (const JsonValue& entry : Field(response, L"friends").items)
    {
        const JsonValue& presence = Field(entry, L"presence");
        Friend info;
        info.onlineId = Text(Field(entry, L"onlineId"));
        info.activity = Text(Field(presence, L"activity"));
        info.detail = Text(Field(presence, L"detail"));
        info.about = Text(Field(entry, L"about"));
        info.status = Text(Field(entry, L"status"));
        info.online = Flag(Field(presence, L"online"));
        avatars[info.onlineId] = Narrow(Field(entry, L"avatar"));
        friends.push_back(info);
    }
    std::vector<FriendRequest> requests;
    for (const JsonValue& entry : Field(response, L"requests").items)
    {
        FriendRequest info;
        info.onlineId = Text(Field(entry, L"onlineId"));
        for (const JsonValue& mutual : Field(entry, L"mutuals").items)
            info.mutuals.push_back(Text(mutual));
        avatars[info.onlineId] = Narrow(Field(entry, L"avatar"));
        requests.push_back(info);
    }
    std::vector<Invite> invites;
    for (const JsonValue& entry : Field(response, L"invites").items)
    {
        Invite info;
        info.id = Narrow(Field(entry, L"id"));
        info.sessionId = Narrow(Field(entry, L"sessionId"));
        info.from = Text(Field(entry, L"from"));
        info.title = Text(Field(entry, L"title"));
        invites.push_back(info);
    }
    std::vector<Session> sessions;
    for (const JsonValue& entry : Field(response, L"sessions").items)
    {
        if (Number(Field(entry, L"netVersion")) != kSessionVersion)
            continue;
        Session info;
        info.id = Narrow(Field(entry, L"id"));
        info.host = Text(Field(entry, L"host"));
        info.title = Text(Field(entry, L"title"));
        info.miniGame = Text(Field(entry, L"kind")) == L"minigame";
        info.publicMatch = Flag(Field(entry, L"publicMatch"));
        info.known = Text(Field(entry, L"reason")) != L"public";
        info.players = Number(Field(entry, L"players"));
        info.maxPlayers = Number(Field(entry, L"maxPlayers"));
        info.hostSettings = Number(Field(entry, L"hostSettings"));
        info.texturePack = Number(Field(entry, L"texturePack"));
        info.subTexturePack = Number(Field(entry, L"subTexturePack"));
        sessions.push_back(info);
    }

    Guard guard(s.lock);
    if (s.token != token)
        return;
    SavedAccount* account = FindAccount(token);
    if (account != NULL && me.type == JsonValue::Object)
    {
        const std::string xuid = account->xuid;
        ReadAccount(*account, me, Field(response, L"ban").type == JsonValue::Object);
        if (account->xuid != xuid || account->onlineId != s.onlineId)
        {
            s.onlineId = account->onlineId;
            SaveAccounts();
        }
    }
    s.friends.swap(friends);
    s.requests.swap(requests);
    s.invites.swap(invites);
    s.sessions.swap(sessions);
    s.relayPort = static_cast<int>(Number(Field(response, L"relayPort")));
    s.avatarPaths.swap(avatars);
    for (const SavedAccount& saved : s.accounts)
        if (!saved.avatar.empty())
            s.avatarPaths[saved.onlineId] = saved.avatar;
    for (const Invite& invite : s.invites)
    {
        if (!s.seenInvites.insert(invite.id).second)
            continue;
        Notification notification;
        notification.type = eNotification_Invite;
        notification.onlineId = invite.from;
        notification.detail = invite.title;
        fresh->push_back(notification);
    }
    for (const FriendRequest& request : s.requests)
    {
        if (!s.seenRequests.insert(request.onlineId).second)
            continue;
        Notification notification;
        notification.type = eNotification_FriendRequest;
        notification.onlineId = request.onlineId;
        fresh->push_back(notification);
    }
    s.publishedSession = published ? session : 0;
    if (published && s.hostSession == session)
        s.hostToken = Narrow(Field(Field(response, L"hosting"), L"hostToken"));
}

void FetchAvatars()
{
    State& s = S();
    std::vector<std::string> missing;
    {
        Guard guard(s.lock);
        for (const auto& entry : s.avatarPaths)
            if (missing.size() < kMaxAvatarFetches && !entry.second.empty() && entry.second[0] == '/'
                && s.avatarImages.count(entry.second) == 0
                && std::find(missing.begin(), missing.end(), entry.second) == missing.end())
                missing.push_back(entry.second);
    }
    for (size_t index = 0; index < missing.size() && s.running; ++index)
    {
        std::string image;
        const int status = SendRequest(L"GET", missing[index] + "/64.png", NULL, "", &image);
        if (status != 200 && status != 404)
            continue;
        Guard guard(s.lock);
        s.avatarImages[missing[index]] = status == 200 ? image : std::string();
    }
}

void SendProgress(const std::string& token)
{
    State& s = S();
    std::vector<int> achievements;
    std::map<std::pair<int, int>, std::vector<unsigned int>> scores;
    {
        Guard guard(s.lock);
        if (s.token != token)
            return;
        if (s.achievements != s.sentAchievements)
            achievements = s.achievements;
        while (!s.scores.empty() && scores.size() < 16)
        {
            scores.insert(*s.scores.begin());
            s.scores.erase(s.scores.begin());
        }
    }
    if (!achievements.empty())
    {
        std::string body = "{\"ids\":[";
        for (size_t index = 0; index < achievements.size(); ++index)
            body += (index > 0 ? "," : "") + std::to_string(achievements[index]);
        const int status = Post("/achievements", body + "]}", token, NULL);
        if (status != 0 && status != 429 && status < 500)
        {
            Guard guard(s.lock);
            if (s.token == token)
                s.sentAchievements = achievements;
        }
    }
    if (!scores.empty())
    {
        std::string body = "{\"scores\":[";
        for (auto score = scores.begin(); score != scores.end(); ++score)
        {
            body += std::string(score == scores.begin() ? "" : ",") + "{\"board\":"
                + std::to_string(score->first.first) + ",\"difficulty\":" + std::to_string(score->first.second)
                + ",\"values\":[";
            for (size_t index = 0; index < score->second.size(); ++index)
                body += (index > 0 ? "," : "") + std::to_string(score->second[index]);
            body += "]}";
        }
        const int status = Post("/leaderboards/submit", body + "]}", token, NULL);
        if (status == 0 || status == 429 || status >= 500)
        {
            Guard guard(s.lock);
            if (s.token == token)
                s.scores.insert(scores.begin(), scores.end());
        }
        else if (status != 200)
        {
            LOG_WARN(sLog, "The leaderboard scores were refused (%d)", status);
        }
    }
}

void RefreshProfiles(const std::string& token)
{
    State& s = S();
    std::vector<std::string> stale;
    {
        Guard guard(s.lock);
        for (const SavedAccount& account : s.accounts)
            if (account.token != token && (account.refreshed == 0 || Now() - account.refreshed > kProfileInterval))
                stale.push_back(account.token);
    }
    for (size_t index = 0; index < stale.size() && s.running; ++index)
    {
        JsonValue profile;
        const int status = Post("/profile", "{}", stale[index], &profile);
        Guard guard(s.lock);
        SavedAccount* account = FindAccount(stale[index]);
        if (account == NULL)
            continue;
        account->refreshed = Now();
        if (status != 200 || Field(profile, L"me").type != JsonValue::Object)
            continue;
        const std::wstring onlineId = account->onlineId;
        ReadAccount(*account, Field(profile, L"me"), Field(profile, L"ban").type == JsonValue::Object);
        if (account->onlineId != onlineId)
            SaveAccounts();
    }
}

void SyncLoop()
{
    State& s = S();
    while (s.running)
    {
        bool again = false;
        const std::string token = GetToken();
        if (!token.empty())
        {
            std::string body;
            bool publish = false;
            unsigned int session = 0;
            {
                Guard guard(s.lock);
                session = s.hostSession;
                publish = s.hosting && (s.publishedSession == 0 || s.publishedSession == session);
                body = "{\"activity\":\"Minecraft\",\"detail\":" + PcJsonQuote(Shorten(s.presence, kMaxDetail))
                    + ",\"session\":" + (publish ? SessionBody(s.hostInfo) : std::string("null")) + "}";
            }
            JsonValue response;
            const int status = Post("/sync", body, token, &response);
            if (status == 401)
            {
                LOG_WARN(sLog, "The saved sign in is no longer valid");
                ClearAccount(token);
            }
            else if (status == 200 && response.type == JsonValue::Object)
            {
                std::vector<Notification> fresh;
                ApplySync(token, response, publish, session, &fresh);
                FetchAvatars();
                SendProgress(token);
                Guard guard(s.lock);
                if (s.token == token)
                    s.notifications.insert(s.notifications.end(), fresh.begin(), fresh.end());
                again = s.hosting && s.publishedSession != s.hostSession;
            }
            else
            {
                Guard guard(s.lock);
                s.sessions.clear();
            }
        }
        RefreshProfiles(token);

        std::unique_lock<std::mutex> lock(s.lock);
        s.wakeSignal.wait_for(lock, std::chrono::milliseconds(again ? 50 : kSyncInterval),
                              [&s] { return s.wake || !s.running; });
        s.wake = false;
    }

    std::string token;
    {
        Guard guard(s.lock);
        if (s.publishedSession != 0)
            token = s.token;
    }
    if (!token.empty())
        Post("/sync", "{\"activity\":\"\",\"detail\":\"\",\"session\":null}", token, NULL);
}
}

bool HostInfo::operator==(const HostInfo& other) const
{
    return title == other.title && miniGame == other.miniGame && inviteOnly == other.inviteOnly
        && friendsOfFriends == other.friendsOfFriends && publicMatch == other.publicMatch
        && joinable == other.joinable && players == other.players && maxPlayers == other.maxPlayers
        && hostSettings == other.hostSettings && texturePack == other.texturePack
        && subTexturePack == other.subTexturePack;
}

void Start(const std::string& url, const std::string& accountFile)
{
    State& s = S();
    if (s.running)
        return;
    WSADATA data;
    if (WSAStartup(MAKEWORD(2, 2), &data) != 0)
        return;

    const std::wstring wide = ToWide(url);
    wchar_t host[256] = {};
    URL_COMPONENTS parts = {};
    parts.dwStructSize = sizeof(parts);
    parts.lpszHostName = host;
    parts.dwHostNameLength = 256;
    if (!WinHttpCrackUrl(wide.c_str(), 0, 0, &parts))
    {
        LOG_WARN(sLog, "%s is not a valid address", url.c_str());
        return;
    }
    s.url = url;
    s.host = host;
    s.port = parts.nPort;
    s.secure = parts.nScheme == INTERNET_SCHEME_HTTPS;
    s.accountPath = std::filesystem::u8path(accountFile);
    s.http = WinHttpOpen(L"Minecraft/1.0", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, WINHTTP_NO_PROXY_NAME,
                         WINHTTP_NO_PROXY_BYPASS, 0);
    if (s.http == NULL)
        return;
    WinHttpSetTimeouts(s.http, 5000, 5000, 10000, 10000);
    LoadAccounts();
    s.running = true;
    s.syncThread = std::thread(SyncLoop);
}

void Shutdown()
{
    State& s = S();
    if (!s.running)
        return;
    StopHosting();
    s.running = false;
    s.wakeSignal.notify_all();
    WaitForSingleObject(static_cast<HANDLE>(s.syncThread.native_handle()), 2000);
    s.syncThread.detach();
}

std::wstring GetHostName()
{
    return S().host;
}

void RequestSync()
{
    if (S().running)
        Wake();
}

void SetPresence(const std::wstring& detail)
{
    State& s = S();
    Guard guard(s.lock);
    s.presence = detail;
}

bool BeginSignIn()
{
    if (!StartSignIn())
        return false;
    std::thread(BrowserSignIn, ++S().signInAttempt).detach();
    return true;
}

bool BeginPasswordSignIn(const std::wstring& onlineId, const std::wstring& password)
{
    if (onlineId.empty() || password.empty() || !StartSignIn())
        return false;
    std::string body = "{\"onlineId\":" + PcJsonQuote(onlineId) + ",\"password\":" + PcJsonQuote(password)
        + ",\"deviceName\":\"Minecraft\"}";
    std::thread(PasswordSignIn, ++S().signInAttempt, std::move(body)).detach();
    return true;
}

void CancelSignIn()
{
    State& s = S();
    Guard guard(s.lock);
    if (s.signInState != eSignInState_Starting && s.signInState != eSignInState_Waiting
        && s.signInState != eSignInState_Failed)
        return;
    ++s.signInAttempt;
    s.signInState = s.token.empty() ? eSignInState_SignedOut : eSignInState_SignedIn;
    s.signInCode.clear();
    s.signInError.clear();
    s.signInErrorType = eError_None;
}

void SignOut()
{
    const std::string token = GetToken();
    if (token.empty())
        return;
    RunAction("/logout", "{}", -1, L"");
    ClearAccount(token);
}

bool SwitchAccount(const std::wstring& onlineId)
{
    State& s = S();
    bool found = false;
    {
        Guard guard(s.lock);
        if (s.signInState == eSignInState_Starting || s.signInState == eSignInState_Waiting)
            return false;
        for (const SavedAccount& account : s.accounts)
        {
            if (account.onlineId != onlineId)
                continue;
            UseAccount(account);
            found = true;
            break;
        }
    }
    if (found)
        Wake();
    return found;
}

bool IsSignedIn()
{
    return !GetToken().empty();
}

ESignInState GetSignInState()
{
    State& s = S();
    Guard guard(s.lock);
    return s.signInState;
}

std::wstring GetSignInCode()
{
    State& s = S();
    Guard guard(s.lock);
    return s.signInCode;
}

std::wstring GetSignInError(EError* error)
{
    State& s = S();
    Guard guard(s.lock);
    *error = s.signInErrorType;
    return s.signInError;
}

std::wstring GetOnlineId()
{
    State& s = S();
    Guard guard(s.lock);
    return s.onlineId;
}

std::string GetPlayerUuid()
{
    State& s = S();
    Guard guard(s.lock);
    const SavedAccount* account = s.token.empty() ? NULL : FindAccount(s.token);
    if (account == NULL || account->xuid.size() != 18)
        return std::string();
    std::string digits = account->xuid.substr(2);
    for (char& digit : digits)
    {
        if (digit >= 'A' && digit <= 'F')
            digit = static_cast<char>(digit - 'A' + 'a');
        if (!((digit >= '0' && digit <= '9') || (digit >= 'a' && digit <= 'f')))
            return std::string();
    }
    return "4c43454e6574776b" + digits;
}

std::vector<Account> GetSavedAccounts()
{
    State& s = S();
    Guard guard(s.lock);
    std::vector<Account> result;
    for (const SavedAccount& saved : s.accounts)
    {
        Account account;
        account.onlineId = saved.onlineId;
        account.about = saved.about;
        account.status = saved.status;
        account.banned = saved.banned;
        account.known = saved.known;
        result.push_back(account);
    }
    return result;
}

std::vector<Friend> GetFriends()
{
    State& s = S();
    Guard guard(s.lock);
    return s.friends;
}

std::vector<FriendRequest> GetFriendRequests()
{
    State& s = S();
    Guard guard(s.lock);
    return s.requests;
}

std::vector<Invite> GetInvites()
{
    State& s = S();
    Guard guard(s.lock);
    return s.invites;
}

std::vector<Session> GetSessions()
{
    State& s = S();
    Guard guard(s.lock);
    return s.sessions;
}

bool GetAvatar(const std::wstring& onlineId, std::string* image)
{
    State& s = S();
    Guard guard(s.lock);
    const auto path = s.avatarPaths.find(onlineId);
    if (path == s.avatarPaths.end())
        return false;
    const auto found = s.avatarImages.find(path->second);
    if (found == s.avatarImages.end() || found->second.empty())
        return false;
    *image = found->second;
    return true;
}

void SendFriendRequest(const std::wstring& onlineId)
{
    if (!onlineId.empty())
        RunAction("/friends/request", OnlineIdBody(onlineId), eNotification_FriendRequestSent, onlineId);
}

void AnswerFriendRequest(const std::wstring& onlineId, bool accept)
{
    State& s = S();
    {
        Guard guard(s.lock);
        for (size_t index = 0; index < s.requests.size(); ++index)
        {
            if (s.requests[index].onlineId == onlineId)
            {
                s.requests.erase(s.requests.begin() + index);
                break;
            }
        }
    }
    RunAction(accept ? "/friends/accept" : "/friends/decline", OnlineIdBody(onlineId), -1, onlineId);
}

void RemoveFriend(const std::wstring& onlineId)
{
    State& s = S();
    {
        Guard guard(s.lock);
        for (size_t index = 0; index < s.friends.size(); ++index)
        {
            if (s.friends[index].onlineId == onlineId)
            {
                s.friends.erase(s.friends.begin() + index);
                break;
            }
        }
    }
    RunAction("/friends/remove", OnlineIdBody(onlineId), -1, onlineId);
}

void DeclineInvite(const std::string& id)
{
    State& s = S();
    {
        Guard guard(s.lock);
        for (size_t index = 0; index < s.invites.size(); ++index)
        {
            if (s.invites[index].id == id)
            {
                s.invites.erase(s.invites.begin() + index);
                break;
            }
        }
    }
    RunAction("/invites/" + id + "/decline", "{}", -1, L"");
}

bool PopNotification(Notification* notification)
{
    State& s = S();
    Guard guard(s.lock);
    if (s.notifications.empty())
        return false;
    *notification = s.notifications.front();
    s.notifications.pop_front();
    return true;
}

void TickHost(const HostInfo& info)
{
    State& s = S();
    if (!s.running)
        return;
    bool started = false;
    unsigned int session = 0;
    {
        Guard guard(s.lock);
        if (s.hosting && s.hostInfo == info)
            return;
        started = !s.hosting;
        s.hostInfo = info;
        if (started)
        {
            s.hosting = true;
            s.hostToken.clear();
            s.inviteStates.clear();
            session = ++s.hostSession;
        }
    }
    if (started)
        std::thread(HostLoop, session).detach();
    Wake();
}

void StopHosting()
{
    State& s = S();
    {
        Guard guard(s.lock);
        if (!s.hosting)
            return;
        s.hosting = false;
        s.hostToken.clear();
        s.inviteStates.clear();
        ++s.hostSession;
        for (const SOCKET guest : s.guests)
            closesocket(guest);
        s.guests.clear();
    }
    Wake();
}

bool IsHosting()
{
    State& s = S();
    Guard guard(s.lock);
    return s.hosting;
}

bool SendInvite(const std::wstring& onlineId)
{
    State& s = S();
    std::string token;
    unsigned int session = 0;
    {
        Guard guard(s.lock);
        if (!s.hosting || s.token.empty() || s.inviteStates[onlineId].state == eInviteState_Sending)
            return false;
        s.inviteStates[onlineId].state = eInviteState_Sending;
        token = s.token;
        session = s.hostSession;
    }
    std::thread([onlineId, token, session] {
        State& s = S();
        JsonValue response;
        const int status = Post("/invites", OnlineIdBody(onlineId), token, &response);
        Guard guard(s.lock);
        if (s.hostSession != session || s.token != token)
            return;
        InviteStatus& result = s.inviteStates[onlineId];
        result.state = status == 201 ? eInviteState_Sent : eInviteState_Failed;
        result.tick = Now();
        Notification notification;
        notification.onlineId = onlineId;
        notification.type = status == 201 ? eNotification_InviteSent : eNotification_InviteFailed;
        if (status != 201)
        {
            notification.detail = ErrorMessage(response);
            notification.error = ErrorType(status);
        }
        s.notifications.push_back(notification);
    }).detach();
    return true;
}

EInviteState GetInviteState(const std::wstring& onlineId)
{
    State& s = S();
    Guard guard(s.lock);
    const auto found = s.inviteStates.find(onlineId);
    if (found == s.inviteStates.end())
        return eInviteState_None;
    if (found->second.state == eInviteState_Sent && Now() - found->second.tick >= kInviteLifetime)
    {
        s.inviteStates.erase(found);
        return eInviteState_None;
    }
    return found->second.state;
}

bool TakeGuest(intptr_t* handle)
{
    State& s = S();
    Guard guard(s.lock);
    if (s.guests.empty())
        return false;
    *handle = static_cast<intptr_t>(s.guests.front());
    s.guests.erase(s.guests.begin());
    return true;
}

bool ConnectSession(const std::string& sessionId, const std::function<bool()>& cancelled, intptr_t* handle)
{
    struct Join
    {
        std::atomic<bool> stop{false};
        std::atomic<bool> done{false};
        SOCKET socket = INVALID_SOCKET;
    };
    const std::shared_ptr<Join> join = std::make_shared<Join>();
    std::thread([join, sessionId] {
        const SOCKET relay = OpenSession(sessionId, [join] { return !join->stop; });
        std::lock_guard<std::mutex> guard(S().joinLock);
        if (join->stop && relay != INVALID_SOCKET)
            closesocket(relay);
        else
            join->socket = relay;
        join->done = true;
    }).detach();
    while (!join->done && !cancelled())
        Sleep(20);
    std::lock_guard<std::mutex> guard(S().joinLock);
    join->stop = true;
    if (cancelled())
    {
        if (join->socket != INVALID_SOCKET)
            closesocket(join->socket);
        return false;
    }
    if (join->socket == INVALID_SOCKET)
        return false;
    *handle = static_cast<intptr_t>(join->socket);
    return true;
}
void SetAchievements(const std::vector<int>& unlocked)
{
    std::vector<int> ids;
    for (const int id : unlocked)
        if (id >= 0 && id < static_cast<int>(sizeof(kAchievementIds) / sizeof(kAchievementIds[0]))
            && kAchievementIds[id] >= 0)
            ids.push_back(kAchievementIds[id]);
    std::sort(ids.begin(), ids.end());
    State& s = S();
    Guard guard(s.lock);
    s.achievements.swap(ids);
}

void SubmitScores(const std::vector<Score>& scores)
{
    State& s = S();
    Guard guard(s.lock);
    if (s.token.empty())
        return;
    for (const Score& score : scores)
    {
        std::vector<unsigned int> values = score.values;
        bool any = false;
        for (unsigned int& value : values)
        {
            if (score.board != 0)
                value = std::min(value, kMaxSmallStat);
            any = any || value != 0;
        }
        if (any && (score.board != 3 || score.difficulty != 0))
            s.scores[std::make_pair(score.board, score.difficulty)] = values;
    }
}

std::shared_ptr<RankRequest> ReadRanks(int board, int difficulty, ERankFilter filter, unsigned int start,
                                       unsigned int count)
{
    static const char* const filters[] = {"friends", "me", "overall"};
    std::shared_ptr<RankRequest> request = std::make_shared<RankRequest>();
    const std::string token = GetToken();
    const auto read = [board, difficulty, token, request](ERankFilter readFilter, unsigned int readStart,
                                                          unsigned int readCount, std::vector<Rank>* ranks) {
        JsonValue response;
        const std::string body = "{\"board\":" + std::to_string(board) + ",\"difficulty\":"
            + std::to_string(difficulty) + ",\"filter\":\"" + filters[readFilter] + "\",\"start\":"
            + std::to_string(std::max(readStart, 1u)) + ",\"count\":"
            + std::to_string(std::min(std::max(readCount, 1u), 100u)) + "}";
        if (Post("/leaderboards/read", body, token, &response) != 200
            || Field(response, L"entries").type != JsonValue::Array)
            return false;
        for (const JsonValue& entry : Field(response, L"entries").items)
        {
            Rank rank;
            rank.onlineId = Text(Field(entry, L"onlineId"));
            rank.rank = Number(Field(entry, L"rank"));
            for (const JsonValue& value : Field(entry, L"values").items)
                rank.values.push_back(Number(value));
            ranks->push_back(rank);
        }
        request->total = Number(Field(response, L"total"));
        return true;
    };
    std::thread([filter, start, count, request, read] {
        std::vector<Rank> ranks;
        bool succeeded = read(filter, start, count, &ranks);
        if (succeeded && filter == eRankFilter_MyScore && !ranks.empty())
        {
            const unsigned int mine = ranks[0].rank;
            ranks.clear();
            succeeded = read(eRankFilter_Overall, mine > count / 2 ? mine - count / 2 : 1, count, &ranks);
        }
        request->ranks.swap(ranks);
        request->succeeded = succeeded;
        request->done = true;
    }).detach();
    return request;
}
}
#else
#include "platform/pc/PcNetwork.hpp"

namespace PcNetwork
{
bool HostInfo::operator==(const HostInfo&) const { return true; }
void Start(const std::string&, const std::string&) {}
void Shutdown() {}
std::wstring GetHostName() { return {}; }
void RequestSync() {}
void SetPresence(const std::wstring&) {}
bool BeginSignIn() { return false; }
bool BeginPasswordSignIn(const std::wstring&, const std::wstring&) { return false; }
void CancelSignIn() {}
void SignOut() {}
bool SwitchAccount(const std::wstring&) { return false; }
bool IsSignedIn() { return false; }
ESignInState GetSignInState() { return eSignInState_SignedOut; }
std::wstring GetSignInCode() { return {}; }
std::wstring GetSignInError(EError*) { return {}; }
std::wstring GetOnlineId() { return {}; }
std::string GetPlayerUuid() { return {}; }
std::vector<Account> GetSavedAccounts() { return {}; }
std::vector<Friend> GetFriends() { return {}; }
std::vector<FriendRequest> GetFriendRequests() { return {}; }
std::vector<Invite> GetInvites() { return {}; }
std::vector<Session> GetSessions() { return {}; }
bool GetAvatar(const std::wstring&, std::string*) { return false; }
void SendFriendRequest(const std::wstring&) {}
void AnswerFriendRequest(const std::wstring&, bool) {}
void RemoveFriend(const std::wstring&) {}
void DeclineInvite(const std::string&) {}
bool PopNotification(Notification*) { return false; }
void TickHost(const HostInfo&) {}
void StopHosting() {}
bool IsHosting() { return false; }
bool SendInvite(const std::wstring&) { return false; }
EInviteState GetInviteState(const std::wstring&) { return eInviteState_None; }
bool TakeGuest(intptr_t*) { return false; }
bool ConnectSession(const std::string&, const std::function<bool()>&, intptr_t*) { return false; }
void SetAchievements(const std::vector<int>&) {}
void SubmitScores(const std::vector<Score>&) {}
std::shared_ptr<RankRequest> ReadRanks(int, int, ERankFilter, unsigned int, unsigned int) { const std::shared_ptr<RankRequest> request = std::make_shared<RankRequest>(); request->done = true; return request; }
}
#endif
