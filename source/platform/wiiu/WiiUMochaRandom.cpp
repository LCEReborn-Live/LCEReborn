#include "WiiUMochaRandom.hpp"

#if defined(LCE_PLATFORM_WIIU) && LCE_PLATFORM_WIIU
#include <mocha/mocha.h>
#include <cstring>

// Source contracts, pinned references:
// wiiu-env/libmocha@50fefdf8307a875c63bdbdcf6c973779d4ddac92
//   include/mocha/mocha.h; source/utils.cpp
// wiiu-env/MochaPayload@383a334fc3e304d403dd69b994baaee3752c01dc
//   source/ios_mcp/source/{ipc.c,svc.h,svc.s}
// GaryOderNichts/Bloopair@772cc2583276791bdc604546108dd489c5abbba4
//   ios/ios_pad/source/{utils.c,imports.h}
// Bloopair uses IOS-PAD-side crypto ioctl 0x15 with a cross-process
// allocation aligned to 0x20. Here all service pointers are IOS allocations;
// no PPC virtual address is cast to an IOS pointer. libmocha's memory helpers
// use normal IPC buffers. A caller-owned aligned 64-byte read buffer avoids
// libmocha's small-read bounce allocation, which is freed without erasing.

namespace wiiu_rng {
namespace {
using Stage = MochaRandom::Stage;
using Error = MochaRandom::Error;
constexpr uint32_t kHeap = 0xCAFF;
constexpr uint32_t kAllocAligned = 0x28, kFree = 0x29;
constexpr uint32_t kOpen = 0x33, kClose = 0x34, kIoctl = 0x38;
constexpr uint32_t kAllocationSize = 0x80, kOutputOffset = 0x40;
constexpr uint32_t kChunkSize = 32; // Conservative choice, not an asserted maximum.

Error LocalError(Stage stage) {
    Error e;
    e.stage = stage;
    return e;
}

Error MemoryError(Stage stage, int status) {
    Error e;
    if (status != MOCHA_RESULT_SUCCESS) {
        e.stage = stage;
        e.mocha = status;
    }
    return e;
}

Error Call(Stage stage, uint32_t id, uint32_t* args, uint32_t count, int32_t& value) {
    value = 0;
    const int transport = Mocha_IOSUCallSVC(id, args, count, &value);
    Error e;
    e.stage = stage;
    e.mocha = transport;
    e.ios = value;
    e.iosValid = transport == MOCHA_RESULT_SUCCESS;
    return e; // Caller interprets each SVC's distinct result contract.
}

void KeepFirst(Error& destination, const Error& candidate) {
    if (destination.stage == Stage::None && candidate.stage != Stage::None)
        destination = candidate;
}

struct Lock {
    OSMutex* mutex;
    explicit Lock(OSMutex* m) : mutex(m) { OSLockMutex(mutex); }
    ~Lock() { OSUnlockMutex(mutex); }
};
}

void MochaRandom::InitializeBeforeWorkers() {
    if (!mutexInitialized_) {
        OSInitMutex(&mutex_);
        mutexInitialized_ = true;
    }
    active_ = true;
}

void MochaRandom::ShutdownAfterWorkers() {
    active_ = false;
}

void MochaRandom::Erase(void* output, size_t length) {
    volatile unsigned char* p = static_cast<volatile unsigned char*>(output);
    if (p)
        while (length--) *p++ = 0;
}

MochaRandom::Result MochaRandom::Fill(void* output, size_t length) {
    Result result;
    if (length == 0) return result; // Empty request succeeds, including nullptr.
    if (!output) {
        result.error = LocalError(Stage::InvalidArgument);
        return result;
    }
    // Caller must supply a valid writable range of exactly length bytes.
    Erase(output, length);
    if (!active_) {
        result.error = LocalError(Stage::NotInitialized);
        return result;
    }
    Lock lock(&mutex_);
    uint32_t remote = 0;
    int32_t fd = -1, value = 0;
    unsigned char initial[kAllocationSize] = {};
    alignas(64) unsigned char transfer[64] = {};
    const char device[] = "/dev/crypto";
    std::memcpy(initial, device, sizeof(device));

    do {
        uint32_t allocate[] = {kHeap, kAllocationSize, kOutputOffset};
        Error e = Call(Stage::Allocate, kAllocAligned, allocate, 3, value);
        if (!e.iosValid || value == 0) { result.error = e; break; }
        // Allocation returns a pointer, not a signed error code. Preserve bits.
        const uint32_t address = static_cast<uint32_t>(value);
        if ((address & (kOutputOffset - 1)) != 0 || address > UINT32_MAX - kAllocationSize) {
            result.error = e;
            result.error.stage = Stage::AllocationContract;
            break; // Do not write/free a value that violates the allocation ABI.
        }
        remote = address;
        // Initialize the entire allocation, including the unused output suffix.
        e = MemoryError(Stage::WritePath, Mocha_IOSUMemoryWrite(remote, initial, sizeof(initial)));
        if (e.stage != Stage::None) { result.error = e; break; }

        uint32_t open[] = {remote, 0};
        e = Call(Stage::OpenCrypto, kOpen, open, 2, value);
        if (!e.iosValid || value < 0) { result.error = e; break; }
        fd = value;

        size_t done = 0;
        while (done < length) {
            const uint32_t count = length - done < kChunkSize
                ? static_cast<uint32_t>(length - done) : kChunkSize;
            // Always ask IOS for a full 32-byte block; copy only the requested tail.
            uint32_t generate[] = {static_cast<uint32_t>(fd), 0x15, 0, 0,
                                   remote + kOutputOffset, kChunkSize};
            e = Call(Stage::Generate, kIoctl, generate, 6, value);
            // IOSC success is exactly zero, not a byte count or any >=0 value.
            if (!e.iosValid || value != 0) { result.error = e; break; }
            e = MemoryError(Stage::ReadBack, Mocha_IOSUMemoryRead(
                remote + kOutputOffset, transfer, sizeof(transfer)));
            if (e.stage != Stage::None) { result.error = e; break; }
            std::memcpy(static_cast<uint8_t*>(output) + done, transfer, count);
            Erase(transfer, sizeof(transfer));
            done += count;
        }
    } while (false);

    // Attempt every applicable cleanup even after a generation/transport failure.
    Erase(transfer, sizeof(transfer));
    Erase(initial, sizeof(initial));
    if (remote) {
        KeepFirst(result.cleanup, MemoryError(Stage::WipeRemote,
            Mocha_IOSUMemoryWrite(remote, initial, sizeof(initial))));
    }
    if (fd >= 0) {
        uint32_t close[] = {static_cast<uint32_t>(fd)};
        const Error e = Call(Stage::CloseCrypto, kClose, close, 1, value);
        if (!e.iosValid || value != 0) KeepFirst(result.cleanup, e);
    }
    if (remote) {
        uint32_t release[] = {kHeap, remote};
        Error e = Call(Stage::Free, kFree, release, 2, value);
        // svcFree is void in MochaPayload: only transport status is meaningful.
        if (!e.iosValid) KeepFirst(result.cleanup, e);
    }
    if (!result.ok()) Erase(output, length); // Never return partially filled data.
    return result;
}

} // namespace wiiu_rng
#endif
