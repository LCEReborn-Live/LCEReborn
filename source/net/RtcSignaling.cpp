#include "net/RtcSignaling.hpp"
#include "platform/pc/PcJson.hpp"
#include <deque>
#include <set>

namespace lcenet
{
namespace
{
const JsonValue& Field(const JsonValue& value, const wchar_t* name)
{
    static const JsonValue empty;
    auto found = value.members.find(name);
    return found == value.members.end() ? empty : found->second;
}
bool Text(const JsonValue& value, std::string& result, size_t limit)
{
    if (value.type != JsonValue::String || value.text.size() > limit) return false;
    result.clear();
    for (wchar_t c : value.text)
    {
        if (c <= 0 || c > 127) return false;
        result.push_back(static_cast<char>(c));
    }
    return true;
}
bool Number(const JsonValue& value, unsigned int expected)
{
    const std::string text = std::to_string(expected);
    return value.type == JsonValue::Number && value.text == std::wstring(text.begin(), text.end());
}
std::string Quote(const std::string& value)
{
    return PcJsonQuote(std::wstring(value.begin(), value.end()));
}
bool Ascii(const std::string& value)
{
    for (unsigned char c : value) if (!c || c > 127) return false;
    return true;
}
}

struct RtcSignaling::State
{
    Request request;
    Signal receive;
    std::string path, role, description, remoteDescription;
    std::deque<std::string> outgoing;
    std::set<std::string> candidates;
    Status status = Status::Negotiating;
    unsigned int sent = 0, cursor = 0;
    long long deadline = 0, nextPoll = 0;
    bool guest = false, polling = false, sending = false, released = false;

