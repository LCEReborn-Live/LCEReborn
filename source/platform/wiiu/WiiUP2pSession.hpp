#ifndef PLATFORM_WIIU_WIIUP2PSESSION_HPP
#define PLATFORM_WIIU_WIIUP2PSESSION_HPP

#include "platform/wiiu/WiiURtcHttp.hpp"
#include <vector>

// Game-thread owner. Transport callbacks must be delivered on that thread.
class WiiUP2pSession
{
public:
    enum class Status { Creating, Negotiating, Ready, Failed, Cancelled };
    using StartTransport = std::function<bool(const std::vector<std::string>&)>;
    WiiUP2pSession(unsigned int owner, const std::string& hostId, long long now,
                   StartTransport start, lcenet::RtcSignaling::Signal signal,
                   std::function<void()> close);
    // Accept an already-authorized host offer. Caller must reject unsupported route_commit.
    WiiUP2pSession(const std::string& attemptId, const std::vector<std::string>& servers, long long now,
                   StartTransport start, lcenet::RtcSignaling::Signal signal,
                   std::function<void()> close);
    ~WiiUP2pSession();
    void Tick(long long now);
    bool Description(const std::string& sdp);
    bool Candidate(const std::string& candidate, const std::string& mid);
    // Call only on application-level READY received over the open DataChannel.
    void Ready();
    void Cancel();
    Status GetStatus() const;
    WiiUP2pSession(const WiiUP2pSession&) = delete;
    WiiUP2pSession& operator=(const WiiUP2pSession&) = delete;
private:
    struct State;
    std::shared_ptr<State> m_state;
};
#endif
