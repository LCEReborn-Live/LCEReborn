#ifndef PLATFORM_PC_PCPLAYERPROFILES_HPP
#define PLATFORM_PC_PCPLAYERPROFILES_HPP

#include <string>
#include <vector>

struct PcPlayerProfile
{
    std::wstring name;
    std::wstring username;
    std::string uuid;
    std::string id, accountId, offlineUuid;
    bool live = false;
    bool available = true;
};

std::vector<PcPlayerProfile> PcReadPlayerProfiles();
const PcPlayerProfile* PcAssignedProfile(int player);
void PcAssignProfile(int player, const PcPlayerProfile* profile);
bool PcProfileAvailable(const PcPlayerProfile& profile);
bool PcProfileSessionReady(const PcPlayerProfile& profile);
std::string PcLivePlayerUuid(int player);

#endif
