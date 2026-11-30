#pragma once
#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <mutex>

using OSTime = int64_t;
enum OSEventMode { OS_EVENT_MODE_MANUAL, OS_EVENT_MODE_AUTO };
struct OSEvent
{
    std::mutex lock;
    std::condition_variable changed;
    bool signalled;
    OSEventMode mode;
};
struct OSFastMutex { std::recursive_mutex lock; };
struct OSThread;
using OSThreadEntryPointFn = int (*)(int, const char**);
using OSThreadDeallocatorFn = void (*)(OSThread*, void*);
struct OSThread
{
    OSThreadEntryPointFn entry;
    void* argument;
    void* stack;
    OSThreadDeallocatorFn release;
    const char* name;
};

enum { OS_THREAD_ATTRIB_AFFINITY_CPU0 = 1, OS_THREAD_ATTRIB_AFFINITY_CPU1 = 2,
       OS_THREAD_ATTRIB_AFFINITY_CPU2 = 4, OS_THREAD_ATTRIB_AFFINITY_ANY = 7,
       OS_THREAD_ATTRIB_DETACHED = 8, OS_THREAD_SPECIFIC_12 = 12 };
using OSThreadSpecificID = int;
extern std::atomic<int> activeThreads;
extern std::atomic<int> successfulAllocations;
extern std::atomic<bool> failCreate;

void OSInitEvent(OSEvent*, int, OSEventMode);
void OSSignalEvent(OSEvent*);
void OSResetEvent(OSEvent*);
void OSWaitEvent(OSEvent*);
int OSWaitEventWithTimeout(OSEvent*, OSTime);
void* MEMAllocFromDefaultHeap(int);
void* MEMAllocFromDefaultHeapEx(int, int);
void MEMFreeToDefaultHeap(void*);
int OSCreateThread(OSThread*, OSThreadEntryPointFn, int, char*, void*, unsigned int, int, unsigned short);
void OSResumeThread(OSThread*);
OSThread* OSGetCurrentThread();
const char* OSGetThreadName(OSThread*);
void OSSetThreadName(OSThread*, const char*);
void OSSetThreadDeallocator(OSThread*, OSThreadDeallocatorFn);
inline void OSSetThreadRunQuantum(OSThread*, int) {}
inline void OSSetThreadAffinity(OSThread*, int) {}
inline void OSSetThreadPriority(OSThread*, int) {}
inline void OSSetThreadSpecific(OSThreadSpecificID, void*) {}
inline OSTime OSMillisecondsToTicks(OSTime value) { return value; }
void OSSleepTicks(OSTime);
inline void OSCompareAndSwapAtomicEx64(volatile uint64_t*, uint64_t, uint64_t, uint64_t*) {}
inline void OSCompareAndSwapAtomicEx(volatile uint32_t*, uint32_t, uint32_t, uint32_t*) {}
