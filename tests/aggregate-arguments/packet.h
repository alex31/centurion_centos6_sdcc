#include <stdint.h>

typedef struct {
    uint8_t bytes[PACKET_SIZE];
} Packet;

uint16_t consume(uint16_t prefix, Packet packet, uint8_t suffix);
uint16_t edge(uint16_t prefix, Packet packet, uint8_t suffix);
