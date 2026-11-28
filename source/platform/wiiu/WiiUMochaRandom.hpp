#pragma once

#if defined(LCE_PLATFORM_WIIU) && LCE_PLATFORM_WIIU
#include <coreinit/mutex.h>
#include <cstddef>
#include <cstdint>

namespace wiiu_rng {

// Source-reviewed reference, NOT tested on Wii U hardware.
// Requires compatible MochaPayload + libmocha; no stock CafeOS/Cemu guarantee.
// The application owns Mocha_InitLibrary()/Mocha_DeInitLibrary(). Initialize
// libmocha successfully before starting workers, and deinitialize after joining
// every caller. This class never changes shared libmocha lifetime.
class MochaRandom {
public:
    enum class Stage : uint8_t {
        None, NotInitialized, InvalidArgument, Allocate, AllocationContract,
        WritePath, OpenCrypto, Generate, ReadBack, WipeRemote, CloseCrypto, Free
    };
    struct Error {
        Stage stage = Stage::None;
        int32_t mocha = 0;       // Outer libmocha transport/library status.
        int32_t ios = 0;         // Inner result; meaningful only if iosValid.
        bool iosValid = false;
    };
    struct Result {
        Error error;
        Error cleanup;
        bool ok() const { return error.stage == Stage::None && cleanup.stage == Stage::None; }
    };

    MochaRandom() = default;
    MochaRandom(const MochaRandom&) = delete;
    MochaRandom& operator=(const MochaRandom&) = delete;
    void InitializeBeforeWorkers();
    void ShutdownAfterWorkers(); // Only after all Fill() callers have stopped.
    Result Fill(void* output, size_t length);
    static void Erase(void* output, size_t length);

private:
    OSMutex mutex_{};
    bool mutexInitialized_ = false;
    bool active_ = false;
};

} // namespace wiiu_rng
#endif
