#ifndef LCE_PC_NATIVE_LIVE_HPP
#define LCE_PC_NATIVE_LIVE_HPP

#include <memory>

class QByteArray;
class QString;

namespace PcNativeLive
{
enum class AccountState
{
    Ready,
    Expired,
    Unavailable
};
AccountState VerifyAccountResponse(int status, bool complete, const QByteArray& body, const QString& id,
                                   const QString& username);

class Session
{
public:
    Session();
    ~Session();
    bool Start(const char* executable);
    void Stop();

private:
    struct Impl;
    std::unique_ptr<Impl> mImpl;
};
}

#endif
