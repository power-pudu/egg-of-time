/* The few C library headers the generated game code needs, for TCC on the phone (android/build_apk.py packs them
 * with TCC's own include/): the types match bionic's, which the runtime that calls the game was built with. */
#pragma once
typedef signed char int8_t;
typedef unsigned char uint8_t;
typedef short int16_t;
typedef unsigned short uint16_t;
typedef int int32_t;
typedef unsigned int uint32_t;
typedef long long int64_t;
typedef unsigned long long uint64_t;
#ifdef __aarch64__
typedef long intptr_t;
typedef unsigned long uintptr_t;
#else
typedef int intptr_t;
typedef unsigned int uintptr_t;
#endif
#define INT32_MAX 0x7fffffff
#define UINT32_MAX 0xffffffffu
