#pragma once
#include <mutex>
using C4JCriticalSection = std::recursive_mutex;
inline void InitializeCriticalSection(C4JCriticalSection*) {}
inline void DeleteCriticalSection(C4JCriticalSection*) {}
inline void EnterCriticalSection(C4JCriticalSection* p) { p->lock(); }
inline void LeaveCriticalSection(C4JCriticalSection* p) { p->unlock(); }
