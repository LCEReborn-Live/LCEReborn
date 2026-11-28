#pragma once
#include <mutex>
struct OSMutex { std::mutex native; };
inline void OSInitMutex(OSMutex*) {}
inline void OSLockMutex(OSMutex* m) { m->native.lock(); }
inline void OSUnlockMutex(OSMutex* m) { m->native.unlock(); }
