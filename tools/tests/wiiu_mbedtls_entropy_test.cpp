#include "platform/wiiu/WiiUSecureRandom.hpp"
#include <mbedtls/entropy.h>
#include <cassert>
#include <cstring>

extern "C" int mbedtls_hardware_poll(void*, unsigned char*, size_t, size_t*);
namespace { bool available = true; unsigned int calls = 0; }
namespace WiiUSecureRandom
{
bool Fill(void* output, size_t size, std::string&)
{
    ++calls;
    if (!available) return false;
    std::memset(output, 0x5a, size);
    return true;
}
}
int main()
{
    unsigned char output[32] = {};
    size_t written = 999;
    assert(mbedtls_hardware_poll(nullptr, output, sizeof(output), &written) == 0);
    assert(written == sizeof(output) && calls == 1);
    for (unsigned char byte : output) assert(byte == 0x5a);
    available = false;
    assert(mbedtls_hardware_poll(nullptr, output, sizeof(output), &written) == MBEDTLS_ERR_ENTROPY_SOURCE_FAILED);
    assert(written == 0 && calls == 2);
    assert(mbedtls_hardware_poll(nullptr, nullptr, sizeof(output), &written) == MBEDTLS_ERR_ENTROPY_SOURCE_FAILED);
    assert(mbedtls_hardware_poll(nullptr, output, 0, &written) == MBEDTLS_ERR_ENTROPY_SOURCE_FAILED);
    assert(mbedtls_hardware_poll(nullptr, output, sizeof(output), nullptr) == MBEDTLS_ERR_ENTROPY_SOURCE_FAILED);
    assert(calls == 2);
}
