#include "LiveMapping.hpp"

#include <QHostAddress>
#include <miniupnpc.h>
#include <upnpcommands.h>

namespace PcNativeLive
{
Mapping::Mapping(quint16 port)
    : worker([this, port] {
          Run(port);
      })
{
}

Mapping::~Mapping()
{
    {
        std::lock_guard<std::mutex> lock(mutex);
        stopping = true;
    }
    changed.notify_all();
    worker.join();
}

QString Mapping::Address()
{
    std::lock_guard<std::mutex> lock(mutex);
    return address;
}

bool Mapping::Wait(int seconds)
{
    std::unique_lock<std::mutex> lock(mutex);
    return changed.wait_for(lock, std::chrono::seconds(seconds), [this] {
        return stopping;
    });
}

void Mapping::Run(quint16 number)
{
    const auto port = QByteArray::number(number);
    do
    {
        int error = 0;
        UPNPDev* list = upnpDiscover(2000, nullptr, nullptr, 0, 0, 2, &error);
        UPNPUrls urls{};
        IGDdatas data{};
        char lan[64]{}, wan[64]{};
        const int igd = list ? UPNP_GetValidIGD(list, &urls, &data, lan, sizeof(lan), wan, sizeof(wan)) : 0;
        freeUPNPDevlist(list);
        QHostAddress external{QString::fromLatin1(wan)};
        if (igd == 1 && external.protocol() == QAbstractSocket::IPv4Protocol && external.isGlobal()
            && !external.isPrivateUse() && !external.isInSubnet(QHostAddress("100.64.0.0"), 10))
        {
            auto add = [&](const char* lease) {
                return UPNP_AddPortMapping(urls.controlURL, data.first.servicetype, port, port, lan, "LCEReborn Live",
                                           "TCP", nullptr, lease);
            };
            error = add("3600");
            const bool permanent = error == 725;
            if (permanent)
                error = add("0");
            if (!error)
            {
                {
                    std::lock_guard<std::mutex> lock(mutex);
                    address = external.toString();
                }
                while (!Wait(1800) && (permanent || add("3600") == 0))
                {
                }
                {
                    std::lock_guard<std::mutex> lock(mutex);
                    address.clear();
                }
                UPNP_DeletePortMapping(urls.controlURL, data.first.servicetype, port, "TCP", nullptr);
            }
        }
        if (igd)
            FreeUPNPUrls(&urls);
    } while (!Wait(300));
}
}
