/*
 sktypes.h - the integer types, from Circle in the kernel, from stdint.h on
 a PC (SKGAME_HOST: the tests).
*/
#ifndef _sktypes_h
#define _sktypes_h

#ifdef SKGAME_HOST
#include <stdint.h>
typedef uint8_t u8;
typedef uint16_t u16;
typedef uint32_t u32;
typedef uint64_t u64;
typedef int8_t s8;
typedef int16_t s16;
typedef int32_t s32;
typedef int64_t s64;
#else
#include <circle/types.h>
#endif

#endif
