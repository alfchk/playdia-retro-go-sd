/* CD-XA ADPCM. */
#pragma once
#include <stdint.h>
typedef struct { int32_t a[2], b[2]; } xa_t;
/* 2304 bytes of sound groups -> mono; returns the number of samples (2016 or 4032). */
int xa_decode(xa_t *x, const uint8_t *data, uint8_t coding, int16_t *out);
#define XA_MAX 4032
