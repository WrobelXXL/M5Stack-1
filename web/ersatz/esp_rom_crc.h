#pragma once
#include <cstdint>
uint32_t esp_rom_crc32_le(uint32_t start, const uint8_t* daten, uint32_t n);
