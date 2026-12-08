#pragma once

#include <QString>
#include <condition_variable>
#include <mutex>
#include <thread>

namespace PcNativeLive
{
class Mapping
{
public:
    explicit Mapping(quint16 port);
    ~Mapping();
    QString Address();

private:
    void Run(quint16 port);
    bool Wait(int seconds);
    std::mutex mutex;
    std::condition_variable changed;
    bool stopping = false;
    QString address;
    std::thread worker;
};
}
