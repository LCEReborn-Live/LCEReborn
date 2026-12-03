#include "game/core/InfoBarManager.hpp"

#if LCE_PLATFORM_SWITCH
#include "game/core/System.hpp"
#include "platform/pc/Log.hpp"

#include <array>
#include <cstdint>

namespace
{
std::array<std::uint64_t, InfoBarManager::eTimingCagegory_Count> sStart{};
std::array<std::uint64_t, InfoBarManager::eTimingCagegory_Count> sTotal{};
}
#endif

void InfoBarManager::StartTimingCategory(eTimingCagegory eCategory)
{
#if LCE_PLATFORM_SWITCH
    sStart[eCategory] = System::processTimeInNanoSecs();
#endif
}

void InfoBarManager::EndTimingCategory(eTimingCagegory eCategory)
{
#if LCE_PLATFORM_SWITCH
    sTotal[eCategory] += System::processTimeInNanoSecs() - sStart[eCategory];
#endif
}

#if LCE_PLATFORM_SWITCH
void InfoBarManager::ReportSwitchTimings(unsigned int samples)
{
    const double nsPerMillisecond = 1000000.0 * samples;
    const auto mean = [nsPerMillisecond](eTimingCagegory category) { return sTotal[category] / nsPerMillisecond; };
    static const Logger log("Switch performance");
    LOG_INFO(log, "frame_phases_ms tick=%.2f world=%.2f cull=%.2f opaque=%.2f translucent=%.2f "
                  "entities=%.2f block_entities=%.2f particles=%.2f ui_tick=%.2f ui_draw=%.2f",
             mean(eTimingCagegory_WorldTick), mean(eTimingCagegory_WorldRender), mean(eTimingCagegory_ChunkCull),
             mean(eTimingCagegory_Terrain), mean(eTimingCagegory_TerrainTransparent), mean(eTimingCagegory_Entities),
             mean(eTimingCagegory_BlockEntities), mean(eTimingCagegory_Particles), mean(eTimingCagegory_UITick),
             mean(eTimingCagegory_UIRender));
    sTotal.fill(0);
}
#endif

void InfoBarManager::SetCommandBufferSize(float fSize)
{
}

void InfoBarManager::Render(float fWidth, float fHeight)
{
}
