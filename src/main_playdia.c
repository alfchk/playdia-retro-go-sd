/* Console side: disc files, screen, sound, buttons, saved states. GPL v3. */
#include <odroid_system.h>
#include <stdint.h>
#include <stdbool.h>
#include <string.h>
#include <stdio.h>
#include "main.h"
#include "stm32h7xx.h"
#include "gw_lcd.h"
#include "gw_audio.h"
#include "gw_malloc.h"
#include "common.h"
#include "rom_manager.h"
#include "odroid_settings.h"
#include "appid.h"
#include "gw_core_bridge.h"
#include "player.h"
#include "disc_chd.h"

#define RATE 48000
#define SAMPLES (RATE / PD_FPS)
static odroid_gamepad_state_t joystick;

/* ---- disc: the stream is the biggest file of the .cue, or the biggest track of the .chd ---- */
#define AHEAD 16
static uint8_t cache[AHEAD * PD_RAW] __attribute__((aligned(32)));
static uint32_t cache_at = PD_NONE, cache_n;
static FILE *disc; static char disc_path[400];

const uint8_t *pd_sector(uint32_t i)
{
  if (chd_disc_active()) return chd_disc_sector(i);   /* unpacks into the cache too */
  if (cache_at == PD_NONE || i < cache_at || i >= cache_at + cache_n) {
    if (!disc) return NULL;
    wdog_refresh();
    if (cache_at == PD_NONE || i != cache_at + cache_n)
      if (fseek(disc, (long)(i * (uint32_t)PD_RAW), SEEK_SET)) { cache_at = PD_NONE; return NULL; }
    cache_n = fread(cache, 1, sizeof cache, disc) / PD_RAW;
    cache_at = cache_n ? i : PD_NONE;
    if (!cache_n) return NULL;
  }
  return cache + (i - cache_at) * PD_RAW;
}
static uint32_t file_sectors(const char *path)
{
  FILE *f = fopen(path, "rb"); if (!f) return 0;
  uint32_t n = fseek(f, 0, SEEK_END) ? 0 : (uint32_t)ftell(f) / PD_RAW;
  fclose(f); return n;
}
static bool has_ext(const char *p, const char *e) { size_t n = strlen(p); return n > 4 && !strcasecmp(p + n - 4, e); }

/* NULL if the disc is open, else what is wrong. */
static const char *open_disc(const char *path)
{
  static char line[300], bin[400]; char *best = disc_path;
  uint32_t base = 0, total = 0, size = 0; best[0] = 0;
  if (has_ext(path, ".cue")) {
    const char *slash = strrchr(path, '/'); int dir = slash ? (int)(slash - path) + 1 : 0;
    FILE *cue = fopen(path, "rb"); if (!cue) return "Cannot open the .cue file";
    while (fgets(line, sizeof line, cue)) {
      char *s = line; while (*s == ' ' || *s == '\t' || (uint8_t)*s >= 0x80) s++;
      if (strncasecmp(s, "FILE", 4)) continue;
      s += 4; while (*s == ' ' || *s == '\t') s++;
      char *e;
      if (*s == '"') { s++; e = strchr(s, '"'); } else { e = s; while (*e && *e != ' ' && *e != '\r' && *e != '\n') e++; }
      if (!e || e == s) continue;
      *e = 0;
      snprintf(bin, sizeof bin, "%.*s%s", dir, path, s);
      uint32_t n = file_sectors(bin);
      if (!n) { printf("PLAYDIA: missing %s\n", bin); fclose(cue); return "A .bin file is missing"; }
      if (n >= size) { size = n; base = total; strcpy(best, bin); }
      total += n;
    }
    fclose(cue);
  } else if (has_ext(path, ".chd")) {
    uint32_t n; uint8_t *scratch = pd_scratch(&n);
    const char *why = chd_disc_open(path, cache, sizeof cache, scratch, n, &size, &base);
    memset(scratch, 0, n);
    if (why) return why;
    snprintf(best, sizeof disc_path, "%s", path);
  } else { snprintf(best, sizeof disc_path, "%s", path); size = file_sectors(best); }
  if (!size) return "No disc image found";
  if (!chd_disc_active()) { disc = fopen(best, "rb"); if (!disc) return "Cannot open the .bin file"; }
  uint32_t first = 0;                     /* skip the lead-in, file number 0 */
  const uint8_t *s = pd_sector(0);
  if (!s || s[0] || s[1] != 0xFF || s[11]) return "Not a raw 2352-byte image";
  while (first < size && (s = pd_sector(first)) && s[16] != 1) first++;
  if (first >= size || !s) { first = 0; printf("PLAYDIA: no stream mark\n"); }
  pd_start(size, base, first);
  printf("PLAYDIA: %s, %lu sectors, disc address %lu, stream at %lu\n", best, (unsigned long)size, (unsigned long)base, (unsigned long)first);
  return NULL;
}

