#include "platform/pc/PcJson.hpp"
#include "platform/pc/PcPlayerProfiles.hpp"
#include "platform/pc/CProfile.hpp"
#include <cstdio>
#include <filesystem>
#include <fstream>

#define REQUIRE_MANIFEST(x) do { if (!(x)) { std::printf("FAIL line %d: %s\n", __LINE__, #x); return 1; } } while (0)
// Launch with live_manifest.json, LCE_PROFILE_ID=primary and an isolated
// LCE_LIVE_DIR containing accounts/<primary uuid>/auth.state set to ready.
static int RunLiveManifestRegression()
{
    JsonValue json;
    REQUIRE_MANIFEST(PcJsonParse("{\"yes\":true,\"no\":false}", json));
    REQUIRE_MANIFEST(json.members.at(L"yes").text == L"true");
    REQUIRE_MANIFEST(json.members.at(L"no").text == L"false");
    const auto profiles = PcReadPlayerProfiles();
    REQUIRE_MANIFEST(profiles.size() == 6);
    REQUIRE_MANIFEST(profiles[0].available && profiles[1].available);
    REQUIRE_MANIFEST(!profiles[2].available && !profiles[3].available && !profiles[4].available);
    REQUIRE_MANIFEST(profiles[5].available && !profiles[5].live);
    // The real startup must sign in the selected Live identity without a dialog.
    REQUIRE_MANIFEST(gProfileInstance->IsSignedIn(0));
    REQUIRE_MANIFEST(PcAssignedProfile(0) && PcAssignedProfile(0)->id == "primary");
    REQUIRE_MANIFEST(PcAssignedProfile(0)->live);
    REQUIRE_MANIFEST(gProfileInstance->QuadrantOfflineXUID(0).toString() == L"11111111111111111111111111111111");
    REQUIRE_MANIFEST(!PcProfileAvailable(profiles[0]));
    REQUIRE_MANIFEST(PcProfileAvailable(profiles[1]));
    REQUIRE_MANIFEST(gProfileInstance->SignInAs(-1, &profiles[1]) == 1);
    REQUIRE_MANIFEST(PcAssignedProfile(1)->id == "secondary");
    for (int i : {2, 3, 4}) REQUIRE_MANIFEST(!PcProfileAvailable(profiles[i]));
    REQUIRE_MANIFEST(gProfileInstance->SignInAs(-1, &profiles[5]) == 2);
    const auto state = std::filesystem::u8path(std::getenv("LCE_LIVE_DIR")) / "accounts" / profiles[1].uuid / "auth.state";
    std::ofstream(state) << "expired";
    REQUIRE_MANIFEST(!PcProfileSessionReady(profiles[1]));
    REQUIRE_MANIFEST(PcProfileSessionReady(profiles[0]));
    std::puts("PASS: launcher manifest signs in primary and secondary Live accounts, preserves offline and rejects unavailable sessions");
    return 0;
}
