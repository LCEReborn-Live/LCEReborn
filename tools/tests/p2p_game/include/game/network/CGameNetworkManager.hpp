#pragma once
#include <string>
class CGameNetworkManager
{
public:
    static CGameNetworkManager sInstance;
    int JoinServerAddress(const std::string& address);
};
