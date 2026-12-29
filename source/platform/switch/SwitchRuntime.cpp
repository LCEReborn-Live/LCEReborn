#include "platform/switch/SwitchRuntime.hpp"
#include "game/core/System.hpp"
#include "game/core/VideoSettings.hpp"
#include "platform/pc/Log.hpp"

#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <cwchar>
#include <dirent.h>
#include <fcntl.h>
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

namespace
{
const Logger kSaveImportLog("Switch save import");
constexpr char kBackupRoot[] = "sdmc:/switch/LCEReborn/backups";

int CopySaveTree(const std::string& source, const std::string& destination, unsigned int& files)
{
    DIR* directory = opendir(source.c_str());
    if (directory == nullptr)
        return errno;

    int error = 0;
    while (error == 0)
    {
        errno = 0;
        const dirent* entry = readdir(directory);
        if (entry == nullptr)
        {
            error = errno;
            break;
        }
        if (std::strcmp(entry->d_name, ".") == 0 || std::strcmp(entry->d_name, "..") == 0)
            continue;

        const auto from = source + (source.back() == '/' ? "" : "/") + entry->d_name;
        const auto to = destination + "/" + entry->d_name;
        struct stat info{};
        if (stat(from.c_str(), &info) != 0)
            error = errno;
        else if (S_ISDIR(info.st_mode))
        {
            if (mkdir(to.c_str(), 0777) != 0)
                error = errno;
            else
                error = CopySaveTree(from, to, files);
        }
        else if (!S_ISREG(info.st_mode))
            error = EINVAL;
        else
        {
            FILE* input = std::fopen(from.c_str(), "rb");
            if (input == nullptr)
                error = errno;
            else
            {
                const int output = open(to.c_str(), O_WRONLY | O_CREAT | O_EXCL, 0666);
                if (output < 0)
                    error = errno;
                else
                {
                    char buffer[8192];
                    std::uint64_t copied = 0;
                    while (const auto bytes = std::fread(buffer, 1, sizeof(buffer), input))
                    {
                        if (write(output, buffer, bytes) != static_cast<ssize_t>(bytes))
                        {
                            error = errno ? errno : EIO;
                            break;
                        }
                        copied += bytes;
                    }
                    if (error == 0 && (std::ferror(input) || copied != static_cast<std::uint64_t>(info.st_size)))
                        error = EIO;
                    if (error == 0 && fsync(output) != 0)
                        error = errno;
                    if (close(output) != 0 && error == 0)
                        error = errno;
                    if (error == 0)
                        ++files;
                }
                std::fclose(input);
            }
        }
        if (error != 0)
            LOG_WARN(kSaveImportLog, "copy_failed path=%s errno=%d", from.c_str(), error);
        else
            LOG_INFO(kSaveImportLog, "backup_entry=%s", from.c_str());
    }
    if (closedir(directory) != 0 && error == 0)
        error = errno;
    return error;
}
}

std::wstring SwitchImportMinecraftSwitchEditionSave(bool& imported)
{
    imported = false;
    constexpr u64 kMinecraftSwitchEditionTitleId = 0x01006BD001E06000ULL;
    const auto error = [](const char* stage, unsigned int code, const wchar_t* message) {
        LOG_WARN(kSaveImportLog, "stage=%s code=0x%08X", stage, code);
        Log::Flush();
        wchar_t text[256];
        std::swprintf(text, 256, L"%ls\nError: 0x%08X", message, code);
        return std::wstring(text);
    };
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

    if (mkdir(kBackupRoot, 0777) != 0 && errno != EEXIST)
    {
        const int mkdirError = errno;
        fsdevUnmountDevice("mcsource");
        return error("backup_root", mkdirError, L"Could not create the backup folder on the SD card.");
    }

    const auto id = std::to_string(armGetSystemTick());
    const auto pending = std::string(kBackupRoot) + "/.pending-" + id;
    if (mkdir(pending.c_str(), 0777) != 0)
    {
        const int mkdirError = errno;
        fsdevUnmountDevice("mcsource");
        return error("backup_directory", mkdirError, L"Could not start a backup on the SD card.");
    }

    unsigned int files = 0;
    const int copyError = CopySaveTree("mcsource:/", pending, files);
    fsdevUnmountDevice("mcsource");
    if (copyError != 0)
    {
        LOG_WARN(kSaveImportLog, "incomplete_backup=%s", pending.c_str());
        return error("backup_copy", copyError, L"Backup incomplete. No world was imported.");
    }
    if (files == 0)
        return error("empty_save", 0, L"The save contains no files. No world was imported.");

    const auto backup = std::string(kBackupRoot) + "/NSWE-" + id;
    if (rename(pending.c_str(), backup.c_str()) != 0)
        return error("backup_publish", errno, L"Could not finalize the backup folder. No world was imported.");

    LOG_INFO(kSaveImportLog, "stage=backup_complete files=%u path=%s", files, backup.c_str());
    Log::Flush();
    return SwitchConvertMinecraftSwitchEditionBackup(backup, imported) + L"\nBackup:\n"
        + std::wstring(backup.begin(), backup.end());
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
