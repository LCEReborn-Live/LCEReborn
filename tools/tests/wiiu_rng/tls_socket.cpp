#include "net/NetSocket.hpp"
#include <cassert>
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <utility>
namespace lcenet {
int tlsSocketSwaps = 0;
namespace {
std::mutex socketLock;
std::condition_variable socketChanged;
bool exerciseIo = false;
bool waiting = false;
bool shutdown = false;
}

void StartTlsSocketTest()
{
    std::lock_guard<std::mutex> lock(socketLock);
    exerciseIo = true;
    waiting = shutdown = false;
}

bool WaitForTlsSocketReader()
{
    std::unique_lock<std::mutex> lock(socketLock);
    return socketChanged.wait_for(lock, std::chrono::seconds(2), [] { return waiting; });
}

TcpSocket::TcpSocket() : m_handle(kInvalid), m_tls(nullptr) {}
TcpSocket::~TcpSocket() {}
void TcpSocket::Swap(TcpSocket& other) {
    ++tlsSocketSwaps;
    std::swap(m_handle, other.m_handle);
}
bool TcpSocket::SendAll(const void*, size_t size)
{
    std::lock_guard<std::mutex> lock(socketLock);
    assert(exerciseIo && size > 0);
    return !shutdown;
}

int TcpSocket::Receive(void*, size_t, int timeoutMs)
{
    return WaitReadable(timeoutMs) ? -1 : 0;
}

bool TcpSocket::WaitReadable(int timeoutMs) const
{
    std::unique_lock<std::mutex> lock(socketLock);
    assert(exerciseIo);
    waiting = true;
    socketChanged.notify_all();
    return socketChanged.wait_for(lock, std::chrono::milliseconds(timeoutMs), [] { return shutdown; });
}

void TcpSocket::Shutdown()
{
    std::lock_guard<std::mutex> lock(socketLock);
    shutdown = true;
    socketChanged.notify_all();
}
}