    void Release()
    {
        if (released) return;
        released = true;
        request("DELETE", path, "", [](long, const std::string&) {});
    }
    void Stop(Status value)
    {
        if (status != Status::Negotiating) return;
        status = value;
        outgoing.clear();
        Release();
    }
};

RtcSignaling::RtcSignaling(Request request, Signal receive, const std::string& path, bool guest, long long now)
    : m_state(std::make_shared<State>())
{
    auto& s = *m_state;
    s.request = std::move(request);
    s.receive = std::move(receive);
    s.path = path;
    s.guest = guest;
    s.role = guest ? "guest" : "host";
    s.deadline = now + (guest ? 15000 : 22000);
    // A signaling attempt path must never escape into another API endpoint.
    if (!s.request || !s.receive || path.compare(0, 5, "/p2p/") != 0 || path.size() <= 5
        || path.size() > 133 || path.substr(5).find_first_not_of(
            "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_") != std::string::npos)
        s.status = Status::Failed;
}
RtcSignaling::~RtcSignaling() { Cancel(); }
RtcSignaling::Status RtcSignaling::GetStatus() const { return m_state->status; }
void RtcSignaling::Cancel()
{
    if (m_state->status == Status::Ready)
    {
        m_state->status = Status::Cancelled;
        m_state->Release();
    }
    else m_state->Stop(Status::Cancelled);
}
void RtcSignaling::Ready()
{
    auto& s = *m_state;
    if (s.status != Status::Negotiating) return;
    s.status = Status::Ready;
    s.outgoing.clear();
    // Guest retires the attempt after the host's application-level READY.
    if (s.guest) s.Release();
}
bool RtcSignaling::Description(const std::string& sdp)
{
    auto& s = *m_state;
    if (s.status != Status::Negotiating || sdp.empty() || sdp.size() > 12288 || !Ascii(sdp)) return false;
    if (!s.description.empty()) return s.description == sdp;
    s.description = sdp;
    s.outgoing.push_back("{\"type\":\"description\",\"description_type\":\""
        + std::string(s.guest ? "offer" : "answer") + "\",\"sdp\":" + Quote(sdp));
    return true;
}
bool RtcSignaling::Candidate(const std::string& candidate, const std::string& mid)
{
    auto& s = *m_state;
    if (s.status != Status::Negotiating || s.description.empty() || candidate.empty()
        || candidate.size() > 2048 || mid.size() > 256 || !Ascii(candidate) || !Ascii(mid)
        || candidate.find(" typ relay") != std::string::npos) return false;
    const std::string key = mid + '\n' + candidate;
    if (s.candidates.count(key)) return true;
    if (s.candidates.size() >= 128) return false;
    s.candidates.insert(key);
    s.outgoing.push_back("{\"type\":\"candidate\",\"candidate\":" + Quote(candidate) + ",\"mid\":" + Quote(mid));
    return true;
}
void RtcSignaling::Tick(long long now)
{
    auto state = m_state;
    auto& s = *state;
    if (s.status != Status::Negotiating) return;
    if (now >= s.deadline) { s.Stop(Status::Failed); return; }
    const std::weak_ptr<State> weak = state;
    if (!s.sending && !s.outgoing.empty())
    {
        s.sending = true;
        const std::string body = "{\"role\":\"" + s.role + "\",\"messages\":[" + s.outgoing.front()
            + ",\"seq\":" + std::to_string(s.sent + 1) + "}]}";
        const bool accepted = s.request("POST", s.path + "/signals", body,
            [weak](long status, const std::string& body) {
                auto p = weak.lock();
                if (!p || p->status != Status::Negotiating) return;
                p->sending = false;
                JsonValue root;
                if (status < 200 || status >= 300 || !PcJsonParse(body, root)
                    || Field(root, L"ok").type != JsonValue::Boolean || Field(root, L"ok").text != L"true"
                    || !Number(Field(root, L"cursor"), p->sent + 1)) { p->Stop(Status::Failed); return; }
                ++p->sent;
                p->outgoing.pop_front();
            });
        if (!accepted) s.sending = false;
    }
    if (s.status != Status::Negotiating || s.polling || now < s.nextPoll) return;
    s.polling = true;
    s.nextPoll = now + 200;
    const bool accepted = s.request("GET", s.path + "/signals?role=" + s.role
        + "&wait=0&after=" + std::to_string(s.cursor), "", [weak](long status, const std::string& body) {
        auto p = weak.lock();
        if (!p || p->status != Status::Negotiating) return;
        p->polling = false;
        if (!status || status >= 500 || status == 409) return;
        JsonValue root;
        if (status != 200 || body.size() > 256 * 1024 || !PcJsonParse(body, root)
            || Field(root, L"messages").type != JsonValue::Array) { p->Stop(Status::Failed); return; }
        for (const auto& message : Field(root, L"messages").items)
        {
            std::string type, value, extra;
            if (!Number(Field(message, L"seq"), p->cursor + 1)
                || !Text(Field(message, L"type"), type, 32)) { p->Stop(Status::Failed); return; }
            if (type == "description")
            {
                if (!Text(Field(message, L"sdp"), value, 12288) || value.empty()
                    || !Text(Field(message, L"description_type"), extra, 16)
                    || extra != (p->guest ? "answer" : "offer") || !p->remoteDescription.empty())
                { p->Stop(Status::Failed); return; }
                p->remoteDescription = value;
            }
            else if (type == "candidate")
            {
                if (p->remoteDescription.empty() || !Text(Field(message, L"candidate"), value, 2048)
                    || value.empty() || value.find(" typ relay") != std::string::npos
                    || !Text(Field(message, L"mid"), extra, 256)) { p->Stop(Status::Failed); return; }
            }
            else { p->Stop(Status::Failed); return; }
            if (!p->receive(type, value, extra)) { p->Stop(Status::Failed); return; }
            if (p->status != Status::Negotiating) return;
            ++p->cursor;
        }
        if (!Number(Field(root, L"cursor"), p->cursor)) p->Stop(Status::Failed);
    });
    if (!accepted) s.polling = false;
}
}
