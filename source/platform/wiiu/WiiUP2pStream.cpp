#include "platform/wiiu/WiiUP2pStream.hpp"
#include "platform/pc/PcJson.hpp"
#include <algorithm>

namespace
{
const JsonValue& Field(const JsonValue& value, const wchar_t* key)
{
    static const JsonValue empty;
    auto it = value.members.find(key);
    return it == value.members.end() ? empty : it->second;
}
}
WiiUP2pStream::WiiUP2pStream(unsigned int owner, const std::string& host, long long now) : m_guest(true)
{
    m_session.reset(new WiiUP2pSession(owner, host, now,
        [this](const std::vector<std::string>& servers) { return m_transport.Start(true, servers); },
        [this](const std::string& t, const std::string& d, const std::string& e) { return m_transport.Signal(t, d, e); },
        [this] { m_transport.Close(); }));
}
WiiUP2pStream::WiiUP2pStream(const std::string& attempt, const std::vector<std::string>& servers, long long now)
{
    m_session.reset(new WiiUP2pSession(attempt, servers, now,
        [this](const std::vector<std::string>& urls) { return m_transport.Start(false, urls); },
        [this](const std::string& t, const std::string& d, const std::string& e) { return m_transport.Signal(t, d, e); },
        [this] { m_transport.Close(); }));
}
WiiUP2pStream::~WiiUP2pStream() { Cancel(); }
void WiiUP2pStream::Cancel()
{
    m_failed = true;
    if (m_session) m_session->Cancel();
    m_transport.Close();
}
bool WiiUP2pStream::Control(const std::string& body)
{ return m_transport.Send("{\"v\":1," + body + "}", false); }
size_t WiiUP2pStream::Write(const void* data, size_t size)
{
    if (!Ready() || m_finish || !data) return 0;
    const size_t count = std::min(size, m_send.SendBudget());
    if (!count || !m_transport.Send(std::string(static_cast<const char*>(data), count), true)) return 0;
    return m_send.Sent(count) ? count : 0;
}
bool WiiUP2pStream::Message(const lcenet::RtcTransport::Event& event)
{
    if (event.binary) return Ready() && m_receive.Receive(event.data.data(), event.data.size());
    JsonValue root;
    if (event.data.size() > 8192 || !PcJsonParse(event.data, root)
        || Field(root, L"v").type != JsonValue::Number || Field(root, L"v").text != L"1") return false;
    const auto& type = Field(root, L"t");
    if (type.type != JsonValue::String) return false;
    if (type.text == L"credit")
    {
        const auto& bytes = Field(root, L"bytes");
        if (bytes.type != JsonValue::Number || bytes.text.empty() || bytes.text.size() > 6
            || bytes.text.find_first_not_of(L"0123456789") != std::wstring::npos) return false;
        size_t count = 0;
        for (wchar_t c : bytes.text) count = count * 10 + static_cast<size_t>(c - L'0');
        return m_send.AcceptCredit(count);
    }
    if (type.text == L"app")
    {
        const auto& app = Field(Field(root, L"data"), L"type");
        if (!m_guest || m_ready || app.type != JsonValue::String || app.text != L"ready") return false;
        m_ready = true;
        m_session->Ready();
        return true;
    }
    if (!m_ready) return false;
    if (type.text == L"fin" && !m_remoteFin)
    { m_remoteFin = true; m_receive.RemoteFin(); return true; }
    if (type.text == L"fin-ack" && m_localFin && !m_finAck)
    { m_finAck = true; return true; }
    return false;
}
void WiiUP2pStream::Tick(long long now)
{
    if (m_failed) return;
    m_session->Tick(now);
    const auto status = m_session->GetStatus();
    if (status == WiiUP2pSession::Status::Failed || status == WiiUP2pSession::Status::Cancelled)
    { Cancel(); return; }
    lcenet::RtcTransport::Event event;
    while (m_transport.Pop(event))
    {
        bool ok = false;
        switch (event.type)
        {
        case lcenet::RtcTransport::Event::Description: ok = m_ready || m_session->Description(event.data); break;
        case lcenet::RtcTransport::Event::Candidate: ok = m_ready || m_session->Candidate(event.data, event.extra); break;
        case lcenet::RtcTransport::Event::Message: ok = Message(event); break;
        case lcenet::RtcTransport::Event::Failed: break;
        }
        if (!ok) { Cancel(); return; }
    }
    if (!m_transport.Open()) return;
    if (!m_guest && m_attached && !m_ready && Control("\"t\":\"app\",\"data\":{\"type\":\"ready\"}"))
    { m_ready = true; m_session->Ready(); }
    if (!m_ready) return;
    const size_t grant = m_receive.GrantBudget();
    if (grant && Control("\"t\":\"credit\",\"bytes\":" + std::to_string(grant))) m_receive.Granted(grant);
    if (m_finish && !m_localFin && Control("\"t\":\"fin\""))
    { m_localFin = true; m_send.LocalFin(); }
    if (m_remoteFin && !m_ackSent && Control("\"t\":\"fin-ack\"")) m_ackSent = true;
    if ((m_localFin || m_remoteFin) && !m_finDeadline) m_finDeadline = now + 10000;
    if (m_finDeadline && now >= m_finDeadline && !Finished()) Cancel();
}
