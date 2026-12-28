#include "platform/switch/SwitchRuntime.hpp"
#include "game/core/System.hpp"
#include "game/core/VideoSettings.hpp"
#include "platform/pc/Log.hpp"

#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <cwchar>
#include <dirent.h>
#include <switch.h>
#include <sys/stat.h>
#include <unistd.h>

namespace
{
const Logger kPerformanceLog("Switch performance");
constexpr std::uint64_t kReportIntervalNs = 10000000000ULL;
constexpr double kNsPerMs = 1000000.0;
// Written and reported by the chunk update thread.
unsigned int sRebuiltChunks = 0;
std::uint64_t sMeshTotal = 0, sMeshMax = 0;
}

void SwitchRecordFrame(std::uint64_t frameNs, std::uint64_t presentNs)
{
    // Called only by the main thread.
    constexpr unsigned int lastBucket = 100;
    static unsigned int frameBuckets[lastBucket + 1] = {};
    static std::uint64_t frameTotal = 0, frameMax = 0, presentTotal = 0;
    static unsigned int samples = 0, over20Ms = 0, over33Ms = 0;
    static int distance = VideoSettings::GetRenderDistance();
    const int currentDistance = VideoSettings::GetRenderDistance();
    if (distance != currentDistance)
    {
        distance = currentDistance;
        frameTotal = frameMax = presentTotal = 0;
        samples = over20Ms = over33Ms = 0;
        std::fill_n(frameBuckets, lastBucket + 1, 0);
    }

    ++samples;
    if (frameNs > 20000000ULL)
        ++over20Ms;
    if (frameNs > 33333333ULL)
        ++over33Ms;
    const auto bucket = std::min<std::uint64_t>((frameNs + 999999) / 1000000, lastBucket);
    ++frameBuckets[bucket];
    frameTotal += frameNs;
    frameMax = std::max(frameMax, frameNs);
    presentTotal += presentNs;
    if (frameTotal < kReportIntervalNs)
        return;

    const auto threshold = (samples * 95 + 99) / 100;
    unsigned int cumulative = 0;
    unsigned int p95 = 0;
    while (p95 < lastBucket && (cumulative += frameBuckets[p95]) < threshold)
        ++p95;

    unsigned long long memoryUsed = 0, memoryTotal = 0;
    const bool hasMemory = SwitchMemoryUsage(&memoryUsed, &memoryTotal);
    LOG_INFO(kPerformanceLog,
             "distance=%d frames=%u fps=%.1f over_20ms=%u over_33ms=%u frame_ms_avg=%.2f frame_ms_p95_bucket=%u "
             "frame_ms_max=%.2f work_ms_avg=%.2f present_ms_avg=%.2f memory_status=%s",
             distance, samples, samples * 1000000000.0 / frameTotal, over20Ms, over33Ms,
             frameTotal / (samples * kNsPerMs), p95, frameMax / kNsPerMs,
             (frameTotal - presentTotal) / (samples * kNsPerMs), presentTotal / (samples * kNsPerMs),
             hasMemory ? "available" : "unavailable");
    if (hasMemory)
        LOG_INFO(kPerformanceLog, "memory_used_mib=%.1f memory_total_mib=%.1f memory_percent=%.1f",
                 memoryUsed / (1024.0 * 1024.0), memoryTotal / (1024.0 * 1024.0),
                 memoryTotal ? memoryUsed * 100.0 / memoryTotal : 0.0);
    frameTotal = frameMax = presentTotal = 0;
    samples = over20Ms = over33Ms = 0;
    std::fill_n(frameBuckets, lastBucket + 1, 0);
}

void SwitchRecordChunkMesh(std::uint64_t elapsedNs)
{
    ++sRebuiltChunks;
    sMeshTotal += elapsedNs;
    sMeshMax = std::max(sMeshMax, elapsedNs);
}

void SwitchRecordChunkBatch(std::uint64_t elapsedNs, unsigned int passes)
{
    // Called only by the chunk update thread.
    static std::uint64_t reportAt = System::processTimeInNanoSecs() + kReportIntervalNs;
    static std::uint64_t total = 0, maximum = 0;
    static unsigned int batches = 0, totalPasses = 0;
    ++batches;
    totalPasses += passes;
    total += elapsedNs;
    maximum = std::max(maximum, elapsedNs);
    const auto now = System::processTimeInNanoSecs();
    if (now < reportAt)
        return;
    LOG_INFO(kPerformanceLog,
             "chunk_batches=%u passes=%u rebuilt=%u batch_ms_avg=%.2f batch_ms_max=%.2f mesh_ms_avg=%.2f mesh_ms_max=%.2f",
             batches, totalPasses, sRebuiltChunks, total / (batches * kNsPerMs), maximum / kNsPerMs,
             sRebuiltChunks ? sMeshTotal / (sRebuiltChunks * kNsPerMs) : 0.0, sMeshMax / kNsPerMs);
    reportAt = now + kReportIntervalNs;
    total = maximum = 0;
    batches = totalPasses = sRebuiltChunks = 0;
    sMeshTotal = sMeshMax = 0;
}

