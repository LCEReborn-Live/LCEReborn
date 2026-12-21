#ifndef LCE_CAFE_MBEDTLS_USER_CONFIG_H
#define LCE_CAFE_MBEDTLS_USER_CONFIG_H
/* RTC owns sockets and timers. Cafe has no POSIX entropy device. */
#undef MBEDTLS_NET_C
#undef MBEDTLS_TIMING_C
#undef MBEDTLS_FS_IO
#define MBEDTLS_NO_PLATFORM_ENTROPY
#define MBEDTLS_ENTROPY_HARDWARE_ALT
#endif
