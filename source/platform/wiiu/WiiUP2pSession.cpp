#include "platform/wiiu/WiiUP2pSession.hpp"
#include "platform/wiiu/WiiULiveSignIn.hpp"
#include "platform/pc/PcJson.hpp"

namespace
{
bool HexId(const std::string& value)
{
    return value.size() == 32 && value.find_first_not_of("0123456789abcdef") == std::string::npos;
}
std::string String(const JsonValue& root, const wchar_t* name)
{
    auto it = root.members.find(name);
    if (it == root.members.end() || it->second.type != JsonValue::String) return {};
    for (wchar_t c : it->second.text) if (c <= 0 || c > 127) return {};
    return std::string(it->second.text.begin(), it->second.text.end());
}
void Release(const std::string& id)
{
    WiiULiveSignIn::RequestApiMethod("DELETE", ("/p2p/" + id).c_str(), "", {},
                                    [](long, const std::string&) {});
}
}

struct WiiUP2pSession::State
{
    WiiURtcHttp http;
    std::unique_ptr<lcenet::RtcSignaling> signaling;
    StartTransport start;
    lcenet::RtcSignaling::Signal signal;
    std::function<void()> close;
    Status status = Status::Creating;
    long long now = 0, deadline = 0;
    bool closed = false;
    void Stop(Status next)
    {
        if (status == Status::Cancelled || status == Status::Failed) return;
        status = next;
        if (signaling) signaling->Cancel();
        http.Cancel();
        if (!closed) { closed = true; if (close) close(); }
    }
};

WiiUP2pSession::WiiUP2pSession(unsigned int owner, const std::string& hostId, long long now,
                               StartTransport start, lcenet::RtcSignaling::Signal signal,
                               std::function<void()> close) : m_state(std::make_shared<State>())
{
    auto s = m_state;
    s->start = std::move(start);
    s->signal = std::move(signal);
    s->close = std::move(close);
    s->now = now;
    s->deadline = now + 25000;
    if (!owner || !HexId(hostId) || !s->start || !s->signal)
    { s->Stop(Status::Failed); return; }
    std::weak_ptr<State> weak = s;
    // Do not cancel creation in-flight: a late successful response still owns an
    // attempt that must be deleted, even when the session has been destroyed.
    const bool queued = WiiULiveSignIn::RequestApiMethod("POST",
        ("/servers/" + std::to_string(owner) + "/p2p").c_str(),
        "{\"version\":1,\"host_id\":\"" + hostId + "\"}", {},
        [weak](long status, const std::string& body) {
            JsonValue root;
            const bool parsed = body.size() <= 32768 && PcJsonParse(body, root);
            const std::string id = parsed ? String(root, L"id") : std::string();
            auto p = weak.lock();
            if (!p || p->status != Status::Creating)
            { if (status >= 200 && status < 300 && HexId(id)) Release(id); return; }
            if (status < 200 || status >= 300 || !HexId(id)) { p->Stop(Status::Failed); return; }
            std::vector<std::string> servers;
            auto found = root.members.find(L"ice_servers");
            if (found != root.members.end() && found->second.type == JsonValue::Array)
                for (const auto& server : found->second.items)
                {
                    if (server.type != JsonValue::String || server.text.size() > 1024) continue;
                    bool ascii = true;
                    for (wchar_t c : server.text) if (c <= 0 || c > 127) ascii = false;
                    std::string url(server.text.begin(), server.text.end());
                    if (ascii && url.compare(0, 5, "stun:") == 0 && servers.size() < 8) servers.push_back(url);
                }
            p->signaling.reset(new lcenet::RtcSignaling(p->http.Request(), p->signal, "/p2p/" + id, true, p->now));
            p->status = Status::Negotiating;
            if (!p->start(servers)) p->Stop(Status::Failed);
        });
    if (!queued) s->Stop(Status::Failed);
}
WiiUP2pSession::~WiiUP2pSession() { Cancel(); }
WiiUP2pSession::WiiUP2pSession(const std::string& attemptId, const std::vector<std::string>& servers,
                               long long now, StartTransport start, lcenet::RtcSignaling::Signal signal,
                               std::function<void()> close) : m_state(std::make_shared<State>())
{
    auto s = m_state;
    s->close = std::move(close);
    s->now = now;
    s->deadline = now + 22000;
    if (!HexId(attemptId) || !start || !signal) { s->Stop(Status::Failed); return; }
    s->signaling.reset(new lcenet::RtcSignaling(s->http.Request(), std::move(signal),
                                              "/p2p/" + attemptId, false, now));
    s->status = Status::Negotiating;
    if (!start(servers)) s->Stop(Status::Failed);
}
void WiiUP2pSession::Cancel() { m_state->Stop(Status::Cancelled); }
WiiUP2pSession::Status WiiUP2pSession::GetStatus() const { return m_state->status; }
void WiiUP2pSession::Tick(long long now)
{
    auto s = m_state;
    s->now = now;
    if (s->status != Status::Creating && s->status != Status::Negotiating) return;
    if (now >= s->deadline) { s->Stop(Status::Failed); return; }
    if (s->signaling)
    {
        s->signaling->Tick(now);
        if (s->signaling->GetStatus() == lcenet::RtcSignaling::Status::Failed) s->Stop(Status::Failed);
    }
}
bool WiiUP2pSession::Description(const std::string& sdp)
{ return m_state->status == Status::Negotiating && m_state->signaling->Description(sdp); }
bool WiiUP2pSession::Candidate(const std::string& candidate, const std::string& mid)
{ return m_state->status == Status::Negotiating && m_state->signaling->Candidate(candidate, mid); }
void WiiUP2pSession::Ready()
{
    auto s = m_state;
    if (s->status != Status::Negotiating) return;
    s->signaling->Ready();
    s->status = Status::Ready;
}
