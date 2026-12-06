#include <stdint.h>

uint16_t twist(uint16_t a, uint16_t b);

uint16_t checksum(const uint16_t *p, uint16_t n, uint16_t seed)
{
    while (n--) seed = twist(seed, *p++);
    return seed;
}

uint16_t mismatch(const volatile uint8_t *a, const volatile uint8_t *b, uint16_t n)
{
    uint16_t different = 0;
    while (n--) if (*a++ != *b++) ++different;
    return different;
}

uint16_t signedhits(const int8_t *p, uint16_t n, uint16_t key)
{
    uint16_t hits = 0;
    while (n--) if (*p++ == (int8_t)key) ++hits;
    return hits;
}

uint16_t mixedhits(const int8_t *p, uint16_t n, uint16_t key)
{
    uint16_t hits = 0;
    while (n--) if (*p++ == (uint8_t)key) ++hits;
    return hits;
}

uint16_t copytail(uint8_t *dst, const uint8_t *src, uint16_t n)
{
    while (n) {
        *dst++ = *src++;
        --n;
    }
    return ((uint16_t)*dst << 8) | *src;
}

void volatilecopy(volatile uint8_t *dst, const volatile uint8_t *src, uint16_t n)
{
    while (n) {
        *dst++ = *src++;
        --n;
    }
}

void copy8(uint8_t *dst, const uint8_t *src, uint16_t n);

uint16_t callcopy(uint8_t *dst, const uint8_t *src, uint16_t n)
{
    copy8(dst, src, n);
    return ((uint16_t)dst[0] << 8) | src[0];
}

uint16_t eqvalue(const uint8_t *a, const uint8_t *b, uint16_t offset)
{
    return a[offset] == b[offset];
}
