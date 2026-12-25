/* AK8000 picture decoder, C rewrite for the Game & Watch.
 * Picture syntax, code table and arithmetic come from PlaydiaEmu
 * (c) 2026 Aloys (AloysHF), BSD 3-Clause, see LICENSE-PlaydiaEmu.
 * Results are the same as the original's, cut down to RGB565. */
#include <string.h>
#include "ak8000.h"

typedef struct { uint8_t bits, run, level, kind; } entry_t;   /* bits: code without its sign */
enum { K_BAD, K_COEF, K_EOB, K_ESC };
static entry_t t_short[256], t_long[128];     /* first 8 bits; 13 bits when these are below 4 */
static bool ready;

static const struct { uint16_t code; uint8_t bits, run, level; } codes[63] = {
  {16,13,0,25},{17,13,5,4},{18,13,0,24},{19,13,0,23},{20,13,3,8},{21,13,3,7},{22,13,3,6},{23,13,2,8},
  {24,13,2,7},{25,13,2,6},{26,13,1,9},{27,13,1,8},{28,13,1,7},{29,13,0,22},{30,13,0,21},{31,13,0,20},
  {16,12,9,1},{17,12,8,1},{18,12,7,1},{19,12,5,3},{20,12,5,2},{21,12,4,5},{22,12,4,4},{23,12,4,3},
  {24,12,3,5},{25,12,3,4},{26,12,2,5},{27,12,1,6},{28,12,0,19},{29,12,0,18},{30,12,0,17},{31,12,0,16},
  {8,10,3,3},{9,10,2,4},{10,10,2,3},{11,10,1,5},{12,10,0,15},{13,10,0,14},{14,10,0,13},{15,10,0,12},
  {4,8,6,1},{5,8,4,2},{6,8,3,2},{7,8,1,4},{4,7,5,1},{5,7,2,2},{6,7,0,8},{7,7,0,7},
  {4,6,4,1},{5,6,1,2},{6,6,0,6},{7,6,0,5},{0x24,8,1,3},{0x25,8,0,11},{0x26,8,0,10},{0x27,8,0,9},
  {5,5,3,1},{6,5,2,1},{7,5,0,4},{8,4,1,1},{9,4,0,3},{5,3,0,2},{3,2,0,1},
};

static void put(uint32_t code, uint32_t bits, entry_t e)
{
  uint32_t first = code << (13 - bits), n = 1u << (13 - bits);
  for (uint32_t i = first; i < first + n; i++) {
    if (i < 128) t_long[i] = e;
    else if (!(i & 31)) t_short[i >> 5] = e;
  }
}
static void tables(void)
{
  put(1, 2, (entry_t){2, 0, 0, K_EOB});
  put(8, 6, (entry_t){6, 0, 0, K_ESC});
  for (int i = 0; i < 63; i++)
    put(codes[i].code, codes[i].bits, (entry_t){codes[i].bits, codes[i].run, codes[i].level, K_COEF});
  ready = true;
}

/* Bits come out of the top of acc; at least 25 are there after fill(). Past the end: zeros. */
typedef struct { const uint8_t *p, *end; uint32_t acc; int n; uint32_t used; } bits_t;
static inline void fill(bits_t *b)
{
  while (b->n <= 24) {
    b->acc |= (uint32_t)(b->p < b->end ? *b->p : 0) << (24 - b->n);
    b->p++; b->n += 8;
  }
}
static inline void drop(bits_t *b, int n) { b->acc <<= n; b->n -= n; b->used += n; }
static inline uint32_t get(bits_t *b, int n) { fill(b); uint32_t v = b->acc >> (32 - n); drop(b, n); return v; }

static const uint8_t scan[16] = {0, 1, 4, 8, 5, 2, 3, 6, 9, 12, 13, 10, 7, 11, 14, 15};
#define A 8192
#define B 10703
#define C 4433

static inline int32_t limit(int64_t v) { return v > 8191 ? 8191 : v < -8192 ? -8192 : (int32_t)v; }

/* d: dequantized coefficients; rows: which lines of d are not all zero. */
static void inverse(const int32_t *d, unsigned rows, int32_t *out)
{
  int32_t t[16];
  for (int v = 0; v < 4; v++) {
    const int32_t *s = d + v * 4; int32_t *q = t + v * 4;
    if (!(rows >> v & 1)) { q[0] = q[1] = q[2] = q[3] = 0; continue; }
    int32_t a = (s[0] + s[2]) * A, b = (s[0] - s[2]) * A;
    int32_t o = s[1] * B + s[3] * C, p = s[1] * C - s[3] * B;
    q[0] = a + o; q[1] = b + p; q[2] = b - p; q[3] = a - o;
  }
  for (int x = 0; x < 4; x++) {
    const int32_t *s = t + x;
    int64_t e = (int64_t)s[0] * A + (1ll << 33), f = (int64_t)s[8] * A;
    int64_t o = (int64_t)s[4] * B + (int64_t)s[12] * C, p = (int64_t)s[4] * C - (int64_t)s[12] * B;
    out[x]      = (int32_t)((e + f + o) >> 34);
    out[x + 4]  = (int32_t)((e - f + p) >> 34);
    out[x + 8]  = (int32_t)((e - f - p) >> 34);
    out[x + 12] = (int32_t)((e + f - o) >> 34);
  }
}
/* Same with room for any value: only damaged or extreme pictures come here. */
static void inverse_wide(const int64_t *d, int32_t *out)
{
  static const int32_t basis[4][4] = {{A, A, A, A}, {B, C, -C, -B}, {A, -A, -A, A}, {C, -B, B, -C}};
  int64_t t[16];
  for (int v = 0; v < 4; v++) for (int x = 0; x < 4; x++) {
    int64_t s = 0;
    for (int u = 0; u < 4; u++) s += d[v * 4 + u] * basis[u][x];
    t[v * 4 + x] = s;
  }
  for (int y = 0; y < 4; y++) for (int x = 0; x < 4; x++) {
    int64_t s = 1ll << 33;
    for (int v = 0; v < 4; v++) s += t[v * 4 + x] * basis[v][y];
    out[y * 4 + x] = limit(s >> 34);
  }
}

