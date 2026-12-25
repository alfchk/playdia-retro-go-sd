/* Playdia disc player. The disc drives everything: video in F1 sectors ended by
 * F2, CD-XA sound, and F2 commands that jump or wait for a button.
 * Behaviour from PlaydiaEmu (c) 2026 AloysHF, BSD 3-Clause. */
#include <string.h>
#include "player.h"

pd_t PD;
static uint16_t image[2][PD_W * PD_H];
static uint8_t back;
static uint8_t packet[PD_PACKET];
static uint32_t packet_n; static bool overflow;
static int16_t ring[PD_RING];
static uint32_t ring_w, ring_r, ring_frac; static int ring_delay; static int16_t ring_last;

uint16_t *pd_back(void) { return image[back]; }
uint8_t *pd_scratch(uint32_t *n) { *n = sizeof image; return (uint8_t *)image; }
void pd_set_picture(bool valid)
{
  if (valid) { PD.picture = image[back]; back ^= 1; PD.pictures++; } else PD.picture = 0;
}

/* ---- video ---- */
static void drop_packet(void) { packet_n = 0; overflow = false; }
static void add(const uint8_t *p, uint32_t n)
{
  if (overflow || packet_n + n > PD_PACKET) { overflow = true; return; }
  memcpy(packet + packet_n, p, n); packet_n += n;
}
static void end_picture(const uint8_t *d)
{
  if (packet_n) {
    add(d + 0x23, 2048 - 0x23);
    if (!overflow && ak8000_decode(packet, packet_n, image[back])) pd_set_picture(true);
    else PD.bad++;
  }
  drop_packet();
}

/* ---- sound ---- */
static void push(int16_t v)
{
  if (ring_w - ring_r >= PD_RING) return;
  ring[ring_w++ % PD_RING] = v;
}
static void sound(const uint8_t *d, uint8_t coding)
{
  static int16_t pcm[XA_MAX];
  int n = xa_decode(&PD.s.xa, d, coding, pcm);
  if (ring_w == ring_r) ring_delay = 3;   /* sectors do not fall evenly on frames: keep a little ahead */
  if (coding & 4) for (int i = 0; i < n; i++) { push((int16_t)((ring_last + pcm[i]) >> 1)); push(pcm[i]); ring_last = pcm[i]; }
  else { for (int i = 0; i < n; i++) push(pcm[i]); ring_last = pcm[n - 1]; }
}
void pd_audio(int16_t *out, int n, int rate, int volume)
{
  uint32_t step = (uint32_t)((37800ull << 16) / (uint32_t)rate);
  if (ring_delay > 0) { ring_delay--; memset(out, 0, (size_t)n * 2); return; }
  int i = 0;
  for (; i < n && ring_w - ring_r > 1; i++) {
    int32_t a = ring[ring_r % PD_RING], b = ring[(ring_r + 1) % PD_RING];
    out[i] = (int16_t)(((a + (((b - a) * (int32_t)(ring_frac >> 1)) >> 15)) * volume) >> 8);
    ring_frac += step; ring_r += ring_frac >> 16; ring_frac &= 0xFFFF;
  }
  if (i < n) { ring_r = ring_w; memset(out + i, 0, (size_t)(n - i) * 2); }
}

