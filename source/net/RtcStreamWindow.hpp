#ifndef NET_RTCSTREAMWINDOW_HPP
#define NET_RTCSTREAMWINDOW_HPP

#include <stddef.h>

namespace lcenet
{
// Byte accounting for lcereborn-stream-v1. Owned by one transport worker.
// Update accounting only after the corresponding channel send succeeds.
class RtcStreamWindow
{
public:
    enum { Capacity = 256 * 1024, Chunk = 16 * 1024 };

    bool AcceptCredit(size_t bytes)
    {
        if (!bytes || bytes > Capacity - m_sendCredit)
            return false;
        m_sendCredit += bytes;
        return true;
    }

    size_t SendBudget() const
    {
        return m_localFin ? 0 : (m_sendCredit < Chunk ? m_sendCredit : static_cast<size_t>(Chunk));
    }

    bool Sent(size_t bytes)
    {
        if (!bytes || bytes > SendBudget())
            return false;
        m_sendCredit -= bytes;
        return true;
    }

    size_t GrantBudget() const
    {
        return m_remoteFin ? 0 : Capacity - m_receiveCredit - m_pending;
    }

    bool Granted(size_t bytes)
    {
        if (!bytes || bytes > GrantBudget())
            return false;
        m_receiveCredit += bytes;
        return true;
    }

    bool Received(size_t bytes)
    {
        if (m_remoteFin || !bytes || bytes > Chunk || bytes > m_receiveCredit)
            return false;
        m_receiveCredit -= bytes;
        m_pending += bytes;
        return true;
    }

    bool Consumed(size_t bytes)
    {
        if (bytes > m_pending)
            return false;
        m_pending -= bytes;
        return true;
    }

    void LocalFin() { m_localFin = true; }
    void RemoteFin() { m_remoteFin = true; }
    bool ReceiveDrained() const { return m_remoteFin && m_pending == 0; }

private:
    size_t m_sendCredit = 0;
    size_t m_receiveCredit = 0;
    size_t m_pending = 0;
    bool m_localFin = false;
    bool m_remoteFin = false;
};
}

#endif
