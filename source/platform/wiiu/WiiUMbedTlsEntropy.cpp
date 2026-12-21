#include "platform/Platform.hpp"
#if LCE_PLATFORM_WIIU && LCE_WIIU_NATIVE_RTC
#include "platform/wiiu/WiiUSecureRandom.hpp"
#include <mbedtls/entropy.h>

extern "C" int mbedtls_hardware_poll(void*, unsigned char* output, size_t length, size_t* written)
{
    if (!written) return MBEDTLS_ERR_ENTROPY_SOURCE_FAILED;
    *written = 0;
    if (!output || !length) return MBEDTLS_ERR_ENTROPY_SOURCE_FAILED;
    std::string error;
    if (!WiiUSecureRandom::Fill(output, length, error))
        return MBEDTLS_ERR_ENTROPY_SOURCE_FAILED;
    *written = length;
    return 0;
}
#endif
