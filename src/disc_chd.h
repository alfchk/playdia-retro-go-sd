/* .chd discs (chdman createcd). Adapted from pce_cd_chd in sylverb's pce-go-retro-go-sd (MIT). */
#pragma once
#include <stdint.h>
#include <stdbool.h>

/* Opens the disc; its biggest data track is the stream. The index of the .chd is
 * unpacked once to "<path>.map" on the card. hunk: where sectors are unpacked.
 * scratch: only used during the call. NULL if fine, else what is wrong. */
const char *chd_disc_open(const char *path, uint8_t *hunk, uint32_t hunk_size,
                          uint8_t *scratch, uint32_t scratch_size, uint32_t *sectors, uint32_t *base);
bool chd_disc_active(void);
/* Sector i of the stream, 2352 bytes, good until the next call. NULL on error. */
const uint8_t *chd_disc_sector(uint32_t i);
void chd_disc_wake(void);                 /* the card was remounted */

/* Time spent, to be read by the probe. */
typedef struct { uint32_t hunks, errors, io_ms, unpack_ms, io_max, unpack_max; } chd_perf_t;
extern chd_perf_t chd_perf;
