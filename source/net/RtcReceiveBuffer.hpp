#ifndef NET_RTCRECEIVEBUFFER_HPP
#define NET_RTCRECEIVEBUFFER_HPP

#include "net/RtcStreamWindow.hpp"
#include <algorithm>
#include <cstring>
#include <vector>

namespace lcenet
{
// Single-worker ownership: callbacks must be marshalled to that worker.
// Credits are committed only after the outgoing control message is accepted.
class RtcReceiveBuffer
{
public:
    RtcReceiveBuffer() : m_bytes(RtcStreamWindow::Capacity) {}
    size_t GrantBudget() const { return m_window.GrantBudget(); }
    bool Granted(size_t bytes) { return m_window.Granted(bytes); }

    bool Receive(const void* data, size_t bytes)
    {
        if (!data || !m_window.Received(bytes))
            return false;
        const size_t tail = (m_head + m_size) % m_bytes.size();
        const size_t first = std::min(bytes, m_bytes.size() - tail);
        std::memcpy(m_bytes.data() + tail, data, first);
        std::memcpy(m_bytes.data(), static_cast<const unsigned char*>(data) + first, bytes - first);
        m_size += bytes;
        return true;
    }

    size_t Read(void* data, size_t capacity)
    {
        if (!data || !capacity)
            return 0;
        const size_t count = std::min(capacity, m_size);
        const size_t first = std::min(count, m_bytes.size() - m_head);
        std::memcpy(data, m_bytes.data() + m_head, first);
        std::memcpy(static_cast<unsigned char*>(data) + first, m_bytes.data(), count - first);
        m_head = (m_head + count) % m_bytes.size();
        m_size -= count;
        m_window.Consumed(count);
        return count;
    }

    void RemoteFin() { m_window.RemoteFin(); }
    bool Eof() const { return m_window.ReceiveDrained(); }
    size_t Pending() const { return m_size; }

private:
    RtcStreamWindow m_window;
    std::vector<unsigned char> m_bytes;
    size_t m_head = 0;
    size_t m_size = 0;
};
}

#endif
