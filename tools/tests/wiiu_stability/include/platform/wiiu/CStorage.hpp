#pragma once
#include <string>

class C4JStorage {};
class CStorage : public C4JStorage
{
public:
    std::string stored;
    std::string pending;
    std::string ReadVideoSettings(const std::string&) { return stored; }
    void QueueVideoSettings(const std::string&, const std::string& contents) { pending = contents; }
};
extern C4JStorage* gStorage;
