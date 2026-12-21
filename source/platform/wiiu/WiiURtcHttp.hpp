#ifndef PLATFORM_WIIU_WIIURTCHTTP_HPP
#define PLATFORM_WIIU_WIIURTCHTTP_HPP

#include "net/RtcSignaling.hpp"
#include <atomic>
#include <memory>

// One adapter per negotiation. Owner-thread calls; cancellation also runs on HTTP worker.
class WiiURtcHttp
{
public:
    WiiURtcHttp();
    ~WiiURtcHttp();
    lcenet::RtcSignaling::Request Request() const;
    void Cancel();
    WiiURtcHttp(const WiiURtcHttp&) = delete;
    WiiURtcHttp& operator=(const WiiURtcHttp&) = delete;
private:
    std::shared_ptr<std::atomic<bool>> m_cancelled;
};
#endif
