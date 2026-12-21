#ifndef NET_RTCTRANSPORT_HPP
#define NET_RTCTRANSPORT_HPP
#include <memory>
#include <string>
#include <vector>

namespace lcenet
{
// Requires libdatachannel C API. Not enabled in Cafe until its runtime is linked.
class RtcTransport
{
public:
    struct Event
    {
        enum Type { Description, Candidate, Message, Failed } type;
        std::string data, extra;
        bool binary = false;
    };
    RtcTransport();
    ~RtcTransport();
    bool Start(bool guest, const std::vector<std::string>& stun);
    bool Signal(const std::string& type, const std::string& data, const std::string& extra);
    bool Pop(Event& event);
    bool Open() const;
    bool Send(const std::string& data, bool binary);
    void Close();
    RtcTransport(const RtcTransport&) = delete;
    RtcTransport& operator=(const RtcTransport&) = delete;
private:
    struct Impl;
    std::unique_ptr<Impl> m_impl;
};
}
#endif
