#ifndef PLATFORM_WIIU_LIVESIGNIN_HPP
#define PLATFORM_WIIU_LIVESIGNIN_HPP

#include <functional>
#include <string>

namespace WiiULiveSignIn
{
enum class Status { Idle, Starting, Waiting, SignedIn, Denied, Expired, Failed, Restoring };

void Init();
void Shutdown();
#if LCE_PLATFORM_SWITCH
std::string AccountName();
#endif
void RestoreSavedSession();
void Start();
void Cancel();
Status Update();
void TickPresence(bool playing, unsigned int miniGame = 0);
const std::string& UserCode();
const std::string& Username();
std::wstring ErrorDetail();
bool IsSignedIn();
std::string PlayerUuid();
// Supplemental relay seed; Wii U TLS also requires fresh IOS random bytes.
std::string RelaySeed(const std::string& nonce);
// The callback runs on the game thread. A null body selects GET.
bool RequestApi(const char* path, const char* body,
                const std::function<void(long, const std::string&)>& complete);
}

#endif