/* ---- screen: 248x216, or stretched to 320x240 (4:3, as on a TV) ---- */
static uint16_t xmap[320]; static uint8_t xfrac[320];
static void screen_init(void)
{
  for (int x = 0; x < 320; x++) {
    uint32_t p = (uint32_t)(((uint64_t)x * (247u << 16)) / 319); xmap[x] = p >> 16; xfrac[x] = (p & 0xFFFF) >> 11;
    if (xmap[x] == 247) { xmap[x] = 246; xfrac[x] = 32; }
  }
}
static inline uint32_t spread(uint32_t c) { return (c | c << 16) & 0x07E0F81F; }
static inline uint32_t mix(uint32_t a, uint32_t b, uint32_t f) { return ((a * (32 - f) + b * f) >> 5) & 0x07E0F81F; }
static void draw(uint16_t *fb)
{
  const uint16_t *p = PD.picture;
  if (!p) { memset(fb, 0, 320 * 240 * 2); return; }
  if (odroid_display_get_scaling_mode() == ODROID_DISPLAY_SCALING_OFF) {
    memset(fb, 0, 320 * 12 * 2); memset(fb + 320 * 228, 0, 320 * 12 * 2);
    for (int y = 0; y < PD_H; y++) {
      uint16_t *o = fb + (y + 12) * 320;
      memset(o, 0, 36 * 2); memcpy(o + 36, p + y * PD_W, PD_W * 2); memset(o + 36 + PD_W, 0, 36 * 2);
    }
    return;
  }
  static uint32_t line[2][320]; int have = -1;
  for (int y = 0; y < 240; y++, fb += 320) {
    uint32_t q = y * (215u << 16) / 239; int sy = q >> 16; uint32_t f = (q & 0xFFFF) >> 11;
    if (sy == 215) { sy = 214; f = 32; }
    for (int k = 0; k < 2; k++) {         /* the two source lines, stretched once */
      if (have >= sy + k) continue;
      const uint16_t *s = p + (sy + k) * PD_W; uint32_t *o = line[(sy + k) & 1];
      for (int x = 0; x < 320; x++) { const uint16_t *t = s + xmap[x]; o[x] = mix(spread(t[0]), spread(t[1]), xfrac[x]); }
      have = sy + k;
    }
    const uint32_t *a = line[sy & 1], *b = line[(sy + 1) & 1];
    for (int x = 0; x < 320; x++) { uint32_t c = mix(a[x], b[x], f); fb[x] = (uint16_t)(c | c >> 16); }
  }
}
static void repaint(void) { draw(lcd_get_active_buffer()); common_ingame_overlay(); }
static void *screenshot(void) { draw(lcd_get_active_buffer()); return lcd_get_active_buffer(); }

