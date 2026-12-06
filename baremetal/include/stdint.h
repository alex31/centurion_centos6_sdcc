#ifndef CPU6_STDINT_H
#define CPU6_STDINT_H
typedef signed char int8_t;
typedef unsigned char uint8_t;
typedef signed int int16_t;
typedef unsigned int uint16_t;
typedef signed long int32_t;
typedef unsigned long uint32_t;

#ifdef __SDCC_cpu6
typedef signed long long int64_t;
typedef unsigned long long uint64_t;
#endif

/* Honor the compiler option when SDCC is invoked directly as well. */
#if !defined(CPU6_NATIVE_INT48) && defined(__SDCC_cpu6) && \
    defined(__SDCC_BITINT_MAXWIDTH) && __SDCC_BITINT_MAXWIDTH >= 48
#define CPU6_NATIVE_INT48 1
#endif

#ifdef CPU6_NATIVE_INT48
#include <int48.h>
#endif
#endif
