// Chunky (1 byte per pixel) to Falcon 8-bitplane conversion.
#pragma once
#include <cstdint>

// Convert 16 chunky pixels to 8 interleaved bitplane words (16 bytes) at dst.
void c2p16(const uint8_t* src, uint16_t* dst);
