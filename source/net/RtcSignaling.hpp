#ifndef NET_RTCSIGNALING_HPP
#define NET_RTCSIGNALING_HPP

#include <functional>
#include <memory>
#include <string>

namespace lcenet
{
// Called and completed on one owner thread. HTTP adapters must preserve this rule.
class RtcSignaling
{
public:
    using Completion = std::function<void(long, const std::string&)>;
    using Request = std::function<bool(const std::string&, const std::string&, const std::string&, Completion)>;
    using Signal = std::function<bool(const std::string&, const std::string&, const std::string&)>;
    enum class Status { Negotiating, Ready, Failed, Cancelled };

    RtcSignaling(Request request, Signal receive, const std::string& path, bool guest, long long now);
    ~RtcSignaling();
    RtcSignaling(const RtcSignaling&) = delete;
    RtcSignaling& operator=(const RtcSignaling&) = delete;
    bool Description(const std::string& sdp);
    bool Candidate(const std::string& candidate, const std::string& mid);
    void Tick(long long now);
    void Ready();
    void Cancel();
    Status GetStatus() const;

private:
    struct State;
    std::shared_ptr<State> m_state;
};
}
#endif
