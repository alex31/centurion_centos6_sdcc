#include <stdint.h>

uint16_t twist(uint16_t a, uint16_t b)
{
    return ((a << 1) | (a >> 15)) ^ b;
}
