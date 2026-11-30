#include "game/core/VideoSettings.hpp"
#if LCE_PLATFORM_WIIU
#include "platform/wiiu/CStorage.hpp"
CStorage storage;
C4JStorage* gStorage = &storage;
#endif
#include <cassert>
#include <fstream>
#include <iostream>

int main()
{
    const char* path = "regression-video.txt";
#if LCE_PLATFORM_WIIU
    const int max = 12;
#else
    const int max = 32;
#endif
    for (int value : {2, 4, 6, 8, 10, 12, 4, 12})
    {
        VideoSettings::SetRenderDistance(value);
        assert(VideoSettings::GetRenderDistance() == value);
        assert(VideoSettings::GetViewDistanceForPlayers(1) == value);
        assert(VideoSettings::GetViewDistanceForPlayers(4) == (value < 4 ? 2 : value / 2));
    }
    for (int legacy : {16, 24, 32})
    {
        VideoSettings::SetRenderDistance(legacy);
        assert(VideoSettings::GetRenderDistance() == (legacy > max ? max : legacy));
        const auto text = "RenderDistance = " + std::to_string(legacy) + "\nSimulationDistance = 24\n";
#if LCE_PLATFORM_WIIU
        storage.stored = text;
#else
        std::ofstream(path) << text;
#endif
        VideoSettings::Load(path);
        assert(VideoSettings::GetRenderDistance() == (legacy > max ? max : legacy));
        assert(VideoSettings::GetSimulationDistance() == 24);
    }
    VideoSettings::SetRenderDistance(4);
#if LCE_PLATFORM_WIIU
    assert(storage.pending.find("RenderDistance = 4\n") != std::string::npos);
    storage.stored = storage.pending;
#endif
    VideoSettings::Load(path);
    assert(VideoSettings::GetRenderDistance() == 4);
    std::cout << "PASS: render request and saved values, cap " << max << ", split-screen, independent simulation.\n";
}