/* ---- saved states: position, choice, sound filter, picture ---- */
#define MAGIC 0x31414450u
typedef struct { uint32_t magic, sectors; pd_state_t s; uint32_t has_picture; } head_t;
static bool save_state(const char *path)
{
  head_t h = {MAGIC, PD.sectors, PD.s, PD.picture != NULL};
  FILE *f = path ? fopen(path, "wb") : NULL; if (!f) return false;
  wdog_refresh();
  bool ok = fwrite(&h, 1, sizeof h, f) == sizeof h;
  if (ok && PD.picture) ok = fwrite(PD.picture, 1, PD_W * PD_H * 2, f) == PD_W * PD_H * 2;
  if (fclose(f)) ok = false;
  if (!ok) remove(path);
  return ok;
}
static bool load_state(const char *path)
{
  head_t h; FILE *f = path ? fopen(path, "rb") : NULL; if (!f) return false;
  wdog_refresh();
  bool ok = fread(&h, 1, sizeof h, f) == sizeof h && h.magic == MAGIC && h.sectors == PD.sectors;
  if (ok && h.has_picture) ok = fread(pd_back(), 1, PD_W * PD_H * 2, f) == PD_W * PD_H * 2;
  fclose(f);
  if (ok) { pd_restore(&h.s); pd_set_picture(h.has_picture); }
  return ok;
}
static void wake_up(void)
{
  if (odroid_settings_cpu_oc_level_get() == 0) SystemClock_Config(2);
  odroid_audio_init(RATE);
  audio_start_playing_full_length(audio_get_buffer_full_length());
  /* Sleep unmounts the card, which closes every file: open the disc again. */
  if (chd_disc_active()) chd_disc_wake();
  else if (disc) { fclose(disc); disc = fopen(disc_path, "rb"); }
  cache_at = PD_NONE;
}

static void leave(const char *why)
{
  for (int i = 0; i < 2; i++) {
    lcd_clear_active_buffer();
    odroid_overlay_draw_text(16, 104, 288, why, 0xFFFF, 0);
    odroid_overlay_draw_text(16, 124, 288, "Press a button", 0x8410, 0);
    lcd_swap(); lcd_wait_for_vblank();
  }
  for (int up = 0; ; ) {
    wdog_refresh(); HAL_Delay(20); odroid_input_read_gamepad(&joystick);
    bool any = joystick.values[ODROID_INPUT_A] || joystick.values[ODROID_INPUT_B] || joystick.values[ODROID_INPUT_START];
    if (!any) up = 1; else if (up) break;
  }
  odroid_system_switch_app(0);
}

int app_main_playdia(uint8_t load, uint8_t start_paused, int8_t slot)
{
  if (odroid_settings_cpu_oc_level_get() == 0) SystemClock_Config(2);
  odroid_system_init(APPID_CORE, RATE);
  odroid_system_emu_init(&load_state, &save_state, &screenshot, NULL, &wake_up, NULL, NULL);
  common_emu_state.pause_after_frames = start_paused ? 2 : 0;
  if (start_paused) odroid_audio_mute(true);
  lcd_setup_framebuffers(LCD_MODE_RGB565);
  lcd_clear_buffers();
  screen_init();
  const char *why = open_disc(ACTIVE_FILE->path);
  if (why) { printf("PLAYDIA: %s\n", why); leave(why); return 0; }
  common_emu_state.frame_time_10us = (uint16_t)(100000 / PD_FPS + 0.5f);
  audio_start_playing(SAMPLES);
  if (load) odroid_system_emu_load_state(slot);
  odroid_dialog_choice_t options[] = {ODROID_DIALOG_CHOICE_LAST};
  while (true) {
    wdog_refresh();
    bool show = common_emu_frame_loop();
    odroid_input_read_gamepad(&joystick);
    common_emu_input_loop(&joystick, options, &repaint);
    common_emu_input_loop_handle_turbo(&joystick);
    const uint8_t *j = joystick.values; unsigned in = 0;
    if (j[ODROID_INPUT_START] || j[ODROID_INPUT_SELECT] || j[ODROID_INPUT_X]) in |= PD_START;
    if (j[ODROID_INPUT_B]) in |= PD_B;
    if (j[ODROID_INPUT_A]) in |= PD_A;
    if (j[ODROID_INPUT_RIGHT]) in |= PD_RIGHT;
    if (j[ODROID_INPUT_LEFT]) in |= PD_LEFT;
    if (j[ODROID_INPUT_UP]) in |= PD_UP;
    if (j[ODROID_INPUT_DOWN]) in |= PD_DOWN;
    pd_frame(in);
    bool mute = common_emu_sound_loop_is_muted();
    static int16_t drain[SAMPLES];        /* muted: the sound still has to move on */
    pd_audio(mute ? drain : audio_get_active_buffer(), SAMPLES, RATE, mute ? 0 : common_emu_sound_get_volume());
    if (show) { draw(lcd_get_active_buffer()); common_ingame_overlay(); lcd_swap(); }
    common_emu_sound_sync(false);
  }
  return 0;
}
