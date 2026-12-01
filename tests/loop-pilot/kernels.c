#include <stdint.h>
uint16_t sum16(const uint16_t *p, uint16_t n)
{
    uint16_t sum = 0;
    while (n != 0) {
        sum += *p++;
        --n;
    }
    return sum;
}
void copy8(uint8_t *dst, const uint8_t *src, uint16_t n)
{
    while (n != 0) {
        *dst++ = *src++;
        --n;
    }
}
const uint8_t *find8(const uint8_t *p, uint16_t n, uint16_t key)
{
    while (n != 0) {
        if (*p == (uint8_t)key) return p;
        ++p;
        --n;
    }
    return 0;
}
