#include "platform/wiiu/WiiUP2pStream.hpp"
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
void Pump()
{
    auto pending = std::move(calls);
    calls.clear();
    for (auto& call : pending)
    {
        if (call.cancelled && call.cancelled()) continue;
        if (call.method == "DELETE") { deleted = true; call.done(204, ""); }
        else if (call.path == "/servers/42/p2p") call.done(201, "{\"id\":\"" + id + "\",\"ice_servers\":[]}");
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
namespace WiiULiveSignIn
{
bool RequestApiMethod(const char* method, const char* path, const std::string& body,
                      const std::function<bool()>& cancelled,
                      const std::function<void(long, const std::string&)>& complete)
{ calls.push_back({method, path, body, cancelled, complete}); return true; }
}
int main()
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
