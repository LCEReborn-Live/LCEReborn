#include "platform/wiiu/WiiURtcHttp.hpp"
#include "platform/wiiu/WiiUP2pSession.hpp"
#include "platform/wiiu/WiiULiveSignIn.hpp"
#include <cassert>
#include <cstdio>
#include <vector>

struct RequestRecord
{
    std::string method, path, body;
    std::function<bool()> cancelled;
    lcenet::RtcSignaling::Completion complete;
};
std::vector<RequestRecord> requests;
namespace WiiULiveSignIn
{
bool RequestApiMethod(const char* method, const char* path, const std::string& body,
                      const std::function<bool()>& cancelled,
                      const std::function<void(long, const std::string&)>& complete)
{
    requests.push_back({method, path, body, cancelled, complete});
    return true;
}
}
int main()
{
    int callbacks = 0;
    {
        WiiURtcHttp http;
        auto request = http.Request();
        auto complete = [&](long, const std::string&) { ++callbacks; };
        assert(request("GET", "/p2p/id/signals", "", complete));
        assert(request("POST", "/p2p/id/signals", "{}", complete));
        assert(requests[0].method == "GET" && requests[1].method == "POST");
        assert(requests[1].body == "{}");
        assert(!requests[0].cancelled());
        assert(request("DELETE", "/p2p/id", "", complete));
        assert(requests[0].cancelled() && requests[1].cancelled());
        assert(!requests[2].cancelled());
        assert(!request("GET", "/p2p/id/signals", "", complete));
        requests[0].complete(200, "{}");
        assert(callbacks == 0);
    }
    // Queued cleanup remains valid after adapter destruction.
    assert(!requests[2].cancelled());
    requests[2].complete(204, "");
    assert(callbacks == 1);
    requests.clear();
    const std::string id(32, 'a');
    const std::string response = "{\"id\":\"" + id + "\",\"ice_servers\":[\"stun:example.org\"]}";
    int starts = 0, closes = 0;
    auto start = [&](const std::vector<std::string>& servers) {
        assert(servers.size() == 1 && servers[0] == "stun:example.org");
        ++starts; return true;
    };
    auto signal = [](const std::string&, const std::string&, const std::string&) { return true; };
    {
        WiiUP2pSession session(42, id, 0, start, signal, [&] { ++closes; });
        assert(requests.back().path == "/servers/42/p2p");
        auto created = requests.back().complete;
        created(201, response);
        assert(starts == 1 && session.GetStatus() == WiiUP2pSession::Status::Negotiating);
        assert(session.Description("v=0\r\n"));
        session.Tick(1);
        assert(requests.back().method == "GET");
        session.Ready();
        assert(session.GetStatus() == WiiUP2pSession::Status::Ready);
        assert(requests.back().method == "DELETE" && !requests.back().cancelled());
        assert(closes == 0);
        session.Cancel();
        assert(closes == 1);
    }
    assert(closes == 1);
    requests.clear();
    lcenet::RtcSignaling::Completion lateCreation;
    {
        WiiUP2pSession session(42, id, 0, start, signal, [&] { ++closes; });
        lateCreation = requests.back().complete;
    }
    lateCreation(201, response);
    assert(starts == 1 && closes == 2);
    assert(requests.back().method == "DELETE" && requests.back().path == "/p2p/" + id);
    std::puts("Wii U P2P session: creation, signaling, READY, single close and late-attempt cleanup passed");
    std::puts("Wii U RTC HTTP: methods, cancellation, late response suppression and surviving DELETE passed");
}
