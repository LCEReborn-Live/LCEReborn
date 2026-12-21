#include "platform/wiiu/WiiUP2pStream.hpp"
#include "platform/wiiu/WiiUP2pBridge.hpp"
#include "platform/wiiu/WiiUP2pJoin.hpp"
#include "platform/wiiu/WiiUP2pHosting.hpp"
#include "game/network/CGameNetworkManager.hpp"
#include "platform/wiiu/WiiULiveSignIn.hpp"
#include "platform/pc/PcJson.hpp"
#include <chrono>
#include <thread>
#include <deque>
#include <cstdio>
#include <cstdlib>

namespace
{
struct Call { std::string method, path, body; std::function<bool()> cancelled; lcenet::RtcSignaling::Completion done; };
std::deque<Call> calls;
std::vector<std::string> signals[2];
const std::string id(32, 'a');
bool deleted = false;
long long gameNow = 0;
lcenet::TcpSocket gameClient;
int gameJoins = 0;
bool offerCreated = false;
void Pump()
{
    auto pending = std::move(calls);
    calls.clear();
    for (auto& call : pending)
    {
        if (call.cancelled && call.cancelled()) continue;
        if (call.method == "DELETE") { deleted = true; call.done(204, ""); }
        else if (call.path == "/servers/42/p2p")
        { offerCreated = true; call.done(201, "{\"id\":\"" + id + "\",\"ice_servers\":[]}"); }
        else if (call.method == "PUT") call.done(200, "{\"host_id\":\"" + id + "\",\"ice_servers\":[]}");
        else if (call.path.find("/p2p/host/offers?") == 0)
        {
            const bool offer = offerCreated && call.path.find("after=0") != std::string::npos;
            call.done(200, "{\"cursor\":" + std::string(offerCreated ? "1" : "0") + ",\"offers\":["
                + (offer ? "{\"seq\":1,\"id\":\"" + id + "\"}" : "") + "]}");
        }
        else if (call.method == "POST")
        {
            JsonValue root;
            if (!PcJsonParse(call.body, root)) std::abort();
            const int side = root.members[L"role"].text == L"guest" ? 0 : 1;
            const auto begin = call.body.find("[{"), end = call.body.rfind(']');
            signals[side].push_back(call.body.substr(begin + 1, end - begin - 1));
            call.done(200, "{\"ok\":true,\"cursor\":" + std::to_string(signals[side].size()) + "}");
        }
        else
        {
            const int remote = call.path.find("role=guest") != std::string::npos ? 1 : 0;
            const size_t after = std::stoul(call.path.substr(call.path.find("after=") + 6));
            std::string response = "{\"cursor\":" + std::to_string(signals[remote].size()) + ",\"messages\":[";
            for (size_t i = after; i < signals[remote].size(); ++i)
            { if (i != after) response += ','; response += signals[remote][i]; }
            call.done(200, response + "]}");
        }
    }
}
}
namespace System { long long processTimeInMilliSecs() { return gameNow; } }
CGameNetworkManager CGameNetworkManager::sInstance;
int CGameNetworkManager::JoinServerAddress(const std::string& address)
{
    ++gameJoins;
    struct Cancel : lcenet::CancelFlag { bool Cancelled() const override { return false; } } cancel;
    lcenet::Address target;
    std::string error;
    return lcenet::Resolve(address, target, error) && gameClient.Connect(target, 1000, cancel, error)
        && gameClient.SetNonBlocking() ? 0 : 1;
}
namespace WiiULiveSignIn
{
bool RequestApiMethod(const char* method, const char* path, const std::string& body,
                      const std::function<bool()>& cancelled,
                      const std::function<void(long, const std::string&)>& complete)
{ calls.push_back({method, path, body, cancelled, complete}); return true; }
}
int StreamTest()
{
    WiiUP2pStream host(id, {}, 0), guest(42, id, 0);
    host.Attach();
    const std::string input(700000, 'x');
    size_t sent = 0, received = 0;
    const auto start = std::chrono::steady_clock::now();
    while (true)
    {
        const auto now = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start).count();
        if (now > 25000) return 1;
        Pump(); host.Tick(now); guest.Tick(now);
        if (host.Failed() || guest.Failed()) return 2;
        if (sent < input.size()) sent += guest.Write(input.data() + sent, input.size() - sent);
        else guest.Finish();
        char buffer[7919];
        const size_t count = host.Read(buffer, sizeof(buffer));
        if (std::string(buffer, count) != input.substr(received, count)) return 3;
        received += count;
        if (host.Eof()) host.Finish();
        if (host.Finished() && guest.Finished())
        {
            if (received != input.size() || !deleted) return 4;
            std::puts("Real RTC + console session: signaling, READY, 700000 bytes, credits, FIN and cleanup passed");
            return 0;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
}

int main()
{
    lcenet::Startup();
    const int basic = StreamTest();
    if (basic) return basic;
    calls.clear(); signals[0].clear(); signals[1].clear(); deleted = false; offerCreated = false;
    lcenet::TcpSocket hostApp, gameListener;
    std::string error;
    if (!gameListener.Listen(39572, error, true)) return 10;
    if (!WiiUP2pJoin::Start(42, id, "")) return 16;
    std::string input(700000, '\0');
    for (size_t i = 0; i < input.size(); ++i) input[i] = static_cast<char>(i % 251);
    size_t sent = 0, received = 0;
    bool fin = false, hostFin = false;
    const auto start = std::chrono::steady_clock::now();
    while (true)
    {
        const auto now = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start).count();
        if (now > 25000) return 11;
        gameNow = now;
        Pump(); WiiUP2pHosting::Tick(true, "{}", 39572); WiiUP2pJoin::Tick();
        if (!hostApp.IsOpen())
        {
            lcenet::Address peer;
            if (gameListener.Accept(0, hostApp, peer)) hostApp.SetNonBlocking();
        }
        if (!gameClient.IsOpen()) { std::this_thread::sleep_for(std::chrono::milliseconds(2)); continue; }
        if (sent < input.size())
        {
            const int count = gameClient.SendSome(input.data() + sent, input.size() - sent);
            if (count < 0) return 12;
            sent += static_cast<size_t>(count);
        }
        else if (!fin) { gameClient.ShutdownWrite(); fin = true; }
        char buffer[7919];
        const int count = hostApp.Receive(buffer, sizeof(buffer), 0);
        if (count > 0)
        {
            if (std::string(buffer, static_cast<size_t>(count)) != input.substr(received, static_cast<size_t>(count))) return 13;
            received += static_cast<size_t>(count);
        }
        else if (count < 0 && !hostFin)
        {
            if (received != input.size()) return 14;
            hostApp.ShutdownWrite(); hostFin = true;
        }
        if (hostFin && gameClient.Receive(buffer, sizeof(buffer), 0) < 0)
        {
            if (received != input.size() || !deleted || !hostFin) return 15;
            WiiUP2pJoin::Cancel();
            WiiUP2pHosting::Stop();
            if (gameJoins != 1) return 17;
            std::puts("Game host/join lifecycle + TCP sockets + RTC: 700000 patterned bytes, half-close and world stop passed");
            return 0;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
}
