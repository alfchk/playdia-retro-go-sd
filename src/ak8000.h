/* AK8000 picture decoder. See ak8000.c for origin and licence. */
#pragma once
#include <stdint.h>
#include <stdbool.h>
#define PD_W 248
#define PD_H 216
/* One assembled packet -> 248x216 RGB565. False: bad data, "out" is then partly written. */
bool ak8000_decode(const uint8_t *data, uint32_t size, uint16_t *out);
