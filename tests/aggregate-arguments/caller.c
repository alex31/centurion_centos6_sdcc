#include "packet.h"

uint16_t call_ptr(const Packet *first, uint16_t prefix, uint16_t suffix)
{
    return consume(prefix, first[1], (uint8_t)suffix);
}

uint16_t call_local(const Packet *first, uint16_t prefix, uint16_t suffix)
{
    struct {
        uint8_t pre;
        Packet packet;
        uint8_t post;
    } area;
    area.pre = (uint8_t)prefix;
    area.post = (uint8_t)suffix;
    for (uint16_t i = 0; i < PACKET_SIZE; ++i)
        area.packet.bytes[i] = first->bytes[i];
    uint16_t answer = consume(prefix, area.packet, (uint8_t)suffix);
    for (uint16_t i = 0; i < PACKET_SIZE; ++i)
        if (area.packet.bytes[i] != first->bytes[i])
            return ~answer;
    if (area.pre != (uint8_t)prefix || area.post != (uint8_t)suffix)
        return ~answer;
    return answer;
}

uint16_t call_edge(const Packet *second, uint16_t prefix, uint16_t suffix)
{
    return edge(prefix, second[-1], (uint8_t)suffix);
}

static uint16_t (*volatile destination)(uint16_t, Packet, uint8_t) = consume;

uint16_t call_indirect(const Packet *first, uint16_t prefix, uint16_t suffix)
{
    return destination(prefix, *first, (uint8_t)suffix);
}
