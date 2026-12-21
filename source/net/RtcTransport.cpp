// Build explicitly with libdatachannel; Cafe source discovery excludes this unit.
#include "net/RtcTransport.hpp"
#include "platform/Platform.hpp"
#include <rtc/rtc.h>
#include <atomic>
#include <cstring>
#include <deque>
#include <mutex>
#if LCE_PLATFORM_WIIU
#include <coreinit/fastmutex.h>
#endif

namespace lcenet
{
namespace
{
#if LCE_PLATFORM_WIIU
class TransportMutex
{
public:
    TransportMutex() { OSFastMutex_Init(&m_mutex, "RTC events"); }
    void lock() { OSFastMutex_Lock(&m_mutex); }
    void unlock() { OSFastMutex_Unlock(&m_mutex); }
    TransportMutex(const TransportMutex&) = delete;
    TransportMutex& operator=(const TransportMutex&) = delete;
private:
    OSFastMutex m_mutex;
};
#else
using TransportMutex = std::mutex;
#endif
}
struct RtcTransport::Impl
{
    int pc = -1;
    std::atomic<int> dc{-1};
    std::atomic<bool> failed{false};
    bool guest = false;
    TransportMutex mutex;
    std::deque<Event> events;
    size_t bytes = 0;

    void Queue(Event event)
    {
        std::lock_guard<TransportMutex> lock(mutex);
        const size_t size = event.data.size() + event.extra.size();
        if (events.size() >= 512 || size > 512 * 1024 - bytes) { failed = true; return; }
        bytes += size;
        events.push_back(std::move(event));
    }
    static void Description(int, const char* sdp, const char* type, void* ptr)
    { static_cast<Impl*>(ptr)->Queue({Event::Description, sdp, type, false}); }
    static void Candidate(int, const char* candidate, const char* mid, void* ptr)
    { static_cast<Impl*>(ptr)->Queue({Event::Candidate, candidate, mid, false}); }
    static void Message(int, const char* message, int size, void* ptr)
    {
        auto* self = static_cast<Impl*>(ptr);
        const size_t length = size < 0 ? std::strlen(message) : static_cast<size_t>(size);
        if (length > 16384) { self->failed = true; return; }
        self->Queue({Event::Message, std::string(message, length), "", size >= 0});
    }
    static void Error(int, const char*, void* ptr) { static_cast<Impl*>(ptr)->failed = true; }
    static void State(int, rtcState state, void* ptr)
    {
        if (state == RTC_FAILED) static_cast<Impl*>(ptr)->failed = true;
    }
    bool Attach(int id)
    {
        char label[64];
        rtcReliability reliability{};
        if (rtcGetDataChannelLabel(id, label, sizeof(label)) < 0
            || std::strcmp(label, "lcereborn-stream-v1")
            || rtcGetDataChannelReliability(id, &reliability) < 0
            || reliability.unordered || reliability.unreliable) return false;
        int empty = -1;
        if (!dc.compare_exchange_strong(empty, id)) return false;
        rtcSetUserPointer(id, this);
        return rtcSetMessageCallback(id, Message) >= 0 && rtcSetErrorCallback(id, Error) >= 0;
    }
    static void Channel(int, int id, void* ptr)
    {
        auto* self = static_cast<Impl*>(ptr);
        if (!self->Attach(id)) { rtcClose(id); self->failed = true; }
    }
};
RtcTransport::RtcTransport() : m_impl(new Impl) {}
RtcTransport::~RtcTransport() { Close(); }
bool RtcTransport::Start(bool guest, const std::vector<std::string>& stun)
{
    auto& s = *m_impl;
    if (s.pc >= 0 || s.failed || stun.size() > 8) return false;
    std::vector<const char*> servers;
    for (const auto& url : stun)
    {
        if (url.size() > 1024 || url.compare(0, 5, "stun:") != 0) return false;
        servers.push_back(url.c_str());
    }
    rtcConfiguration config{};
    config.iceServers = servers.data();
    config.iceServersCount = static_cast<int>(servers.size());
    config.disableAutoNegotiation = true;
    config.maxMessageSize = 16384;
    s.guest = guest;
    s.pc = rtcCreatePeerConnection(&config);
    if (s.pc < 0) return false;
    rtcSetUserPointer(s.pc, &s);
    if (rtcSetLocalDescriptionCallback(s.pc, Impl::Description) < 0
        || rtcSetLocalCandidateCallback(s.pc, Impl::Candidate) < 0
        || rtcSetStateChangeCallback(s.pc, Impl::State) < 0
        || rtcSetDataChannelCallback(s.pc, Impl::Channel) < 0) { Close(); return false; }
    if (guest)
    {
        const int dc = rtcCreateDataChannel(s.pc, "lcereborn-stream-v1");
        if (dc < 0 || !s.Attach(dc) || rtcSetLocalDescription(s.pc, "offer") < 0)
        { Close(); return false; }
    }
    return true;
}
bool RtcTransport::Signal(const std::string& type, const std::string& data, const std::string& extra)
{
    auto& s = *m_impl;
    if (s.pc < 0 || s.failed) return false;
    if (type == "description")
    {
        if (extra != (s.guest ? "answer" : "offer") || data.size() > 12288) return false;
        if (rtcSetRemoteDescription(s.pc, data.c_str(), extra.c_str()) < 0) return false;
        return s.guest || rtcSetLocalDescription(s.pc, "answer") >= 0;
    }
    return type == "candidate" && data.size() <= 2048 && extra.size() <= 256
        && data.find(" typ relay") == std::string::npos
        && rtcAddRemoteCandidate(s.pc, data.c_str(), extra.c_str()) >= 0;
}
bool RtcTransport::Pop(Event& event)
{
    auto& s = *m_impl;
    if (s.failed) { event = {Event::Failed, "", "", false}; return true; }
    std::lock_guard<TransportMutex> lock(s.mutex);
    if (s.events.empty()) return false;
    event = std::move(s.events.front());
    s.events.pop_front();
    s.bytes -= event.data.size() + event.extra.size();
    return true;
}
bool RtcTransport::Open() const
{ const int dc = m_impl->dc.load(); return !m_impl->failed && dc >= 0 && rtcIsOpen(dc); }
bool RtcTransport::Send(const std::string& data, bool binary)
{
    const int dc = m_impl->dc.load();
    if (!Open() || data.size() > 16384 || (!binary && data.find('\0') != std::string::npos)) return false;
    const int buffered = rtcGetBufferedAmount(dc);
    if (buffered < 0 || buffered > 256 * 1024 - static_cast<int>(data.size())) return false;
    return rtcSendMessage(dc, data.c_str(), binary ? static_cast<int>(data.size()) : -1) >= 0;
}
void RtcTransport::Close()
{
    auto& s = *m_impl;
    s.failed = true;
    // Peer deletion unregisters callbacks before Impl storage is reclaimed.
    if (s.pc >= 0) { rtcDeletePeerConnection(s.pc); s.pc = -1; }
    const int dc = s.dc.exchange(-1);
    if (dc >= 0) rtcDeleteDataChannel(dc);
}
}
