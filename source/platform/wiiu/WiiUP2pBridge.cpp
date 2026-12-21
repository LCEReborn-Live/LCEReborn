#include "platform/wiiu/WiiUP2pBridge.hpp"

WiiUP2pBridge::WiiUP2pBridge(std::unique_ptr<WiiUP2pStream> stream, lcenet::TcpSocket& socket)
    : m_stream(std::move(stream))
{
    m_socket.Swap(socket);
    if (!m_stream || !m_socket.SetNonBlocking()) { Cancel(); return; }
    m_stream->Attach();
}
WiiUP2pBridge::~WiiUP2pBridge() { Cancel(); }
void WiiUP2pBridge::Cancel()
{
    if (m_closed) return;
    m_closed = true;
    if (m_stream) m_stream->Cancel();
    m_socket.Close();
}
void WiiUP2pBridge::Tick(long long now)
{
    if (m_closed) return;
    m_stream->Tick(now);
    if (m_stream->Failed()) { Cancel(); return; }
    if (!m_stream->Ready()) return;
    char buffer[16384];
    // At most one chunk in each direction per tick; no socket wait on game thread.
    if (m_toRtc.empty() && !m_inputEnded)
    {
        const int count = m_socket.Receive(buffer, sizeof(buffer), 0);
        if (count < 0) m_inputEnded = true;
        else if (count > 0) m_toRtc.assign(buffer, static_cast<size_t>(count));
    }
    if (!m_toRtc.empty())
        m_toRtc.erase(0, m_stream->Write(m_toRtc.data(), m_toRtc.size()));
    if (m_inputEnded && m_toRtc.empty()) m_stream->Finish();
    if (m_toGame.empty())
    {
        const size_t count = m_stream->Read(buffer, sizeof(buffer));
        m_toGame.assign(buffer, count);
    }
    if (!m_toGame.empty())
    {
        const int count = m_socket.SendSome(m_toGame.data(), m_toGame.size());
        if (count < 0) { Cancel(); return; }
        m_toGame.erase(0, static_cast<size_t>(count));
    }
    if (m_stream->Eof() && m_toGame.empty() && !m_outputEnded)
    { m_socket.ShutdownWrite(); m_outputEnded = true; }
    if (m_stream->Finished() && m_toGame.empty()) Cancel();
}
