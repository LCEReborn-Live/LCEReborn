#ifndef PLATFORM_WIIU_WIIUP2PJOIN_HPP
#define PLATFORM_WIIU_WIIUP2PJOIN_HPP
#include <string>
namespace WiiUP2pJoin
{
bool Start(unsigned int owner, const std::string& hostId, const std::string& fallback);
void Tick();
void Cancel();
}
#endif
