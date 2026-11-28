#pragma once

#if LCE_PLATFORM_WIIU
#include <cstddef>
#include <string>

namespace WiiUSecureRandom
{
// Process owner: call once on the main thread before publishing any workers.
void InitializeBeforeWorkers();
// Reject new requests and wait for any in-flight Fill before joining consumers.
void StopRequests();
// Call after joining sign-in, relay hosting and network link workers.
void ShutdownAfterWorkers();
bool Fill(void* output, size_t length, std::string& error);
}
#endif
