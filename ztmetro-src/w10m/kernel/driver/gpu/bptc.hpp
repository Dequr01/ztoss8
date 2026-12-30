// BC6H and BC7 blocks to texels, for GPUs without them. After the Khronos Data Format
// Specification, "BPTC compressed texture image formats".
#pragma once
#include <cstdint>

namespace bptc {
void decode_bc7(const uint8_t block[16], uint8_t out[16][4]);
void decode_bc6h(const uint8_t block[16], bool is_signed, uint16_t out[16][4]);  // half floats
}
