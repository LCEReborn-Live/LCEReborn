#include "net/NetLink.hpp"
#include "net/NetLog.hpp"

#include <algorithm>
#include <atomic>
#include <cstring>
#include <utility>

#include "game/core/System.hpp"
#include "platform/C4JEventImpl.hpp"
#include "platform/C4JThreadImpl.hpp"
#if LCE_PLATFORM_WIIU || LCE_PLATFORM_SWITCH
#include "platform/C4JThread.hpp"
#include "platform/pc/PcJson.hpp"
#include "platform/wiiu/WiiULiveGames.hpp"
#include "platform/wiiu/WiiULiveSignIn.hpp"
#endif

namespace lcenet
{
namespace
{
const size_t kHeaderSize = 6;
const size_t kMaxPayload = 16 * 1024 * 1024;
const size_t kMaxQueuedBytes = kMaxPayload + 4 * 1024 * 1024;
const size_t kMaxQueuedFrames = 2048;
const size_t kMaxControlBytes = 4 * 1024 * 1024;
const size_t kMaxControlFrames = 256;
const int kPartialFrameStallMs = 10000;
const int kConnectTimeoutMs = 5000;
const int kThreadStack = 0x10000;
#if LCE_PLATFORM_WIIU || LCE_PLATFORM_SWITCH
const char* JoinTicketFailure(long status)
{
    switch (status)
    {
    case 0: return "HTTP transport or request queue";
    case 401: return "Live authorization expired";
    case 403: return "Live join refused";
    case 404: return "host unavailable or private";
    case 429: return "Live rate limit";
    case 201: return "invalid ticket in successful response";
    default: return "unexpected Live response";
    }
}
#endif
}

int64_t NowMs()
{
    return System::processTimeInMilliSecs();
}

#if LCE_PLATFORM_WIIU || LCE_PLATFORM_SWITCH
struct Link::LiveJoinTicket
{
    C4JCriticalSection lock;
    C4JEventImpl changed{C4JEvent::Mode0};
    std::atomic<bool> cancelled{false};
    int64_t startedAt = -1;
    long status = 0;
    bool finished = false;
    bool tls = false;
    std::string ticket;
    std::string tlsSeed;
    LiveJoinTicket() { InitializeCriticalSection(&lock); }
    ~LiveJoinTicket() { DeleteCriticalSection(&lock); }
};
#endif

Link::Link(unsigned int systemId, LinkHandler* handler)
    : m_systemId(systemId),
      m_handler(handler),
      m_wake(new C4JEventImpl(C4JEvent::Mode0)),
      m_reader(0),
      m_writer(0),
      m_connecting(false),
      m_connected(false),
      m_stop(false),
      m_closed(false),
      m_flushThenClose(false),
      m_openedAt(NowMs()),
      m_connectedAt(0),
      m_queuedBytes(0)
{
    InitializeCriticalSection(&m_lock);
}

Link::~Link()
{
    Close();
    if (m_reader != 0)
    {
        m_reader->WaitForCompletion(-1);
        delete m_reader;
    }
    if (m_writer != 0)
    {
        m_writer->WaitForCompletion(-1);
        delete m_writer;
    }
    m_socket.Close();
#if LCE_PLATFORM_WIIU || LCE_PLATFORM_SWITCH
    if (m_peakQueuedFrames != 0)
        NET_LOG_INFO("Link %u peak pending: %u frames, %u bytes, queue=%lldms socket=%lldms", m_systemId,
                      static_cast<unsigned int>(m_peakQueuedFrames), static_cast<unsigned int>(m_peakQueuedBytes),
                      static_cast<long long>(m_peakQueueAge), static_cast<long long>(m_peakSendTime));
#endif
    delete m_wake;
    DeleteCriticalSection(&m_lock);
}

void Link::Start()
{
    m_reader = new C4JThreadImpl(&Link::ReadEntry, this, "NetLinkRead", kThreadStack);
    m_writer = new C4JThreadImpl(&Link::WriteEntry, this, "NetLinkWrite", kThreadStack);
    m_reader->Run();
    m_writer->Run();
#if LCE_PLATFORM_WIIU
    if (!m_reader->WasCreated() || !m_writer->WasCreated())
        Fail("Could not start the network reader or writer.");
#endif
}

void Link::Connect(const Address& address)
{
    m_target = address;
    m_peer = address;
    m_connecting = true;
    Start();
}

void Link::Connect(const std::string& address)
{
    m_targetText = address;
#if LCE_PLATFORM_WIIU || LCE_PLATFORM_SWITCH
    const bool relay = address.compare(0, sizeof("live-relay:") - 1, "live-relay:") == 0;
    const bool tls = address.compare(0, sizeof("live-relay-tls:") - 1, "live-relay-tls:") == 0;
    const bool direct = address.compare(0, sizeof("live-direct:") - 1, "live-direct:") == 0;
    if (relay || tls || direct)
    {
        m_liveJoinTicket = std::make_shared<LiveJoinTicket>();
        const auto state = m_liveJoinTicket;
        state->tls = tls;
        const size_t separator = address.find('@');
        const unsigned int owner = WiiULiveGames::TicketOwner(address);
        if (separator == std::string::npos || owner == 0)
        {
            state->finished = true;
        }
        else
        {
            m_targetText = address.substr(separator + 1);
            const std::string path = "/servers/" + std::to_string(owner) + "/join-ticket";
            if (!WiiULiveSignIn::RequestJoinTicket(path.c_str(), [state] {
                EnterCriticalSection(&state->lock);
                state->startedAt = NowMs();
                LeaveCriticalSection(&state->lock);
                state->changed.Set();
            }, [state] { return state->cancelled.load(); }, [state](long status, const std::string& body) {
                JsonValue root;
                std::string ticket;
                if (status == 201 && PcJsonParse(body, root))
                {
                    const auto found = root.members.find(L"ticket");
                    if (found != root.members.end() && found->second.type == JsonValue::String)
                    {
                        const std::wstring& text = found->second.text;
                        if (text.size() == 64 && text.find_first_not_of(L"0123456789abcdef") == std::wstring::npos)
                            ticket.assign(text.begin(), text.end());
                    }
                }
                const std::string seed = state->tls ? WiiULiveSignIn::RelaySeed(ticket) : std::string();
                EnterCriticalSection(&state->lock);
                state->status = status;
                state->tlsSeed = seed;
                state->ticket.swap(ticket);
                state->finished = true;
                LeaveCriticalSection(&state->lock);
                state->changed.Set();
            }))
                state->finished = true;
        }
    }
#endif
    m_connecting = true;
    Start();
}

void Link::Adopt(TcpSocket& socket, const Address& peer)
{
    m_socket.Swap(socket);
    m_peer = peer;
    m_connected = true;
    m_connectedAt = NowMs();
    Start();
}

void Link::Send(unsigned char channel, unsigned char flags, const void* data, size_t size)
{
    if (size > kMaxPayload || (size != 0 && data == NULL))
    {
        Fail("Invalid outgoing frame size.");
        return;
    }
    EnterCriticalSection(&m_lock);
    if (m_closed || m_flushThenClose)
    {
        LeaveCriticalSection(&m_lock);
        return;
    }
    if (kHeaderSize + size > kMaxQueuedBytes - m_queuedBytes || m_outbox.size() >= kMaxQueuedFrames)
    {
        LeaveCriticalSection(&m_lock);
        Fail("Outgoing network queue exceeded its limit.");
        return;
    }
    std::vector<unsigned char> frame(kHeaderSize + size);
    frame[0] = channel;
    frame[1] = flags;
    frame[2] = (unsigned char)(size >> 24);
    frame[3] = (unsigned char)(size >> 16);
    frame[4] = (unsigned char)(size >> 8);
    frame[5] = (unsigned char)size;
    if (size > 0)
    {
        const unsigned char* bytes = static_cast<const unsigned char*>(data);
        std::copy(bytes, bytes + size, frame.begin() + kHeaderSize);
    }
    m_queuedBytes += frame.size();
    m_outbox.push_back({std::move(frame), NowMs()});
    m_peakQueuedBytes = std::max(m_peakQueuedBytes, m_queuedBytes);
    m_peakQueuedFrames = std::max(m_peakQueuedFrames, m_outbox.size());
    LeaveCriticalSection(&m_lock);
    m_wake->Set();
}

void Link::SendControl(unsigned char channel, const std::vector<unsigned char>& payload)
{
    Send(channel, 0, payload.empty() ? 0 : &payload[0], payload.size());
}

bool Link::TakeControl(Frame& frame)
{
    EnterCriticalSection(&m_lock);
    bool found = !m_inbox.empty();
    if (found)
    {
        frame.channel = m_inbox.front().channel;
        frame.receivedAt = m_inbox.front().receivedAt;
        frame.payload.swap(m_inbox.front().payload);
        m_inboxBytes -= frame.payload.size();
        m_inbox.pop_front();
    }
    LeaveCriticalSection(&m_lock);
    return found;
}

void Link::CloseAfterFlush()
{
    EnterCriticalSection(&m_lock);
    m_flushThenClose = true;
    LeaveCriticalSection(&m_lock);
    m_wake->Set();
}

void Link::Close(const char* error)
{
    if (error != nullptr)
    {
        Fail(error);
        return;
    }
#if LCE_PLATFORM_WIIU || LCE_PLATFORM_SWITCH
    if (m_liveJoinTicket)
    {
        m_liveJoinTicket->cancelled = true;
        m_liveJoinTicket->changed.Set();
    }
#endif
    EnterCriticalSection(&m_lock);
    m_stop = true;
    m_closed = true;
    m_socket.Shutdown();
    LeaveCriticalSection(&m_lock);
    m_wake->Set();
}

int64_t Link::ConnectedAt()
{
    EnterCriticalSection(&m_lock);
    int64_t connectedAt = m_connectedAt;
    LeaveCriticalSection(&m_lock);
    return connectedAt;
}

bool Link::IsClosed()
{
    EnterCriticalSection(&m_lock);
    bool closed = m_closed;
    LeaveCriticalSection(&m_lock);
    return closed;
}

std::string Link::Error()
{
    EnterCriticalSection(&m_lock);
    std::string error = m_error;
    LeaveCriticalSection(&m_lock);
    return error;
}

Address Link::Peer()
{
    EnterCriticalSection(&m_lock);
    Address peer = m_peer;
    LeaveCriticalSection(&m_lock);
    return peer;
}

size_t Link::QueuedFrames()
{
    EnterCriticalSection(&m_lock);
    size_t frames = m_outbox.size();
    LeaveCriticalSection(&m_lock);
    return frames;
}

size_t Link::QueuedBytes()
{
    EnterCriticalSection(&m_lock);
    size_t bytes = m_queuedBytes;
    LeaveCriticalSection(&m_lock);
    return bytes;
}

bool Link::Cancelled() const
{
    EnterCriticalSection(&m_lock);
    bool stop = m_stop;
    LeaveCriticalSection(&m_lock);
    return stop;
}

bool Link::Stopped()
{
    return Cancelled();
}

void Link::Fail(const std::string& error)
{
#if LCE_PLATFORM_WIIU || LCE_PLATFORM_SWITCH
    if (m_liveJoinTicket)
    {
        m_liveJoinTicket->cancelled = true;
        m_liveJoinTicket->changed.Set();
    }
#endif
    EnterCriticalSection(&m_lock);
    if (m_error.empty() && !m_stop)
        m_error = error;
    m_stop = true;
    m_closed = true;
    m_socket.Shutdown();
    LeaveCriticalSection(&m_lock);
    m_wake->Set();
}

int Link::ReadEntry(void* link)
{
    static_cast<Link*>(link)->ReadLoop();
    return 0;
}

int Link::WriteEntry(void* link)
{
    static_cast<Link*>(link)->WriteLoop();
    return 0;
}

bool Link::ReadExact(ReceiveBuffer& buffer, unsigned char* data, size_t size, bool expectPayload)
{
    int64_t deadline = expectPayload ? NowMs() + kPartialFrameStallMs : 0;
    while (size > 0)
    {
        if (Stopped())
            return false;
        if (buffer.offset == buffer.size)
        {
            const int received = m_socket.Receive(buffer.data.data(), buffer.data.size(), 100);
            if (received < 0)
                return false;
            if (received == 0)
            {
                if (deadline != 0 && NowMs() >= deadline)
                {
                    Fail("Timed out receiving a partial network frame.");
                    return false;
                }
                continue;
            }
            buffer.offset = 0;
            buffer.size = static_cast<size_t>(received);
        }
        const size_t copied = std::min(size, buffer.size - buffer.offset);
        std::memcpy(data, buffer.data.data() + buffer.offset, copied);
        buffer.offset += copied;
        data += copied;
        size -= copied;
        deadline = NowMs() + kPartialFrameStallMs;
    }
    return true;
}

void Link::ReadLoop()
{
    if (m_connecting)
    {
        std::string error;
#if LCE_PLATFORM_WIIU || LCE_PLATFORM_SWITCH
        std::string ticket;
        std::string tlsSeed;
        if (m_liveJoinTicket)
        {
            // One HTTP operation may already be running. Time spent waiting in that
            // queue does not consume the ticket request's HTTPS timeout.
            const int64_t queueDeadline = NowMs() + 16000;
            while (!Stopped())
            {
                EnterCriticalSection(&m_liveJoinTicket->lock);
                const bool finished = m_liveJoinTicket->finished;
                const int64_t startedAt = m_liveJoinTicket->startedAt;
                const long status = m_liveJoinTicket->status;
                if (finished)
                {
                    ticket.swap(m_liveJoinTicket->ticket);
                    tlsSeed.swap(m_liveJoinTicket->tlsSeed);
                }
                LeaveCriticalSection(&m_liveJoinTicket->lock);
                if (finished)
                {
                    if (ticket.empty())
                        Fail("Live join ticket: " + std::string(JoinTicketFailure(status))
                            + " (HTTP " + std::to_string(status) + ").");
                    break;
                }
                const int64_t deadline = startedAt < 0 ? queueDeadline : startedAt + 16000;
                const int64_t remaining = deadline - NowMs();
                if (remaining <= 0)
                {
                    Fail(startedAt < 0 ? "Live join ticket timed out waiting for the HTTP worker."
                                       : "Live join ticket HTTPS request timed out.");
                    break;
                }
                m_liveJoinTicket->changed.WaitForSignal(static_cast<int>(remaining));
            }
            if (ticket.empty())
                return;
        }
#endif
        if (!m_targetText.empty())
        {
            Address resolved;
            if (!Resolve(m_targetText, resolved, error))
            {
                Fail(error);
                return;
            }
            EnterCriticalSection(&m_lock);
            m_target = resolved;
            m_peer = resolved;
            LeaveCriticalSection(&m_lock);
        }
        TcpSocket socket;
        if (!socket.Connect(m_target, kConnectTimeoutMs, *this, error))
        {
            Fail(error);
            return;
        }
#if LCE_PLATFORM_WIIU || LCE_PLATFORM_SWITCH
        if (m_liveJoinTicket && m_liveJoinTicket->tls
            && !socket.EnableRelayTls(m_targetText.substr(0, m_targetText.rfind(':')), tlsSeed, kConnectTimeoutMs, *this
#if LCE_PLATFORM_WIIU
                , &error
#endif
                ))
        {
#if LCE_PLATFORM_WIIU
            Fail(error);
#else
            Fail("Could not establish a secure connection to the Live relay.");
#endif
            return;
        }
        if (!ticket.empty())
        {
            const std::string line = "{\"ticket\":\"" + ticket + "\"}\n";
            if (!socket.SendAll(line.data(), line.size()))
            {
                Fail("Could not send the Live join ticket");
                return;
            }
        }
#endif
        EnterCriticalSection(&m_lock);
        bool stopped = m_stop;
        if (!stopped)
        {
            m_socket.Swap(socket);
            m_connected = true;
            m_connectedAt = NowMs();
        }
        LeaveCriticalSection(&m_lock);
        if (stopped)
            return;
        m_wake->Set();
    }

    ReceiveBuffer buffer;
    unsigned char header[kHeaderSize];
    std::vector<unsigned char> payload;
    while (!Stopped())
    {
        if (!ReadExact(buffer, header, kHeaderSize))
            break;
        size_t size = ((size_t)header[2] << 24) | ((size_t)header[3] << 16) | ((size_t)header[4] << 8) | header[5];
        if (size > kMaxPayload)
        {
            Fail("The other side sent something this version doesn't understand.");
            return;
        }
        payload.resize(size);
        if (size > 0 && !ReadExact(buffer, payload.data(), size, true))
            break;

        if (header[0] < kFirstControlChannel)
        {
            m_handler->OnLinkData(*this, header[0], header[1], size > 0 ? &payload[0] : 0, size);
        }
        else
        {
            EnterCriticalSection(&m_lock);
            if (size > kMaxControlBytes - m_inboxBytes || m_inbox.size() >= kMaxControlFrames)
            {
                LeaveCriticalSection(&m_lock);
                Fail("Incoming control queue exceeded its limit.");
                return;
            }
            m_inboxBytes += size;
            m_inbox.push_back(Frame());
            m_inbox.back().channel = header[0];
            m_inbox.back().payload = payload;
            m_inbox.back().receivedAt = NowMs();
            LeaveCriticalSection(&m_lock);
        }
    }
    Fail("The connection was closed.");
}

void Link::WriteLoop()
{
    while (true)
    {
        std::vector<unsigned char> batch;
        bool shutdownNow = false;
        EnterCriticalSection(&m_lock);
        if (m_stop)
        {
            LeaveCriticalSection(&m_lock);
            return;
        }
        if (m_connected && !m_outbox.empty())
        {
            batch.swap(m_outbox.front().bytes);
            m_peakQueueAge = std::max(m_peakQueueAge, NowMs() - m_outbox.front().queuedAt);
            m_outbox.pop_front();
#if LCE_PLATFORM_SWITCH
            // Several complete TCP frames can share one BSD service call.
            constexpr size_t maxBatchBytes = 16 * 1024;
            while (!m_outbox.empty() && batch.size() + m_outbox.front().bytes.size() <= maxBatchBytes)
            {
                const auto& next = m_outbox.front().bytes;
                batch.insert(batch.end(), next.begin(), next.end());
                m_outbox.pop_front();
            }
#endif
        }
        else if (m_connected && m_flushThenClose)
        {
            shutdownNow = true;
            m_socket.Shutdown();
        }
        LeaveCriticalSection(&m_lock);

        if (shutdownNow)
            return;
        if (batch.empty())
        {
            m_wake->WaitForSignal(100);
            continue;
        }
        const auto sendStart = NowMs();
        bool sent = m_socket.SendAll(batch.data(), batch.size());
        EnterCriticalSection(&m_lock);
        m_queuedBytes -= batch.size();
        m_peakSendTime = std::max(m_peakSendTime, NowMs() - sendStart);
        LeaveCriticalSection(&m_lock);
        if (!sent)
        {
            Fail("The connection was lost.");
            return;
        }
    }
}
}
