/* CD-XA ADPCM, 4 bits, stereo mixed down (the console has one speaker).
 * Same arithmetic as PlaydiaEmu (c) 2026 AloysHF, BSD 3-Clause. */
#include "xa.h"
int xa_decode(xa_t *x, const uint8_t *data, uint8_t coding, int16_t *out)
{
  static const int16_t k0[4] = {0, 60, 115, 98}, k1[4] = {0, 0, -52, -55};
  int stereo = coding & 1;
  int16_t *o = out;
  for (int g = 0; g < 18; g++, data += 128) {
    for (int unit = 0; unit < 8; unit++) {
      uint8_t h = data[unit < 4 ? unit : unit + 4];
      int f = h >> 4 & 3, range = h & 15; if (range > 12) range = 12;
      int ch = stereo ? unit & 1 : 0, shift = unit & 1 ? 4 : 0;
      int32_t a = x->a[ch], b = x->b[ch];
      const uint8_t *p = data + 16 + unit / 2;
      for (int s = 0; s < 28; s++, p += 4) {
        int32_t n = (int32_t)((uint32_t)(*p >> shift) << 28) >> 28;
        int32_t v = n * (1 << (12 - range)) + (k0[f] * a + k1[f] * b + 32) / 64;
        if (v > 32767) v = 32767; else if (v < -32768) v = -32768;
        b = a; a = v;
        if (!stereo) o[s] = (int16_t)v;
        else if (!ch) o[s] = (int16_t)v;
        else o[s] = (int16_t)((o[s] + v) >> 1);
      }
      x->a[ch] = a; x->b[ch] = b;
      if (!stereo || ch) o += 28;
    }
  }
  return (int)(o - out);
}
