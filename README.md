# pasogo-emu

**An emulator for the Koei PasoGo (1996), the handheld Go machine: a Vadem VG230 "PC on a chip"
with a 320x240 LCD, a d-pad, two buttons, and cartridges that carry their own BIOS, a small DOS
and a FAT disk.**

pasogo-emu is not affiliated with Koei. The name is used only to say which console this emulates.

## Status

First session (2026-11-06):

- The console worked out from its cartridges and from Vadem's register manual: the BIOS lives on
  each cartridge, the rest of the ROM is a FAT12 disk KOEI-OS runs a DOS program from. See
  [docs/HARDWARE.md](docs/HARDWARE.md).
- The NEC V30 (with NEC's own instructions) and the VG230 (memory mapping, 8259, 8254, the
  keypad scanner, the LCD controller, the RTC and its CMOS RAM, the power manager's registers,
  the buzzer) are written for this project, in C.
- The three cartridges dumped so far reach their menus and play: Tsuyoku Naru Tesuji's problems
  (a right answer is taken, a wrong one turned down), Igo Meikyokushuu's game records, Denshi
  Goban's board (its records kept in the SRAM across runs).
- A window with the buzzer, the keyboard and game controllers; the SRAM kept beside the
  cartridge, the console's clock across runs. The buzzer's pitch is measured on a
  recording of a real console.

## Bring your own dumps

This repository contains no cartridge data and never will. A PasoGo dump is the mask ROM as it
is (512 KB or 1 MB, the `ks-10xx.ic4` of the MAME software list), alone or in a zip. No BIOS is
needed: the cartridge has it.

## Release

Builds are on the [Releases](https://github.com/vs-sr-dev/pasogo-emu/releases) page:

- **Windows** (64-bit): `pasogo-emu-<version>-win64.zip`, SDL2.dll included.
- **Linux** (x86-64, glibc 2.34 or later): `pasogo-emu-<version>-linux-x86_64.tar.gz`. It uses the
  system's SDL2: `libsdl2-2.0-0` on Debian and Ubuntu, `SDL2` on Fedora, `sdl2` on Arch.

`tools/package_release.sh` (Windows) and `tools/package_linux.sh` (Linux, WSL included) make them
in `dist/` from a clean Release build, with `pasogo-emu`, `pasogo-cli`, the README and the licences.
`tools/smoke_test.sh PACKAGE` checks that one starts.

`tools/test_snake.sh PACKAGE` builds Brick Snake (below) and plays it on one.

[GitHub Actions](.github/workflows/build.yml) runs the four on every push and pull request (the
packages are kept with the run), and on a tag `v<version>` puts the packages in a draft release.
It has none of Koei's cartridges to run: before a release, `tools/compare_builds.sh CART...` (WSL) plays yours
on the two packages in `dist/` and checks that pictures, memory, cycles and sound are the same.

## Build

Windows: MSYS2 MinGW 64-bit with `mingw-w64-x86_64-gcc`, `mingw-w64-x86_64-cmake`,
`mingw-w64-x86_64-ninja` and `mingw-w64-x86_64-SDL2`:

```
cmake -S . -B build -G Ninja
cmake --build build
```

Linux: `build-essential` (or gcc and make), `cmake`, `pkg-config` and `libsdl2-dev` (the names on
Debian and Ubuntu), then:

```
cmake -S . -B build
cmake --build build
```

Without SDL2 only the headless runner, `pasogo-cli`, is built.

## Running

`build/pasogo-emu CART.ic4`, or drop a cartridge on its window. A zip of cartridges works too:
the first is loaded, PageUp and PageDown go through the others. `--scale N` sets the window size.
On the cartridges that have it, the SRAM is kept as `NAME.sav` beside the cartridge, NAME being
the cartridge file's name (for one in a zip: the file's inside the zip, as `ks-1009.sav`, beside
the zip). The console's clock and its CMOS RAM are kept as `pasogo.rtc` beside the program; on
Linux, in `~/.local/share/pasogo-emu/` if the program's folder cannot be written to.

| PasoGo | Keyboard | Controller |
|---|---|---|
| Pad | arrows | d-pad, left stick |
| A (○, confirm) | Z, Enter | A |
| B (×, cancel) | X, Backspace, Esc | B |

F3, on Denshi Goban (KS-1009), turns on the computer player its program has and never uses: for White,
for Black, for both, off again; each time the console starts again (`--computer white|black|both`;
`--kyu 6` to `15`, 6 being meant as the strongest). [How it was found](docs/HARDWARE.md#the-computer-player-inside-denshi-goban).

F2 resets (power off and on), P pauses, F11 is full screen, F12 saves a screenshot. F5 and F6 move
the buzzer to the next note down or up (A = 440 Hz), its own pitch being a stop between A#7 and B7
(`--buzzer HZ` sets any; 3781 Hz is the default, measured on a recording of a real console), F7 plays a beep to compare.

## Homebrew

[Brick Snake](homebrew/snake/) is a small game written for the PasoGo: a whole cartridge, with no code
of Koei's, so one that can be here. It is on the Releases
page (`brick-snake.ic4`), or builds with NASM.

## The headless runner

```
pasogo-cli CART [--frames N] [--png OUT.png] [--shots EVERY PREFIX] [--keys FRAME:MASK ...]
                [--log FILE] [--io] [--trace FILE] [--trace-from FRAME] [--ram FILE] [--sram on|off]
                [--wav FILE] [--computer white|black|both] [--kyu 6-15]
```

It runs a cartridge for N frames with scripted buttons (`tools/script.py` writes the `--keys`),
and keeps pictures, a log of anything the emulator does not know (`--io`: every port access), an
instruction trace, the RAM or the sound. `tools/vram.py` draws the display memory from a RAM dump.

## Licence

MIT (`LICENSE`). See `THIRD_PARTY_NOTICES.md` for the sources.
