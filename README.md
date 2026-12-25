# Bandai Playdia for the Game & Watch (Retro-Go SD)

A Bandai Playdia core for Retro-Go SD, based on
[PlaydiaEmu](https://github.com/AloysHF/PlaydiaEmu) and rewritten in C for the console.
It is a standalone core: the firmware loads `playdia.bin` from the SD card, nothing in the firmware
has to change.

> **Status: early.** Two games have been checked on a PC and in a Game & Watch emulator, running the
> real Retro-Go SD firmware. **It has not been tested on a real console yet**: speed and sound there
> are unknown.

## Usage

- **The core:** `playdia.bin` in `/cores/`. Needs a Retro-Go SD firmware that loads external cores
  (firmware ABI 2, see `SDK_VERSION`).
- **The games:** in `/roms/playdia/`. No BIOS needed.
  - **`.chd`** (recommended): one file per game, straight in `/roms/playdia/`, no folder. Games show
    up in the list like any other ROM and start from there.
  - **`.cue` + `.bin`**: raw 2352-byte sectors, one folder per game.
- **The buttons:** the disc offers up to seven choices, one per button of the Playdia controller:
  - the D-pad, A and B are the Playdia's;
  - GAME and TIME are START (so is START on the Zelda console).
- **The screen:** stretched to 320x240 (4:3, as on a TV), or 1:1 (248x216) with scaling off.
- **Saves:** Retro-Go states (Save & Continue, Reload, Save & Quit…). States of a `.cue` and of a
  `.chd` of the same game are separate.
- **Speed:** with no overclocking set, the core runs the CPU at its top stock-safe clock, as the
  other external cores do.

SD card layout:

```
/cores/playdia.bin
/roms/playdia/Title.chd           a game
/roms/playdia/Title.chd.map       its index, written by the core on first launch
```

## CHD files

CHD version 5 images made by `chdman` (it comes with MAME) with its default CD settings:

    chdman createcd -i "Title.cue" -o "Title.chd"

The first launch of a `.chd` takes a few seconds longer, on a black screen: the core unpacks the
index of the file once and keeps it next to the game (`.chd.map`, about 0.5 MB). It can be deleted,
the core writes it again. Nothing is written to the flash.

The two games tested take about 600 MB each as `.chd`.

## How it works

The Playdia plays full-motion video from the disc, and the disc itself drives the game. There is no
BIOS and no CPU to emulate here: the core reads 75 sectors per second and follows what they hold.

- **Pictures:** 248x216, 4x4 transform blocks with variable-length codes, decoded straight to RGB565.
- **Sound:** CD-XA ADPCM, mixed down to mono for the console's speaker.
- **Commands:** jumps, choices and time limits, read from the video stream.

Known limits:

- two disc commands (`0x88` and `0xB0`) are not understood yet and are ignored;
- when a disc reaches its end, the core starts it again from the beginning.

## Verification

Against PlaydiaEmu (libretro core), on a PC, with two complete games:

- **Whole discs:** the 68,719 pictures are identical, in RGB565, and so is the decoded sound.
- **Scripted play:** 45,000 frames with random buttons, several runs per game. Same picture, same
  sector and same choices on every frame, up to the end of the disc.
- **CHD:** all the 615,355 sectors read from the `.chd` files are identical to the `.bin` files, in
  order and with 4,000 random jumps per game.
- **Damaged files:** broken discs and broken `.chd` files, under AddressSanitizer and UBSan. No
  memory error: the bad parts are skipped, or the file is refused.

In a Game & Watch emulator, with the real firmware: game list, launch, choices, pause menu, states and
sleep.

## Building

    make            # playdia.bin (arm-none-eabi-gcc in the PATH, python3 with Pillow)

## Where the code comes from

- `src/ak8000.c`, `src/xa.c`, `src/player.c`: pictures, sound and disc commands. A C rewrite of
  PlaydiaEmu's, from its libretro copy, commit 6f56497 (BSD-3-Clause, see `LICENSE-PlaydiaEmu`).
- `src/disc_chd.c`, `src/chd/`: `.chd` reading, from sylverb's
  [PC Engine core](https://github.com/sylverb/pce-go-retro-go-sd), commit fd01995 (MIT, see
  `LICENSE-pce-go-retro-go-sd`). It contains libchdr, the LZMA SDK decoder, zlib and dr_flac. Our
  changes are marked "Playdia".
- `src/main_playdia.c`: the console side.
- `sdk/`: the Retro-Go SD external core SDK (see `SDK_VERSION`).

---

## Credits and licences

- Author: **alfchk**.
- Thanks to **sylverb** for [Game & Watch Retro-Go SD](https://github.com/sylverb/game-and-watch-retro-go-sd), the firmware
  and the core/homebrew template (MIT) this core is built on, and for the `.chd` support of the PC Engine core.
- Thanks to **julenvitoria** for [ScummVM for Game & Watch (Retro-Go SD)](https://github.com/julenvitoria/scummvm-retro-go-sd).
- Thanks to **Aloys (AloysHF)** for [PlaydiaEmu](https://github.com/AloysHF/PlaydiaEmu), the emulator this core is
  made from (BSD-3-Clause), and to **WizzardSK** for the
  [libretro copy](https://github.com/WizzardSK/playdiaemu-libretro) used as the reference.
- Third-party code included: libchdr (BSD-3-Clause, with code by **Aaron Giles** from MAME), LZMA SDK by **Igor Pavlov**
  (public domain), zlib by **Jean-loup Gailly** and **Mark Adler** (zlib licence), dr_flac by **David Reid** (public domain or MIT-0).
- The core as a whole is under the GPL v3 (see `COPYING`); the parts above keep their own licences.
- The games belong to their respective owners and are not distributed here.
