#include "packet.h"

uint16_t consume(uint16_t prefix, Packet packet, uint8_t suffix)
{
    volatile uint8_t *copy = packet.bytes;
    copy[0] ^= suffix;
    uint16_t hash = prefix;
    for (uint16_t i = 0; i < PACKET_SIZE; ++i)
        hash = (uint16_t)((hash << 1) ^ copy[i]);
    return hash + suffix;
}

uint16_t edge(uint16_t prefix, Packet packet, uint8_t suffix)
{
    return prefix ^ ((uint16_t)packet.bytes[PACKET_SIZE - 1] << 8) ^ suffix;
}
