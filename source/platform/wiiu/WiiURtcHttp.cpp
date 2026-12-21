#include "platform/wiiu/WiiURtcHttp.hpp"
#include "platform/wiiu/WiiULiveSignIn.hpp"

WiiURtcHttp::WiiURtcHttp() : m_cancelled(std::make_shared<std::atomic<bool>>(false)) {}
WiiURtcHttp::~WiiURtcHttp() { Cancel(); }
void WiiURtcHttp::Cancel() { m_cancelled->store(true); }

lcenet::RtcSignaling::Request WiiURtcHttp::Request() const
{
    auto cancelled = m_cancelled;
    return [cancelled](const std::string& method, const std::string& path, const std::string& body,
                       lcenet::RtcSignaling::Completion complete) {
        // Teardown must survive cancellation of all previous polling and send requests.
        const bool release = method == "DELETE";
        if (release) cancelled->store(true);
        if (!release && cancelled->load()) return false;
        return WiiULiveSignIn::RequestApiMethod(method.c_str(), path.c_str(), body,
            [cancelled, release] { return !release && cancelled->load(); },
            [cancelled, release, complete](long status, const std::string& response) {
                if (release || !cancelled->load()) complete(status, response);
            });
    };
}
