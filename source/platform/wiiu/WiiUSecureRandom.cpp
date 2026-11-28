#include "platform/wiiu/WiiUSecureRandom.hpp"

#if LCE_PLATFORM_WIIU
#include "platform/wiiu/WiiUMochaRandom.hpp"
#include <mocha/mocha.h>
#include <coreinit/debug.h>
#include <cstdio>

namespace WiiUSecureRandom
{
namespace
{
wiiu_rng::MochaRandom random;
OSMutex lifecycle;
bool initialized = false;
bool accepting = false;
bool ownsLibrary = false;
int initStatus = MOCHA_RESULT_LIB_UNINITIALIZED;

const char* StageName(wiiu_rng::MochaRandom::Stage stage)
{
    using Stage = wiiu_rng::MochaRandom::Stage;
    switch (stage)
    {
    case Stage::None: return "none";
    case Stage::NotInitialized: return "not-initialized";
    case Stage::InvalidArgument: return "invalid-argument";
    case Stage::Allocate: return "allocate";
    case Stage::AllocationContract: return "allocation-contract";
    case Stage::WritePath: return "write-path";
    case Stage::OpenCrypto: return "open-crypto";
    case Stage::Generate: return "generate";
    case Stage::ReadBack: return "read-back";
    case Stage::WipeRemote: return "wipe";
    case Stage::CloseCrypto: return "close";
    case Stage::Free: return "free";
    }
    return "unknown";
}
}

void InitializeBeforeWorkers()
{
    if (initialized) return;
    OSInitMutex(&lifecycle);
    initialized = true;
    initStatus = Mocha_InitLibrary();
    ownsLibrary = initStatus == MOCHA_RESULT_SUCCESS;
    if (ownsLibrary)
    {
        random.InitializeBeforeWorkers();
        accepting = true;
    }
    else
    {
        // Upstream can leave its initialized flag set after an API probe fails.
        // This is the only libmocha owner in the process.
        Mocha_DeInitLibrary();
        OSReport("LCE secure RNG unavailable: Mocha init status=%d\n", initStatus);
    }
}

bool Fill(void* output, size_t length, std::string& error)
{
    error.clear();
    if (!initialized)
    {
        wiiu_rng::MochaRandom::Erase(output, length);
        error = "Secure random backend was not initialized.";
        return false;
    }
    OSLockMutex(&lifecycle);
    bool success = false;
    if (!accepting)
    {
        wiiu_rng::MochaRandom::Erase(output, length);
        char message[192];
        std::snprintf(message, sizeof(message),
            "Secure random backend unavailable (Mocha init=%d). Compatible MochaPayload is required; networking may be shutting down.",
            initStatus);
        error = message;
    }
    else
    {
        const auto result = random.Fill(output, length);
        success = result.ok();
        if (!success)
        {
            char message[320];
            std::snprintf(message, sizeof(message),
                "Secure random failed: %s (Mocha=%d, IOS-valid=%d, IOS=%d); cleanup=%s (Mocha=%d, IOS-valid=%d, IOS=%d).",
                StageName(result.error.stage), result.error.mocha, result.error.iosValid, result.error.ios,
                StageName(result.cleanup.stage), result.cleanup.mocha, result.cleanup.iosValid, result.cleanup.ios);
            error = message;
        }
    }
    OSUnlockMutex(&lifecycle);
    if (!success) OSReport("LCE: %s\n", error.c_str());
    return success;
}

void StopRequests()
{
    if (!initialized) return;
    OSLockMutex(&lifecycle);
    accepting = false;
    OSUnlockMutex(&lifecycle);
}

void ShutdownAfterWorkers()
{
    if (!initialized) return;
    OSLockMutex(&lifecycle);
    accepting = false;
    if (ownsLibrary)
    {
        random.ShutdownAfterWorkers();
        const int status = Mocha_DeInitLibrary();
        if (status != MOCHA_RESULT_SUCCESS)
            OSReport("LCE secure RNG: Mocha shutdown status=%d\n", status);
        ownsLibrary = false;
    }
    OSUnlockMutex(&lifecycle);
}
}
#endif
