/* Playdia disc player: sectors in, picture and sound out. No BIOS. */
#pragma once
#include <stdint.h>
#include <stdbool.h>
#include "ak8000.h"
#include "xa.h"
enum { PD_START = 1, PD_B = 2, PD_RIGHT = 4, PD_LEFT = 8, PD_UP = 16, PD_DOWN = 32, PD_A = 64 };
#ifndef PD_FPS
#define PD_FPS 60
#endif
#define PD_RAW 2352
#define PD_NONE 0xFFFFFFFFu
#define PD_PACKET (128 * 1024)
#define PD_RING 32768                     /* mono, 37800 Hz */

/* What a saved state holds. */
typedef struct {
  uint32_t sector, wait_frames, timeout, dest[7];
  uint8_t phase, waiting, loop_press, held;
  xa_t xa;
} pd_state_t;

typedef struct {
  pd_state_t s;
  uint32_t sectors, base, first;          /* stream track: length, disc address, first stream sector */
  uint32_t pictures, bad, commands, unknown;
  const uint16_t *picture;                /* last good one, NULL before the first */
} pd_t;
extern pd_t PD;

/* Provided by the host: sector i of the stream track, NULL on error. */
const uint8_t *pd_sector(uint32_t i);

void pd_start(uint32_t sectors, uint32_t base, uint32_t first);
void pd_frame(unsigned held);             /* one frame at PD_FPS */
void pd_audio(int16_t *out, int n, int rate, int volume);   /* volume 0..255 */
void pd_restore(const pd_state_t *s);     /* then pd_set_picture() */
uint16_t *pd_back(void);
uint8_t *pd_scratch(uint32_t *n);          /* the picture memory, free to use before pd_start() */
void pd_set_picture(bool valid);          /* shows what is in pd_back() */
