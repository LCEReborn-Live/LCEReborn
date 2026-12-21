#ifndef PLATFORM_WIIU_WIIUP2PHOST_HPP
#define PLATFORM_WIIU_WIIUP2PHOST_HPP
#include "platform/wiiu/WiiUP2pSession.hpp"

class WiiUP2pHost
{
public:
    using Accept = std::function<std::unique_ptr<WiiUP2pSession>(
        const std::string&, const std::vector<std::string>&, long long)>;
    // metadata is the world listing object. Host advertises non-deferred routes only.
    WiiUP2pHost(const std::string& metadata, Accept accept);
    ~WiiUP2pHost();
    void Tick(long long now);
    // Stops renewing registration; listing removal remains the world owner's job.
    void Cancel();
    size_t Sessions() const;
    WiiUP2pHost(const WiiUP2pHost&) = delete;
    WiiUP2pHost& operator=(const WiiUP2pHost&) = delete;
private:
    struct State;
    std::shared_ptr<State> m_state;
};
#endif
