#ifndef PLATFORM_WIIU_WIIUP2PHOSTING_HPP
#define PLATFORM_WIIU_WIIUP2PHOSTING_HPP
#include <string>
namespace WiiUP2pHosting
{
void Tick(bool hosting, const std::string& metadata, unsigned short gamePort);
void Stop();
}
#endif
