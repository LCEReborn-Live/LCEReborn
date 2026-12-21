#ifndef PLATFORM_WIIU_WIIUP2PSTREAM_HPP
#define PLATFORM_WIIU_WIIUP2PSTREAM_HPP
#include "platform/wiiu/WiiUP2pSession.hpp"
#include "net/RtcTransport.hpp"
#include "net/RtcReceiveBuffer.hpp"

// Owner-thread byte stream. Host calls Attach only after its game socket connects.
class WiiUP2pStream
{
public:
    WiiUP2pStream(unsigned int owner, const std::string& host, long long now);
    WiiUP2pStream(const std::string& attempt, const std::vector<std::string>& servers, long long now);
    ~WiiUP2pStream();
    void Tick(long long now);
    void Attach() { m_attached = true; }
    size_t Write(const void* data, size_t size);
    size_t Read(void* data, size_t size) { return m_receive.Read(data, size); }
    void Finish() { m_finish = true; }
    void Cancel();
    bool Ready() const { return m_ready && !m_failed; }
    bool Failed() const { return m_failed; }
    bool Eof() const { return m_receive.Eof(); }
    bool Finished() const { return m_localFin && m_finAck && m_remoteFin && m_ackSent && Eof(); }
private:
    bool Control(const std::string& body);
    bool Message(const lcenet::RtcTransport::Event& event);
    lcenet::RtcTransport m_transport;
    std::unique_ptr<WiiUP2pSession> m_session;
    lcenet::RtcReceiveBuffer m_receive;
    lcenet::RtcStreamWindow m_send;
    bool m_guest = false, m_attached = false, m_ready = false, m_failed = false;
    bool m_finish = false, m_localFin = false, m_remoteFin = false, m_finAck = false, m_ackSent = false;
    long long m_finDeadline = 0;
};
#endif
