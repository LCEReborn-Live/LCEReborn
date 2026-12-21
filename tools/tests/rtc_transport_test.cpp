#include "net/RtcTransport.hpp"
#include <chrono>
#include <thread>
#include <cstdio>

int main()
{
    lcenet::RtcTransport guest, host;
    if (!host.Start(false, {}) || !guest.Start(true, {})) return 1;
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(20);
    bool sent = false, ready = false, payload = false;
    while (std::chrono::steady_clock::now() < deadline)
    {
        for (int side = 0; side < 2; ++side)
        {
            auto& from = side ? host : guest;
            auto& to = side ? guest : host;
            lcenet::RtcTransport::Event event;
            while (from.Pop(event))
            {
                if (event.type == lcenet::RtcTransport::Event::Failed) return 2;
                if (event.type == lcenet::RtcTransport::Event::Description
                    || event.type == lcenet::RtcTransport::Event::Candidate)
                {
                    if (!to.Signal(event.type == lcenet::RtcTransport::Event::Description ? "description" : "candidate",
                                   event.data, event.extra)) return 3;
                }
                else if (event.type == lcenet::RtcTransport::Event::Message)
                {
                    if (side == 0 && !event.binary && event.data == "{\"v\":1,\"t\":\"app\",\"data\":{\"type\":\"ready\"}}") ready = true;
                    else if (side == 1 && event.binary && event.data == std::string("abc\0def", 7)) payload = true;
                    else return 4;
                }
            }
        }
        if (!sent && host.Open() && guest.Open())
        {
            if (!host.Send("{\"v\":1,\"t\":\"app\",\"data\":{\"type\":\"ready\"}}", false)
                || !guest.Send(std::string("abc\0def", 7), true)) return 5;
            sent = true;
        }
        if (ready && payload)
        {
            guest.Close(); host.Close();
            std::puts("Real libdatachannel: SDP/ICE, DataChannel, READY text, binary NUL and close passed");
            return 0;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    std::fputs("RTC connection timed out\n", stderr);
    return 6;
}
