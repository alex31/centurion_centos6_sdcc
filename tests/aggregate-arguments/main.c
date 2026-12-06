#include <stdio.h>
#include "packet.h"

uint16_t call_ptr(const Packet *, uint16_t, uint16_t);
uint16_t call_local(const Packet *, uint16_t, uint16_t);
uint16_t call_indirect(const Packet *, uint16_t, uint16_t);

int main(void)
{
    Packet packets[2];
    for (unsigned i = 0; i < PACKET_SIZE; ++i)
        packets[0].bytes[i] = packets[1].bytes[i] = i + 1;
    Packet *volatile cursor = packets;
    if (consume(0x4567, *cursor++, 0x9a) != EXPECTED || cursor != packets + 1 ||
        call_ptr(packets, 0x4567, 0x9a) != EXPECTED ||
        call_local(packets, 0x4567, 0x9a) != EXPECTED ||
        call_indirect(packets, 0x4567, 0x9a) != EXPECTED ||
        packets[0].bytes[0] != 1 || packets[1].bytes[0] != 1) {
        puts("FAIL aggregate arguments");
        return 1;
    }
    puts("PASS aggregate arguments");
    return 0;
}
