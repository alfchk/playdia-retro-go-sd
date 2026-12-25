/* .chd discs (chdman createcd). Adapted from pce_cd_chd in sylverb's pce-go-retro-go-sd (MIT).
 * Changes: one data track instead of a whole audio disc, no copy of the index in flash. */
#include <stdio.h>
#include <string.h>
#define CHD_ALLOC_NO_REMAP 1
#include "chd_alloc.h"
#include <libchdr/chd.h>
#include "disc_chd.h"
#include "player.h"

void wdog_refresh(void);
uint32_t HAL_GetTick(void);

#define TRACK_PAD 4                       /* tracks start on a multiple of 4 frames in a .chd */
#define HEAP (152u * 1024u)               /* 3 codecs, 19584-byte hunks */

chd_perf_t chd_perf;
static chd_file *disc;
static char disc_path[400], map_path[404];
static uint8_t *hunk_mem;
static uint32_t hunk_at, dead_at, unit, per_hunk, start;
static bool broken;

bool chd_disc_active(void) { return disc != NULL; }

static void on_hunk(uint32_t n, uint32_t map_ms, uint32_t io_ms, uint32_t unpack_ms, uint32_t codec)
{
  (void)n; (void)codec; io_ms += map_ms;
  chd_perf.hunks++; chd_perf.io_ms += io_ms; chd_perf.unpack_ms += unpack_ms;
  if (io_ms > chd_perf.io_max) chd_perf.io_max = io_ms;
  if (unpack_ms > chd_perf.unpack_max) chd_perf.unpack_max = unpack_ms;
}

/* The biggest raw data track: where it is in the .chd, and on the disc. */
static bool find_stream(uint32_t *sectors, uint32_t *base)
{
  static char meta[256];
  uint32_t at = 0, lba = 0, best = 0;
  for (uint32_t i = 0; i < 99; i++) {
    uint32_t len = 0, tag = 0; uint8_t flags = 0;
    int number, frames, pregap, postgap; char type[32], sub[32], pgtype[32], pgsub[32];
    if (chd_get_metadata(disc, CDROM_TRACK_METADATA2_TAG, i, meta, sizeof meta - 1, &len, &tag, &flags) == CHDERR_NONE) {
      meta[len < sizeof meta ? len : sizeof meta - 1] = 0;
      if (sscanf(meta, CDROM_TRACK_METADATA2_FORMAT, &number, type, sub, &frames, &pregap, pgtype, pgsub, &postgap) != 8) break;
    } else if (chd_get_metadata(disc, CDROM_TRACK_METADATA_TAG, i, meta, sizeof meta - 1, &len, &tag, &flags) == CHDERR_NONE) {
      meta[len < sizeof meta ? len : sizeof meta - 1] = 0;
      if (sscanf(meta, CDROM_TRACK_METADATA_FORMAT, &number, type, sub, &frames) != 4) break;
    } else break;
    if (frames <= 0) break;
    if (strstr(type, "_RAW") && (uint32_t)frames >= best) { best = (uint32_t)frames; start = at; *base = lba; }
    lba += (uint32_t)frames;
    at += ((uint32_t)frames + TRACK_PAD - 1) / TRACK_PAD * TRACK_PAD;
  }
  *sectors = best;
  return best != 0;
}

static const char *fail(const char *why) { if (disc) { chd_close(disc); disc = NULL; } chd_heap_shutdown(); return why; }

const char *chd_disc_open(const char *path, uint8_t *hunk, uint32_t hunk_size,
                          uint8_t *scratch, uint32_t scratch_size, uint32_t *sectors, uint32_t *base)
{
  if (strlen(path) >= sizeof disc_path) return "The file name is too long";
  strcpy(disc_path, path);
  snprintf(map_path, sizeof map_path, "%s.map", path);
  if (!chd_heap_init(HEAP)) return "Not enough memory";
  chd_set_map_file_path(map_path);
  chd_set_map_scratch(scratch, scratch_size);
  chd_set_map_wdog(wdog_refresh);
  chd_set_hunk_perf(HAL_GetTick, on_hunk);
  chd_error e = chd_open(disc_path, CHD_OPEN_READ, NULL, &disc);
  chd_set_map_file_path(NULL);
  chd_set_map_scratch(NULL, 0);
  if (e != CHDERR_NONE || !disc) {
    disc = NULL;
    printf("PLAYDIA: .chd error %d, %s\n", (int)e, chd_error_string(e));
    switch (e) {
    case CHDERR_FILE_NOT_FOUND: return fail("Cannot open the .chd file");
    case CHDERR_WRITE_ERROR: return fail("Cannot write the .chd.map file");
    case CHDERR_UNSUPPORTED_FORMAT: return fail("Unknown .chd compression");
    case CHDERR_OUT_OF_MEMORY: return fail("Not enough memory for this .chd");
    case CHDERR_REQUIRES_PARENT: return fail("This .chd needs another one");
    default: return fail("The .chd file is damaged");
    }
  }
  const chd_header *h = chd_get_header(disc);
  unit = h->unitbytes; per_hunk = unit ? h->hunkbytes / unit : 0;
  if (unit < PD_RAW || !per_hunk) return fail("Not a CD .chd");
  if (h->hunkbytes > hunk_size) return fail("The .chd hunks are too big");
  if (!find_stream(sectors, base)) return fail("No raw data track in the .chd");
  hunk_mem = hunk; hunk_at = dead_at = PD_NONE; broken = false;
  memset(&chd_perf, 0, sizeof chd_perf);
  printf("PLAYDIA: .chd open, heap %u of %u, hunks of %u sectors\n", (unsigned)chd_heap_used(), (unsigned)chd_heap_size(), (unsigned)per_hunk);
  return NULL;
}

const uint8_t *chd_disc_sector(uint32_t i)
{
  if (!disc || broken) return NULL;
  uint32_t n = (start + i) / per_hunk;
  if (n != hunk_at) {
    if (n == dead_at) return NULL;        /* tried once already */
    wdog_refresh();
    hunk_at = PD_NONE;
    if (chd_read(disc, n, hunk_mem) != CHDERR_NONE) { dead_at = n; chd_perf.errors++; return NULL; }
    hunk_at = n;
  }
  return hunk_mem + (start + i) % per_hunk * unit;
}

void chd_disc_wake(void) { if (disc) { broken = !chd_reopen(disc, disc_path, map_path); dead_at = PD_NONE; } }