bool SwitchEnterGameDirectory()
{
    // Mount before changing directories so libnx can resolve a relative NRO path.
    if (R_FAILED(romfsInit()))
        romfsMountFromCurrentProcess("romfs");

    // A single-file install may be launched directly from /switch.
    mkdir("sdmc:/switch", 0777);
    mkdir("sdmc:/switch/LCEReborn", 0777);
    return chdir("sdmc:/switch/LCEReborn") == 0;
}

void SwitchLogStartupStage(const char* stage)
{
    static const Logger log("Switch startup");
    LOG_INFO(log, "%s", stage);
    Log::Flush();
}

std::wstring SwitchProbeMinecraftSwitchEditionSave()
{
    static const Logger log("Switch save import");
    constexpr u64 kMinecraftSwitchEditionTitleId = 0x01006BD001E06000ULL;
    const auto error = [](const char* stage, unsigned int code, const wchar_t* message) {
        LOG_WARN(log, "stage=%s code=0x%08X", stage, code);
        wchar_t text[256];
        std::swprintf(text, 256, L"%ls\nError: 0x%08X", message, code);
        return std::wstring(text);
    };
    LOG_INFO(log, "Checking Minecraft: Nintendo Switch Edition save access");
    Result result = accountInitialize(AccountServiceType_Application);
    if (R_FAILED(result))
        return error("account_init", result, L"Could not open the Switch account service.");

    AccountUid user{};
    result = accountGetPreselectedUser(&user);
    accountExit();
    if (R_FAILED(result))
        return error("account_user", result, L"Could not identify the selected Switch user.");

    result = fsdevMountSaveDataReadOnly("mcsource", kMinecraftSwitchEditionTitleId, user);
    if (R_FAILED(result))
        return error("mount_read_only", result, L"Could not open the Minecraft: Nintendo Switch Edition save.");

    DIR* directory = opendir("mcsource:/");
    if (directory == nullptr)
    {
        const int openError = errno;
        fsdevUnmountDevice("mcsource");
        return error("open_root_errno", openError, L"Save opened, but its folder could not be listed.");
    }

    unsigned int entries = 0;
    int readError;
    for (;;)
    {
        errno = 0;
        const dirent* entry = readdir(directory);
        if (entry == nullptr)
        {
            readError = errno;
            break;
        }
        if (entry->d_name[0] == '.')
            continue;
        ++entries;
        LOG_INFO(log, "save_entry=%s", entry->d_name);
    }
    closedir(directory);
    fsdevUnmountDevice("mcsource");
    if (readError != 0)
        return error("read_root_errno", readError, L"Could not finish reading the save folder.");

    LOG_INFO(log, "stage=complete root_entries=%u", entries);
    if (entries == 0)
        return L"Save opened, but no files were found.";
    return L"Save files are readable. This QA build checks access only; no world was imported.";
}

void SwitchShowStartupError(const std::string& message)
{
    consoleInit(nullptr);
    std::printf("LCEReborn\n\n%s\n\nPress A to exit.\n", message.c_str());
    padConfigureInput(1, HidNpadStyleSet_NpadStandard);
    PadState pad;
    padInitializeDefault(&pad);
    while (appletMainLoop())
    {
        padUpdate(&pad);
        if (padGetButtonsDown(&pad) & HidNpadButton_A)
            break;
        consoleUpdate(nullptr);
    }
    consoleExit(nullptr);
}

bool SwitchMemoryUsage(unsigned long long* used, unsigned long long* total)
{
    u64 processUsed;
    u64 processTotal;
    if (R_FAILED(svcGetInfo(&processUsed, InfoType_UsedMemorySize, CUR_PROCESS_HANDLE, 0))
        || R_FAILED(svcGetInfo(&processTotal, InfoType_TotalMemorySize, CUR_PROCESS_HANDLE, 0)))
        return false;
    *used = processUsed;
    *total = processTotal;
    return true;
}
