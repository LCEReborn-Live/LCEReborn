#include "net/NetSocket.hpp"
#include <cassert>
#include <utility>
namespace lcenet {
int tlsSocketSwaps = 0;
TcpSocket::TcpSocket() : m_handle(kInvalid), m_tls(nullptr) {}
TcpSocket::~TcpSocket() {}
void TcpSocket::Swap(TcpSocket& other) {
    ++tlsSocketSwaps;
    std::swap(m_handle, other.m_handle);
}
// Every tested handshake is cancelled or fails RNG before performing I/O.
bool TcpSocket::SendAll(const void*, size_t) { assert(false); return false; }
int TcpSocket::Receive(void*, size_t, int) { assert(false); return -1; }
void TcpSocket::Shutdown() {}
}
