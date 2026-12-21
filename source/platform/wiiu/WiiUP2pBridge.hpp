#ifndef PLATFORM_WIIU_WIIUP2PBRIDGE_HPP
#define PLATFORM_WIIU_WIIUP2PBRIDGE_HPP
#include "platform/wiiu/WiiUP2pStream.hpp"
#include "net/NetSocket.hpp"

// Takes ownership of an already-connected game TCP socket. Pump on the game thread.
class WiiUP2pBridge
{
public:
    WiiUP2pBridge(std::unique_ptr<WiiUP2pStream> stream, lcenet::TcpSocket& socket);
    ~WiiUP2pBridge();
    void Tick(long long now);
    void Cancel();
    bool Closed() const { return m_closed; }
private:
    std::unique_ptr<WiiUP2pStream> m_stream;
    lcenet::TcpSocket m_socket;
    std::string m_toRtc, m_toGame;
    bool m_closed = false, m_inputEnded = false, m_outputEnded = false;
};
#endif
