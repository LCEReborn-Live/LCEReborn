#include "platform/wiiu/WiiUP2pHosting.hpp"
#include "platform/wiiu/WiiUP2pHost.hpp"
#include "platform/wiiu/WiiUP2pBridge.hpp"
#include "game/core/System.hpp"

namespace WiiUP2pHosting
{
namespace
{
std::unique_ptr<WiiUP2pHost> host;
std::string registered;
unsigned short port = 0;
struct BridgePeer : WiiUP2pHost::Peer
{
    WiiUP2pBridge bridge;
    BridgePeer(std::unique_ptr<WiiUP2pStream> stream, lcenet::TcpSocket& socket)
        : bridge(std::move(stream), socket) {}
    void Tick(long long now) override { bridge.Tick(now); }
    bool Closed() const override { return bridge.Closed(); }
};
}
void Stop()
{
    host.reset();
    registered.clear();
    port = 0;
}
void Tick(bool hosting, const std::string& metadata, unsigned short gamePort)
{
    if (!hosting) { Stop(); return; }
    if (!host || metadata != registered || gamePort != port)
    {
        Stop();
        registered = metadata;
        port = gamePort;
        host.reset(new WiiUP2pHost(metadata, WiiUP2pHost::AcceptPeer(
            [gamePort](const std::string& id, const std::vector<std::string>& servers,
                       long long now) -> std::unique_ptr<WiiUP2pHost::Peer> {
                // Loopback listener is already running; never resolve a remote endpoint here.
                struct Cancel : lcenet::CancelFlag { bool Cancelled() const override { return false; } } cancel;
                lcenet::Address address;
                address.ip = 0x7f000001;
                address.port = gamePort;
                lcenet::TcpSocket socket;
                std::string error;
                if (!socket.Connect(address, 100, cancel, error)) return {};
                return std::unique_ptr<WiiUP2pHost::Peer>(new BridgePeer(
                    std::unique_ptr<WiiUP2pStream>(new WiiUP2pStream(id, servers, now)), socket));
            })));
    }
    host->Tick(System::processTimeInMilliSecs());
}
}
