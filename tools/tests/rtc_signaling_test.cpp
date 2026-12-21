#include "net/RtcSignaling.hpp"
#include "platform/pc/PcJson.hpp"
#include <cassert>
#include <cstdio>
#include <vector>

int main()
{
    using Session = lcenet::RtcSignaling;
    struct Call { std::string method, path, body; Session::Completion done; };
    std::vector<Call> calls;
    auto request = [&](const std::string& method, const std::string& path,
                       const std::string& body, Session::Completion done) {
        calls.push_back({method, path, body, done}); return true;
    };
    int received = 0;
    auto receive = [&](const std::string& type, const std::string& sdp, const std::string& role) {
        assert(type == "description" && sdp == "v=0\r\n" && role == "answer");
        ++received; return true;
    };
    {
        Session session(request, receive, "/p2p/test-id", true, 0);
        assert(session.Description("v=0\r\n"));
        assert(session.Description("v=0\r\n"));
        assert(!session.Description("different"));
        session.Tick(0);
        assert(calls.size() == 2 && calls[0].method == "POST" && calls[1].method == "GET");
        JsonValue json;
        assert(PcJsonParse(calls[0].body, json));
        auto posted = calls[0].done;
        auto polled = calls[1].done;
        posted(200, "{\"ok\":true,\"cursor\":1}");
        polled(200, "{\"cursor\":1,\"messages\":[{\"seq\":1,\"type\":\"description\","
                            "\"description_type\":\"answer\",\"sdp\":\"v=0\\r\\n\"}]}");
        assert(received == 1);
        session.Tick(200);
        auto late = calls.back().done;
        session.Cancel();
        assert(calls.back().method == "DELETE");
        late(200, "malformed");
        assert(session.GetStatus() == Session::Status::Cancelled);
    }
    calls.clear();
    Session::Completion afterDestruction;
    {
        Session session(request, receive, "/p2p/test-id", true, 0);
        session.Tick(0);
        afterDestruction = calls.back().done;
    }
    afterDestruction(200, "{}");
    calls.clear();
    {
        Session session(request, receive, "/p2p/test-id", true, 0);
        session.Tick(0);
        auto done = calls.back().done;
        done(200, "{\"cursor\":2,\"messages\":[]}");
        assert(session.GetStatus() == Session::Status::Failed);
        assert(calls.back().method == "DELETE");
    }
    calls.clear();
    {
        Session session(request, receive, "/p2p/test-id", false, 0);
        session.Tick(22000);
        assert(session.GetStatus() == Session::Status::Failed);
        assert(calls.size() == 1 && calls[0].method == "DELETE");
    }
    calls.clear();
    {
        Session invalid(request, receive, "/p2p/../account", true, 0);
        invalid.Tick(0);
        assert(invalid.GetStatus() == Session::Status::Failed && calls.empty());
    }
    std::puts("RTC signaling: exchange, sequence rejection, timeout, cancellation and late callbacks passed");
}
