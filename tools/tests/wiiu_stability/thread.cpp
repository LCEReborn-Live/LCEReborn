#include "platform/wiiu/C4JThreadImpl.hpp"
#include "game/core/CriticalSection.hpp"
#include "game/core/System.hpp"
#include <cassert>
#include <chrono>
#include <cstdlib>
#include <iostream>
#include <thread>

std::atomic<int> activeThreads{0};
std::atomic<int> successfulAllocations{0};
std::atomic<bool> failCreate{false};
std::atomic<long long> clockOffset{0};
namespace
{
OSThread mainThread{};
thread_local OSThread* current = &mainThread;
using Clock = std::chrono::steady_clock;
}

long long System::processTimeInMilliSecs()
{
    return std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now().time_since_epoch()).count()
           + clockOffset.load();
}

void InitializeCriticalSection(C4JCriticalSection*) {}
void DeleteCriticalSection(C4JCriticalSection*) {}
void EnterCriticalSection(C4JCriticalSection* section) { section->lock.lock(); }
void LeaveCriticalSection(C4JCriticalSection* section) { section->lock.unlock(); }

void OSInitEvent(OSEvent* event, int initial, OSEventMode mode)
{
    event->mode = mode;
    event->signalled = initial != 0;
}
void OSSignalEvent(OSEvent* event)
{
    std::lock_guard<std::mutex> lock(event->lock);
    event->signalled = true;
    event->changed.notify_all();
}
void OSResetEvent(OSEvent* event)
{
    std::lock_guard<std::mutex> lock(event->lock);
    event->signalled = false;
}
void OSWaitEvent(OSEvent* event)
{
    std::unique_lock<std::mutex> lock(event->lock);
    event->changed.wait(lock, [&] { return event->signalled; });
    if (event->mode == OS_EVENT_MODE_AUTO)
        event->signalled = false;
}
int OSWaitEventWithTimeout(OSEvent* event, OSTime timeout)
{
    std::unique_lock<std::mutex> lock(event->lock);
    if (!event->changed.wait_for(lock, std::chrono::nanoseconds(timeout), [&] { return event->signalled; }))
        return 0;
    if (event->mode == OS_EVENT_MODE_AUTO)
        event->signalled = false;
    return 1;
}
void* MEMAllocFromDefaultHeap(int size)
{
    void* memory = std::malloc(size);
    if (memory != nullptr)
        ++successfulAllocations;
    return memory;
}
void* MEMAllocFromDefaultHeapEx(int size, int) { return MEMAllocFromDefaultHeap(size); }
void MEMFreeToDefaultHeap(void* memory)
{
    assert(memory != nullptr);
    --successfulAllocations;
    std::free(memory);
}
int OSCreateThread(OSThread* thread, OSThreadEntryPointFn entry, int, char* argument, void* stack,
                   unsigned int size, int, unsigned short)
{
    if (failCreate)
        return 0;
    *thread = {entry, argument, static_cast<char*>(stack) - size, nullptr, nullptr};
    return 1;
}
OSThread* OSGetCurrentThread() { return current; }
const char* OSGetThreadName(OSThread* thread) { return thread->name; }
void OSSetThreadName(OSThread* thread, const char* name) { thread->name = name; }
void OSSetThreadDeallocator(OSThread* thread, OSThreadDeallocatorFn release) { thread->release = release; }
void OSSleepTicks(OSTime time) { std::this_thread::sleep_for(std::chrono::milliseconds(time)); }
void OSResumeThread(OSThread* thread)
{
    ++activeThreads;
    std::thread([thread] {
        current = thread;
        thread->entry(0, reinterpret_cast<const char**>(thread->argument));
        if (thread->release)
            thread->release(thread, thread->stack);
        --activeThreads;
    }).detach();
}

int Work(void* gate)
{
    static_cast<C4JEventImpl*>(gate)->WaitForSignal(-1);
    return 7;
}

void RunNetTests();

int main()
{
    C4JEventImpl longWait(C4JEvent::Mode1);
    std::thread signal([&] {
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
        longWait.Set();
    });
    assert(longWait.WaitForSignal(4000) == C4JEvent::WaitSignalled);
    signal.join();

    for (int i = 0; i < 150; ++i)
    {
        C4JEventImpl gate(C4JEvent::Mode1);
        C4JThreadImpl worker(Work, &gate, "regression", 0);
        worker.Run();
        assert(worker.WaitForCompletion(0) == C4JEvent::WaitTimeout);
        std::thread first([&] { assert(worker.WaitForCompletion(-1) == C4JEvent::WaitSignalled); });
        std::thread second([&] { assert(worker.WaitForCompletion(-1) == C4JEvent::WaitSignalled); });
        gate.Set();
        first.join();
        second.join();
        assert(worker.WaitForCompletion(1) == C4JEvent::WaitSignalled);
        assert(!worker.isRunning() && worker.GetExitCode() == 7);
    }

    failCreate = true;
    C4JThreadImpl failed(Work, nullptr, "injected OSCreateThread error", 0);
    failed.Run();
    assert(failed.hasStarted() && !failed.isRunning() && failed.GetExitCode() == -1);
    assert(failed.WaitForCompletion(0) == C4JEvent::WaitSignalled);
    failCreate = false;
    RunNetTests();
    const auto deadline = Clock::now() + std::chrono::seconds(2);
    while (activeThreads != 0 && Clock::now() < deadline)
        std::this_thread::yield();
    assert(activeThreads == 0 && successfulAllocations == 0);
    std::cout << "PASS: 150 Cafe thread lifecycles with two waiters, late waits and injected creation failure.\n";
}
