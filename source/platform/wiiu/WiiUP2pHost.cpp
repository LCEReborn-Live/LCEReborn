#include "platform/wiiu/WiiUP2pHost.hpp"
#include "platform/pc/PcJson.hpp"
#include "platform/wiiu/WiiULiveSignIn.hpp"
#include <map>

namespace
{
const JsonValue& Field(const JsonValue& root, const wchar_t* key)
{
    static const JsonValue empty;
    auto it = root.members.find(key);
    return it == root.members.end() ? empty : it->second;
}
std::string Id(const JsonValue& value)
{
    if (value.type != JsonValue::String || value.text.size() != 32
        || value.text.find_first_not_of(L"0123456789abcdef") != std::wstring::npos) return {};
    return std::string(value.text.begin(), value.text.end());
}
bool Sequence(const JsonValue& value, unsigned long long& result)
{
    if (value.type != JsonValue::Number || value.text.empty() || value.text.size() > 15
        || value.text.find_first_not_of(L"0123456789") != std::wstring::npos) return false;
    result = 0;
    for (wchar_t c : value.text) result = result * 10 + static_cast<unsigned int>(c - L'0');
    return true;
}
void Release(const std::string& id)
{
    WiiULiveSignIn::RequestApiMethod("DELETE", ("/p2p/" + id).c_str(), "", {}, [](long, const std::string&) {});
}
}
struct WiiUP2pHost::State
{
    WiiURtcHttp http;
    AcceptPeer accept;
    std::string metadata, host;
    std::vector<std::string> servers;
    std::map<std::string, std::unique_ptr<Peer>> sessions;
    unsigned long long cursor = 0;
    long long now = 0, renew = 0, poll = 0;
    bool stopped = false, registering = false, polling = false;
};
namespace
{
struct SessionPeer : WiiUP2pHost::Peer
{
    std::unique_ptr<WiiUP2pSession> session;
    explicit SessionPeer(std::unique_ptr<WiiUP2pSession> value) : session(std::move(value)) {}
    void Tick(long long now) override { session->Tick(now); }
    bool Closed() const override
    {
        const auto status = session->GetStatus();
        return status == WiiUP2pSession::Status::Failed || status == WiiUP2pSession::Status::Cancelled;
    }
};
}
WiiUP2pHost::WiiUP2pHost(const std::string& metadata, Accept accept)
    : WiiUP2pHost(metadata, AcceptPeer([accept](const std::string& id,
        const std::vector<std::string>& servers, long long now) -> std::unique_ptr<Peer> {
        auto session = accept ? accept(id, servers, now) : nullptr;
        if (!session) return {};
        return std::unique_ptr<Peer>(new SessionPeer(std::move(session)));
    })) {}
WiiUP2pHost::WiiUP2pHost(const std::string& metadata, AcceptPeer accept) : m_state(std::make_shared<State>())
{
    auto& s = *m_state;
    JsonValue root;
    s.accept = std::move(accept);
    if (!s.accept || metadata.size() > 16384 || !PcJsonParse(metadata, root) || root.type != JsonValue::Object
        || root.members.count(L"host_id") || root.members.count(L"version") || root.members.count(L"route_commit"))
    { s.stopped = true; return; }
    const auto end = metadata.find_last_of('}');
    s.metadata = metadata.substr(0, end);
    if (!root.members.empty()) s.metadata += ',';
    s.metadata += "\"version\":1";
}
WiiUP2pHost::~WiiUP2pHost() { Cancel(); }
size_t WiiUP2pHost::Sessions() const { return m_state->sessions.size(); }
void WiiUP2pHost::Cancel()
{
    auto s = m_state;
    s->stopped = true;
    s->http.Cancel();
    s->sessions.clear();
}
void WiiUP2pHost::Tick(long long now)
{
    auto s = m_state;
    if (s->stopped) return;
    s->now = now;
    for (auto it = s->sessions.begin(); it != s->sessions.end();)
    {
        it->second->Tick(now);
        if (it->second->Closed())
            it = s->sessions.erase(it);
        else ++it;
    }
    std::weak_ptr<State> weak = s;
    if (!s->registering && now >= s->renew)
    {
        s->registering = true;
        s->renew = now + 5000;
        const std::string body = s->metadata + (s->host.empty() ? "" : ",\"host_id\":\"" + s->host + "\"") + "}";
        if (!s->http.Request()("PUT", "/p2p/host", body, [weak](long status, const std::string& body) {
            auto p = weak.lock();
            if (!p || p->stopped) return;
            p->registering = false;
            JsonValue root;
            if (status == 404) { p->host.clear(); return; }
            if (status < 200 || status >= 300 || body.size() > 32768 || !PcJsonParse(body, root)) return;
            const std::string id = Id(Field(root, L"host_id"));
            if (id.empty()) return;
            if (id != p->host) { p->cursor = 0; p->host = id; }
            p->servers.clear();
            for (const auto& server : Field(root, L"ice_servers").items)
                if (server.type == JsonValue::String && server.text.size() <= 1024
                    && server.text.compare(0, 5, L"stun:") == 0 && p->servers.size() < 8)
                {
                    bool ascii = true;
                    for (wchar_t c : server.text) if (c <= 0 || c > 127) ascii = false;
                    if (ascii) p->servers.emplace_back(server.text.begin(), server.text.end());
                }
            p->renew = p->now + 18000;
        })) s->registering = false;
    }
    if (s->host.empty() || s->polling || now < s->poll) return;
    s->polling = true;
    s->poll = now + 500;
    const std::string generation = s->host;
    if (!s->http.Request()("GET", "/p2p/host/offers?host_id=" + generation + "&wait=0&after="
        + std::to_string(s->cursor), "", [weak, generation](long status, const std::string& body) {
        auto p = weak.lock();
        if (!p || p->stopped) return;
        p->polling = false;
        if (generation != p->host) return;
        JsonValue root;
        if (status != 200 || body.size() > 256 * 1024 || !PcJsonParse(body, root)
            || Field(root, L"offers").type != JsonValue::Array) return;
        unsigned long long cursor;
        if (!Sequence(Field(root, L"cursor"), cursor) || cursor < p->cursor) return;
        // Validate the entire batch before creating any sessions.
        auto previous = p->cursor;
        for (const auto& offer : Field(root, L"offers").items)
        {
            unsigned long long seq;
            if (!Sequence(Field(offer, L"seq"), seq) || seq <= previous || seq > cursor
                || Id(Field(offer, L"id")).empty()) return;
            previous = seq;
        }
        for (const auto& offer : Field(root, L"offers").items)
        {
            const std::string id = Id(Field(offer, L"id"));
            if (p->sessions.count(id)) continue;
            if (p->sessions.size() >= 8 || (Field(offer, L"route_commit").type != JsonValue::Null
                && Field(offer, L"route_commit").text != L"0")) { Release(id); continue; }
            auto session = p->accept(id, p->servers, p->now);
            if (p->stopped) { session.reset(); return; }
            if (session) p->sessions.emplace(id, std::move(session));
            else Release(id);
        }
        p->cursor = cursor;
    })) s->polling = false;
}