/* One 4x4 block: entropy, prediction, transform. */
static bool block(bits_t *b, const int32_t *quant, int32_t *pred, bool keep, int32_t *out)
{
  int32_t d[16]; int32_t dc = 0; unsigned rows = 0, pos = 0; int32_t peak = 0; bool ac = false;
  while (pos < 16) {
    fill(b);
    uint32_t top = b->acc >> 24;
    entry_t e = top < 4 ? t_long[b->acc >> 19] : t_short[top];
    int32_t level;
    if (e.kind == K_COEF) {
      level = (b->acc << e.bits) >> 31 ? -(int32_t)e.level : e.level;
      pos += e.run; drop(b, e.bits + 1);
    } else if (e.kind == K_EOB) { drop(b, 2); break; }
    else if (e.kind == K_ESC) {
      pos += (b->acc >> 22) & 15;
      level = (int32_t)(b->acc << 10) >> 22;
      drop(b, 20);
    } else return false;
    if (pos >= 16) return false;
    unsigned at = scan[pos++];
    if (!at) { dc = level; continue; }
    if (!ac) { memset(d, 0, sizeof d); ac = true; }
    level *= quant[at]; d[at] = level; rows |= 1u << (at >> 2);
    if (level < 0) level = -level;
    if (level > peak) peak = level;
  }
  dc += *pred;
  if (keep) *pred = dc;
  int64_t wide = (int64_t)dc * quant[0];
  if (!ac) {
    int32_t v = limit((wide + 128) >> 8);
    for (int i = 0; i < 16; i++) out[i] = v;
    return true;
  }
  if (peak < 68000 && wide < 68000 && wide > -68000) {
    d[0] = (int32_t)wide; inverse(d, rows | 1, out);
  } else {
    int64_t w[16];
    for (int i = 0; i < 16; i++) w[i] = d[i];
    w[0] = wide; inverse_wide(w, out);
  }
  return true;
}

static inline uint32_t sat(int32_t v) { return (uint32_t)v > 255 ? (v < 0 ? 0 : 255) : (uint32_t)v; }

bool ak8000_decode(const uint8_t *data, uint32_t size, uint16_t *out)
{
  if (!ready) tables();
  /* 19-bit start code, 3-bit type (1), 2-bit shift (0), factor, two quantizer tables */
  if (size < 36 || data[0] != 0 || data[1] != 0x80 || data[2] != 4 || !data[3]) return false;
  int32_t ql[16], qc[16];
  for (int i = 0; i < 16; i++) { ql[i] = data[4 + i] * data[3]; qc[i] = data[20 + i] * data[3]; }
  bits_t b = {data + 36, data + size, 0, 0, 36 * 8};
  for (int row = 0; row < PD_H / 8; row++, out += PD_W * 8) {
    int32_t py = 0, pb = 0, pr = 0, y[4][16], cb[16], cr[16];
    if (get(&b, 19) != (0x400u | (uint32_t)(row + 1))) return false;
    for (int mb = 0; mb < 31; mb++) {
      /* the first luma block predicts the three others and the next one */
      if (!block(&b, ql, &py, true, y[0]) || !block(&b, ql, &py, false, y[1]) ||
          !block(&b, ql, &py, false, y[2]) || !block(&b, ql, &py, false, y[3]) ||
          !block(&b, qc, &pb, true, cb) || !block(&b, qc, &pr, true, cr)) return false;
      if (b.used > size * 8) return false;
      uint16_t *o = out + mb * 8;
      for (int j = 0; j < 4; j++, o += PD_W * 2) for (int i = 0; i < 4; i++) {
        int32_t u = cb[j * 4 + i], v = cr[j * 4 + i];
        int32_t r = 128 + ((91881 * v) >> 16), g = 128 - ((22554 * u + 46802 * v) >> 16), bl = 128 + ((116130 * u) >> 16);
        const int32_t *s = &y[(j >> 1) * 2 + (i >> 1)][(j & 1) * 8 + (i & 1) * 2];
        uint16_t *q = o + i * 2;
        for (int k = 0; k < 4; k++) {
          int32_t l = s[(k >> 1) * 4 + (k & 1)];
          q[(k >> 1) * PD_W + (k & 1)] =
            (uint16_t)((sat(l + r) >> 3) << 11 | (sat(l + g) >> 2) << 5 | sat(l + bl) >> 3);
        }
      }
    }
  }
  if (get(&b, 14) != 0x21) return false;
  /* at most 15 zero bits, then FF up to the end */
  while (size && data[size - 1] == 0xFF) size--;
  if (size * 8 < b.used || size * 8 - b.used > 15) return false;
  uint32_t pad = size * 8 - b.used;
  return !pad || !get(&b, (int)pad);
}