/* ---- commands ---- */
static bool valid(uint32_t lba) { return lba != PD_NONE && lba >= PD.base && lba - PD.base < PD.sectors; }
static bool seek(uint32_t lba)
{
  if (!valid(lba)) return false;
  PD.s.sector = lba - PD.base; drop_packet();
  return true;
}
/* Buttons 1 to 7 of a command: Start, B, Right, Left, Up, Down, A. */
static int slot(unsigned held)
{
  for (int i = 0; i < 7; i++) if (held >> i & 1) return i;
  return -1;
}
/* True: stop reading for this frame. */
static bool command(const uint8_t *d, uint32_t lba)
{
  uint32_t dest[7];
  PD.commands++;
  for (int i = 0; i < 7; i++) {
    const uint8_t *a = d + 3 + i * 4;
    uint32_t v = a[0] * 4500u + a[1] * 75u + a[2] * 5u;
    dest[i] = v >= 150 && valid(v - 150) ? v - 150 : PD_NONE;
  }
  switch (d[1]) {
  case 0x44: case 0x50: {                 /* wait for a choice */
    bool any = false;
    for (int i = 0; i < 7; i++) any |= dest[i] != PD_NONE;
    if (!any) return false;
    memcpy(PD.s.dest, dest, sizeof dest); PD.s.waiting = 1; PD.s.wait_frames = 0;
    return true; }
  case 0xA0: if (d[2] == 0xF0) return false; /* start-up mark */ /* fall through */
  case 0x40: case 0x60: case 0x90:        /* jump; backwards = loop until a button */
    if (dest[0] == PD_NONE) return false;
    if (dest[0] <= lba && (PD.s.held || PD.s.loop_press)) { PD.s.loop_press = 0; drop_packet(); return true; }
    seek(dest[0]);
    return true;
  case 0x64: {                            /* jump, the button held now can change where */
    int b = slot(PD.s.held);
    if (b < 0 || dest[b] == PD_NONE) b = 0;
    if (dest[b] == PD_NONE) return false;
    seek(dest[b]);
    return true; }
  case 0x80: PD.s.timeout = dest[0]; return false;   /* where a choice goes on its own */
  default: PD.unknown++; return false;
  }
}

/* ---- sectors ---- */
static bool sector(const uint8_t *raw, uint32_t lba)
{
  uint8_t file = raw[16], channel = raw[17], sub = raw[18];
  const uint8_t *d = raw + 24;
  bool audio = sub & 4;
  if (!audio) {
    if (!channel && (sub & 8)) {
      switch (d[0]) {
      case 0xF1: add(d + 1, 2047); return false;
      case 0xF2: end_picture(d); return (sub & 1) && command(d, lba);
      case 0xF3:                          /* FF filler changes nothing, anything else is a new scene */
        if (sub & 0x20) { drop_packet(); return false; }   /* never filler in a form 2 sector */
        for (int i = 3; i < 2048; i++) if (d[i] != 0xFF) { drop_packet(); break; }
        return false;
      default: return false;
      }
    }
    if (file == 0x61) {                   /* other XA layout */
      if (d[0] == 0xF1) add(d + 1, 2047); else if (d[0] == 0xF2) add(d + 0x23, 2048 - 0x23);
      return false;
    }
    if (file != 0x62) return false;
  }
  if (sub & 0x20) sound(d, raw[19]);
  return false;
}

void pd_start(uint32_t sectors, uint32_t base, uint32_t first)
{
  memset(&PD, 0, sizeof PD);
  PD.sectors = sectors; PD.base = base; PD.first = first;
  PD.s.sector = first; PD.s.timeout = PD_NONE;
  back = 0; drop_packet();
  ring_w = ring_r = ring_frac = 0; ring_delay = 0; ring_last = 0;
}
void pd_restore(const pd_state_t *s)
{
  PD.s = *s;
  if (PD.s.sector > PD.sectors) PD.s.sector = PD.first;
  drop_packet();
  ring_r = ring_w; ring_frac = 0; ring_delay = 0;
}

void pd_frame(unsigned held)
{
  unsigned pressed = held & ~PD.s.held;
  PD.s.held = (uint8_t)held;
  if (PD.s.waiting) {
    PD.s.loop_press = 0;
    int b = slot(held);
    bool go = b >= 0 && PD.s.dest[b] != PD_NONE && seek(PD.s.dest[b]);
    if (!go && ++PD.s.wait_frames >= 10 * PD_FPS) {
      go = seek(valid(PD.s.timeout) ? PD.s.timeout : PD.s.dest[0]);
      if (!go) PD.s.wait_frames = 10 * PD_FPS;
    }
    if (!go) return;
    PD.s.waiting = 0; PD.s.wait_frames = 0;
  } else if (pressed) PD.s.loop_press = 1;

  /* 75 sectors a second */
  PD.s.phase += 75 % PD_FPS / 15;
  int n = 75 / PD_FPS;
  if (PD.s.phase >= PD_FPS / 15) { PD.s.phase -= PD_FPS / 15; n++; }
  while (n--) {
    if (PD.s.sector >= PD.sectors) { PD.s.sector = PD.first; drop_packet(); }   /* end of disc: from the start */
    uint32_t i = PD.s.sector++;
    const uint8_t *raw = pd_sector(i);
    if (raw && sector(raw, PD.base + i)) break;
  }
}
