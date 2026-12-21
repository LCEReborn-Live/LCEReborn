#include "platform/wiiu/WiiURtcHttp.hpp"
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
    std::puts("Wii U RTC HTTP: methods, cancellation, late response suppression and surviving DELETE passed");
}
