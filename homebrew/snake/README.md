# Brick Snake

Snake for the Koei PasoGo, in the manner of the "Brick Game" handhelds: ten columns by twenty rows of
bricks.

It is a whole cartridge of its own, with no code of Koei's: the PasoGo has no BIOS inside, so the
program starts at the reset vector and sets up the VG230 by itself (the registers are explained in
[docs/HARDWARE.md](../../docs/HARDWARE.md)). It has only run in pasogo-emu, never on a real console.

## Playing

`pasogo-emu snake.ic4`, or drop it on the window.

| PasoGo | On the title | In the game |
|---|---|---|
| Pad left, right | speed, 1 to 9 | turn |
| Pad up, down | level, 1 to 5 (the walls) | turn |
| A | start | |
| B | | pause (A or B to go on) |

A piece of food is worth 10 x (speed + level - 1); every ten, the speed goes up by one. The record is
kept in the cartridge's SRAM (`snake.sav` beside it in the emulator).

## Building

With [NASM](https://www.nasm.us/), in this folder:

```
nasm -f bin -o snake.ic4 snake.asm
```

MIT licence, as the rest of the repository.
