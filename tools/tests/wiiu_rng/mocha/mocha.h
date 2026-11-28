#pragma once
#include <cstdint>
enum MochaUtilsStatus { MOCHA_RESULT_SUCCESS=0, MOCHA_RESULT_LIB_UNINITIALIZED=-32, MOCHA_RESULT_UNKNOWN_ERROR=-256 };
int Mocha_IOSUCallSVC(uint32_t, uint32_t*, uint32_t, int32_t*);
MochaUtilsStatus Mocha_IOSUMemoryWrite(uint32_t, const uint8_t*, uint32_t);
MochaUtilsStatus Mocha_IOSUMemoryRead(uint32_t, uint8_t*, uint32_t);
MochaUtilsStatus Mocha_InitLibrary();
MochaUtilsStatus Mocha_DeInitLibrary();
