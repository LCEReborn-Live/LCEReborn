#include "net/NetLink.hpp"
#include "platform/pc/PcJson.hpp"
#include "platform/wiiu/WiiULiveGames.hpp"
#include "platform/wiiu/WiiULiveSignIn.hpp"
#include <atomic>
#include <cassert>
#include <chrono>
#include <iostream>
#include <thread>

extern std::atomic<long long> clockOffset;
namespace
{
struct TicketCallbacks
{
    std::function<void()> started;
    std::function<bool()> cancelled;
    std::function<void(long, const std::string&)> complete;
} request;
}

namespace WiiULiveSignIn
{
bool RequestJoinTicket(const char*, const std::function<void()>& started,
                       const std::function<bool()>& cancelled,
                       const std::function<void(long, const std::string&)>& complete)
{
    request = {started, cancelled, complete};
    return true;
}
std::string RelaySeed(const std::string&) { return {}; }
}

unsigned int WiiULiveGames::TicketOwner(const std::string&) { return 1; }
bool PcJsonParse(const std::string&, JsonValue&) { return false; }

namespace lcenet
{
void ConsoleLog(const char*, ...) {}
TcpSocket::TcpSocket() : m_handle(kInvalid), m_tls(nullptr) {}
TcpSocket::~TcpSocket() {}
void TcpSocket::Close() {}
void TcpSocket::Shutdown() {}
void TcpSocket::Swap(TcpSocket&) {}
bool TcpSocket::SendAll(const void*, size_t) { assert(false); return false; }
int TcpSocket::Receive(void*, size_t, int) { assert(false); return -1; }
bool TcpSocket::Connect(const Address&, int, const CancelFlag&, std::string&) { assert(false); return false; }
bool TcpSocket::EnableRelayTls(const std::string&, const std::string&, int, const CancelFlag&, std::string*)
{
    assert(false);
    return false;
}
bool Resolve(const std::string&, Address&, std::string&) { assert(false); return false; }
}

void RunNetTests()
{
    {
        lcenet::Link stoppedWriter(1, nullptr);
        for (unsigned int i = 0; i < 10000 && !stoppedWriter.IsClosed(); ++i)
            stoppedWriter.Send(0, 0, nullptr, 0);
        assert(stoppedWriter.IsClosed() && stoppedWriter.QueuedFrames() < 10000);
        assert(stoppedWriter.Error() == "Outgoing network queue exceeded its limit.");
    }
    {
        lcenet::Link stoppedWriter(1, nullptr);
        std::vector<unsigned char> frame(16 * 1024 * 1024);
        stoppedWriter.Send(0, 0, frame.data(), frame.size());
        assert(!stoppedWriter.IsClosed() && stoppedWriter.QueuedFrames() == 1);
        stoppedWriter.Send(0, 0, frame.data(), frame.size());
        assert(stoppedWriter.IsClosed() && stoppedWriter.QueuedFrames() == 1);
    }
    {
        lcenet::Link join(1, nullptr);
        join.Connect("live-direct:1@127.0.0.1:25570");
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
        clockOffset += 6000;
        request.started();
        request.complete(409, "opaque response");
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(2);
        while (!join.IsClosed() && std::chrono::steady_clock::now() < deadline)
            std::this_thread::yield();
        assert(join.Error() == "Live join ticket: unexpected Live response (HTTP 409).");
        assert(request.cancelled());
        request = {};
        clockOffset = 0;
    }
    {
        lcenet::Link cancelled(1, nullptr);
        cancelled.Connect("live-direct:1@127.0.0.1:25570");
        cancelled.Close();
        assert(request.cancelled());
        request = {};
    }
    std::cout << "PASS: bounded game link queues and cancellable Live join ticket stages.\n";
}
