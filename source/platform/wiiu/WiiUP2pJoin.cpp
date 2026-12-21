#include "platform/wiiu/WiiUP2pJoin.hpp"
#include "platform/wiiu/WiiUP2pBridge.hpp"
#include "game/network/CGameNetworkManager.hpp"
#include "game/core/System.hpp"

namespace WiiUP2pJoin
{
namespace
{
std::unique_ptr<WiiUP2pStream> stream;
std::unique_ptr<WiiUP2pBridge> bridge;
lcenet::TcpSocket listener;
std::string relay;
unsigned short port = 0;
long long acceptDeadline = 0;
bool joining = false;
}
void Cancel()
{
    bridge.reset();
    stream.reset();
    listener.Close();
    relay.clear();
    joining = false;
    port = 0;
}
bool Start(unsigned int owner, const std::string& hostId, const std::string& fallback)
{
    Cancel();
    std::string error;
    for (unsigned short candidate = 39600; candidate < 39616; ++candidate)
        if (listener.Listen(candidate, error, true)) { port = candidate; break; }
    if (!port) return false;
    relay = fallback;
    stream.reset(new WiiUP2pStream(owner, hostId, System::processTimeInMilliSecs()));
    return true;
}
void Tick()
{
    const auto now = System::processTimeInMilliSecs();
    if (bridge)
    {
        bridge->Tick(now);
        if (bridge->Closed()) Cancel();
        return;
    }
    if (!stream) return;
    stream->Tick(now);
    if (stream->Failed())
    {
        // Never reconnect automatically after the game has consumed this route.
        const std::string fallback = joining ? std::string() : relay;
        Cancel();
        if (!fallback.empty()) CGameNetworkManager::sInstance.JoinServerAddress(fallback);
        return;
    }
    if (!stream->Ready()) return;
    if (!joining)
    {
        joining = true;
        acceptDeadline = now + 5000;
        if (CGameNetworkManager::sInstance.JoinServerAddress("127.0.0.1:" + std::to_string(port)) != 0)
        { Cancel(); return; }
    }
    lcenet::TcpSocket socket;
    lcenet::Address peer;
    if (listener.Accept(0, socket, peer))
    {
        listener.Close();
        bridge.reset(new WiiUP2pBridge(std::move(stream), socket));
    }
    else if (now >= acceptDeadline) Cancel();
}
}
