# The PasoGo, as worked out

What pasogo-emu knows about the Koei PasoGo (1996) and where each piece comes from: the
cartridges' own code (their BIOS, KOEI-OS and programs, read with a disassembler and watched
running), Vadem's *VG230 General Description* (the register manual of the chip the console is
built on), the PCB notes gathered in MAME's `pasogo` driver, and photographs of the boxes and
of a manual for what Koei printed on them. Things not settled are marked
**open**.

## The console

| Part | What it is |
|---|---|
| SoC | Vadem VG230 "single-chip PC platform": a NEC V30HL (uPD70116, an 8086 with the 80186's additions and NEC's own), PC/XT logic (8259, 8254, 8237, PPI), a CGA-compatible LCD controller, memory mapping, a keyboard scanner, an RTC with 64 bytes of CMOS RAM, a power manager |
| Clock | X1, 32.22 MHz (CPUOSC). The CPU runs at a fraction of it set by the BIOS (below) |
| RAM | 1 MB of DRAM (two HM514800, 512K x 8, as one 16-bit bank) |
| Screen | a 320x240 monochrome LCD (blue pixels), 69.9 Hz |
| Input | a d-pad and two buttons (A = ○, confirm; B = ×, cancel), a power switch, a contrast wheel (VR1) |
| Sound | a buzzer on a GPIO pin |
| Cartridge | a 16-bit mask ROM (4 or 8 Mbit); on some, 32 KB of SRAM with a coin cell. A 44-contact edge connector, 22 a side (CN1); the pinout is **open** |

From the back of its box: パーソナル囲碁コンピュータ「パソ碁」 ("personal Go computer PasoGo"), KH-1003,
© 1996, 39,800 yen before tax, cartridges sold apart. The LCD is 5.6 inches; six AA cells last about
20 hours (alkaline); an AC adapter was sold separately.

## The cartridge

There is no BIOS in the console: **every cartridge carries its own**, in its first 64 KB, which
the VG230 maps at F0000-FFFFF.

| Offset | Contents |
|---|---|
| 0x00000 | the interrupt vector table the BIOS copies to 0000:0000 |
| 0x00400 | KOEI-OS ("KOEI-OS Ver 1.00"): a small DOS; the BIOS jumps to F040:0000, it copies itself to A000:0000 and starts the program `SHELL.SYS` names |
| 0x0D000 | the BIOS: "KOEI VG230 BIOS Ver.1.02 07/16/96 Copyright (C) 1996 KOEI Co.,Ltd." (1.01, 02/15/96, on KS-1004) |
| 0x0FFF0 | the reset vector (`JMP F000:D166`) and the BIOS date at 0xFFF5, as on a PC |
| 0x10000 | the font (kanji and kana bitmaps), the same on every cartridge |
| 0x24000 | a FAT12 table (media byte FB) |
| 0x24800 | the root directory (128 entries) |
| 0x25800 | the data, from cluster 2; clusters of 1 KB |

The disk has no boot sector: KOEI-OS knows the layout. A chain ends with FFF or with F00 (both
appear; F00 is not an end marker in DOS's FAT12, so a FAT tool will see broken chains); the
files are contiguous anyway. `SHELL.SYS` is a text file naming the program (`GO.EXE`,
`MEI_B.EXE`, `TESUJI.EXE`). The programs are DOS MZ executables.

The cartridges seen so far:

| Serial | Title | Size | BIOS | Program | SRAM |
|---|---|---|---|---|---|
| KS-1004 | Igo Meikyokushuu Dai-1-kan | 512 KB | 1.01 | MEI_B.EXE + GO_000-015.NEW (game records) | no |
| KS-1009 | Denshi Goban | 1 MB | 1.02 | GO.EXE + PTN*.BIN, STRING.RES | yes |
| KS-1010 | Tsuyoku Naru Tesuji Dai-1-kan | 512 KB | 1.02 | TESUJI.EXE + TESUJI_2.NEW (problems) | probably not (see below) |

The MAME software list also has KS-1001, KS-1002 and KS-1003; in the Internet Archive set this
project started from, those three files are copies of KS-1009 and KS-1004 under other names (their
CRCs are not the list's).

**The catalogue.** Eleven cartridges, as in the notes of MAME's software list (after
[Krae_man's PasoGo page](https://alexjforsyth.wordpress.com/)); a photograph of the whole set shows
their covers and serials. The back of KS-1010's manual (1996) lists the first ten, developed by GAM
(株式会社ジー・エー・エム) and sold by Koei, and announces more ("tesuji, joseki, great games"). Prices are
before tax.

| Kind | Title | Yen | What the list says | Serial |
|---|---|---|---|---|
| 対局 | 対局くん・I (Taikyoku-kun I) | 9,800 | plays at 15 to 6 kyu, up to 9 handicap stones | KS-1001 |
| 対局 | 電子碁盤 (Denshi Goban) | 8,800 | a board for two and for studying games; keeps 30 | KS-1009 |
| 詰碁 | 楽しい詰碁 第1巻 (Tanoshii Tsumego 1) | 7,800 | 150 problems | KS-1002 |
| 詰碁 | 楽しい詰碁 第2巻 (Tanoshii Tsumego 2) | 7,800 | 150 more, a little harder | KS-1003 |
| 手筋 | 強くなる手筋 第1巻 (Tsuyoku Naru Tesuji 1) | 7,800 | 100 problems | KS-1010 |
| 棋譜 | 囲碁名局集 第1巻 (Igo Meikyokushuu 1) | 5,800 | 15 games | KS-1004 |
| 棋譜 | 94年度三大タイトル挑戦手合集 | 5,800 | 10 games from the 1994 Kisei, Meijin and Honinbo matches | KS-1005 |
| 棋譜 | 歴代棋聖戦名局集 | 5,800 | 10 games from the Kisei matches | KS-1006 |
| 棋譜 | 棋界覇王伝・古典編 | 5,800 | 10 classical games, Dosaku to Shusai | KS-1007 |
| 棋譜 | 棋界覇王伝・現代編 | 5,800 | 10 modern title games | KS-1008 |
| 対局 | 手談対局 (Shudan Taikyoku) | ? | not listed; its cover says 日本棋院四級認定, rated 4 kyu by the Nihon Ki-in | KS-1011 |

KS-1005 to KS-1008 and KS-1011 are not dumped, as far as MAME's list knows. The dumps agree with Koei's
list where they can: KS-1004 has 15 game files, KS-1010's `TESUJI_2.NEW` is 100 records of 512 bytes.

The covers have a colour: blue for KS-1001 and KS-1009, green for the problems (KS-1002, KS-1003,
KS-1010), red for the game records (KS-1004 to KS-1008), black for KS-1011.

**Which cartridges have the SRAM.** MAME's two notes disagree: the driver's lists KS-1001 and KS-1010 with
SRAM and KS-1009 with only a mask ROM; the software list's, cartridge by cartridge, has it on KS-1001 and
KS-1009 (a 62256, a 3 V cell and a reset chip) and not on KS-1010. The programs side with the second.
Denshi Goban tests and initialises the SRAM through `INT 13h` drive 1 at start-up (`SRAMTEST`, then
sector writes) and keeps its game records there; without it, it stops on
「棋譜が壊れています。棋譜を初期化中です。」 ("the records are broken; initialising them") and never gets further.
With it, 「対局の再開・再現」 answers 「記録はありません」 ("no records") as it should. KS-1010's program has
no `INT 13h` in it, never touched the SRAM in the runs made so far and runs the same without it.
pasogo-emu still gives it to KS-1010, where it does nothing.

### The computer player inside Denshi Goban

Denshi Goban (KS-1009) was sold as a board for two people and for studying games. Its program has a
**complete computer player that it never turns on**. Woken up, it answers every move, takes stones, and
has played whole games against itself.

How it was found: `GO.EXE` is 419 KB, the disk has 230 KB of pattern files (`PTN*.BIN`, January 1996), and
among the messages are 「ただいま考慮中です。」 ("thinking"), 「ウーン」 ("hmm") and 「投了します。」 ("I resign").

How it works (offsets in the `GO.EXE` file, which is at 0x25800 in the ROM):

- The main loop (0x1B0C7) looks at whose turn it is and at two flags, "White is the computer" and "Black
  is the computer". If the flag is set it calls the player (0x1CECE), which loads the pattern files it
  needs one after the other and goes through some dozens of analysis modules (0x03000-0x17000).
- The flags are copied from the game's record when a game starts or goes on (0x17FBB). The record comes from
  the settings in the SRAM, whose first contents are the file `PROFILE`: at 0x06 and 0x1A the names (白,
  黒), at 0x42 and 0x46 the flags for White and Black, both 0, at 0x58 the strength, 6.
- The strength is in kyu: the names 6級 to 15級 are still in the program, as if for a menu. The routine that
  picks the move (0x037D3) adds noise to the value of each candidate, up to 7 for 6 kyu and 63 for 12 to
  15, more or less as the game goes on: 6 is meant to be the strongest. (Four games of 6 kyu
  against 15 did not show it clearly.)
- The same player is called for the automatic count at the end of a game, which may be why it was left in.

pasogo-emu turns it on with F3, or `--computer white|black|both` and `--kyu 6-15`: three `MOV AX,ES:[...]`
of the copy at 0x18006, 0x18016 and 0x18036 become `MOV AX,value`, in memory only. A move takes 6 to 7
seconds at the emulated speed (7 to 8 from the button to the beep), whatever the strength.

**It is Taikyoku-kun I's program (KS-1001), or close kin.** The strengths, 6 to 15 kyu, and the handicaps, up
to 9 stones, are those Koei's list gives for it. On the boxes, its game screen has the same layout and its
title screen the same background and menu frame. And its name is on the disk: `SRAM.ORG` (11 February
1996, seven months before `GO.EXE`), which nothing seems to use, is a developer's SRAM, with a game against
「対局くん (6級)」, as the box shows the computer player. The computer has Black there, as on the
box and in a real KS-1001 (on video, it plays first). It loads: thirty saved games, the first
one won by a 「こうえい たろう」 (Koei Taro). Both beep for 75 ms in a game, and
only when the computer has played, not for the player's own stone (Taikyoku-kun I on a recording of a
real console); the problem cartridges beep for 20 ms ([below](#the-buzzer)). **Open**: whether the player is the same as in the cartridge
sold; only a dump of KS-1001 can tell.

## Memory

| Address | What |
|---|---|
| 00000-7FFFF | DRAM, direct |
| 80000-B7FFF, C0000-EFFFF | 26 windows of 16 KB, each set by a map register |
| B8000-BFFFF | the CGA buffer: the top 32 KB of the DRAM (index 06 can move it) |
| F0000-FFFFF | the BIOS: the cartridge's first 64 KB |

The map registers are reached through port 6C (the window's address bits 19-14, shifted left by
2: 80, 84 ... B4, C0 ... EC) and the data ports 6E (low) and 6F (high). The value:

| Bits | Meaning |
|---|---|
| 15 | enable (a disabled window below A0000 is plain RAM) |
| 14-12 | the device: 1 RAM, 2 ROM #0 (the cartridge's mask ROM), 3 ROM #1 (nothing), 4 PC Card A (the cartridge's SRAM), 5 PC Card B (nothing) |
| 11-0 | the 16 KB page in that device (address bits 25-14) |

Index 04 bit 7 enables mapping as a whole. The BIOS maps 80000-B7FFF to RAM pages 20-2D (so they
read as plain RAM), leaves C0000-E7FFF empty, and maps E8000-EFFFF to RAM pages 3E-3F, the same
RAM as the CGA buffer.

The SRAM sits on the low byte lane of PC Card A: its byte n is at card address 2n (odd addresses
read nothing). The BIOS reads it with `LODSW` / `STOSB` and writes it with `LODSB` / `STOSW`.

## The BIOS

A cut-down PC BIOS. Its services, as the cartridges use them:

| Interrupt | What |
|---|---|
| 08 (IRQ0) | the 18.2 Hz tick: the time of day at 0040:006C, and the keypad scan (below) |
| 0A (IRQ2) | the RTC: reads and clears its status |
| 10 | video |
| 11, 12 | equipment, memory size |
| 13 | the disks. AH=06 read, AH=07 write (drive 1 only), AH=98 the size in 1 KB sectors: drive 0 is the cartridge ROM (1024 sectors), drive 1 the SRAM (32). It pages them in through the window at E0000 |
| 14 | the serial port (none on the PasoGo) |
| 15 | AH=7D: the PMU supply bits; AH=7E: the buzzer (AL 0 off, 1 on, 2 on for CX ms); AH=86: wait CX:DX µs; AH=50 (not looked into) |
| 16 | the keypad as a keyboard: AH=00 waits (with a 60 s time-out), 01 peeks, 02 the raw buttons, and repeat settings |
| 1A | the time of day, from the RTC |

Its waits count the BIOS time base (index 30/31, 1.19 MHz: 1190 counts a millisecond) and slow
the CPU to CPUOSC/8 while they wait.

## The VG230's registers as the PasoGo uses them

Ports 26 (index) and 27 (data); the BIOS writes most of them from a table at F000:D098.

| Index | Register | The PasoGo |
|---|---|---|
| 01 | bus cycle mode: CPUCLK divisor (bits 7-5: /2 /3 /4 /6 /8) | 4B: **CPUOSC/4, 8.05 MHz**; 8B (/8) during BIOS waits |
| 02, 03 | wait states | 00: none |
| 04 | memory control: mapping enable, the RAM type | 87 |
| 06 | where the LCD fetches from | 00: the top 32 KB of RAM |
| 07 | LCD controller enable (bit 7 = off) | 00 |
| 09, 0A | keyboard scan lines, return lines | the BIOS drives scan line 0 and reads RET0-5 (below) |
| 30, 31 | the BIOS time base: a 16-bit up-counter at 1.19 MHz | read by every wait |
| 32, 33 | GPIO mode, GPIO data | 32 = A3 (GPIO2 and GPIO3 outputs); 33 bit 3 is the buzzer, bit 2 is set at start-up (**open**: what it drives) |
| 38 | top of memory | 2E |
| 70-74 | RTC: seconds, minutes, hours (binary), a 12-bit day count | the clock |
| 75-78, 79, 7A | RTC alarm, mode (bit 0 1 Hz interrupt, bit 1 alarm, bit 5 hold), status (bit 7 valid; bits 0-1 cleared by writing 1) | IRQ2 |
| 80-BF | 64 bytes of CMOS RAM on the RTC's battery | |
| C0-DB | the power manager | C1 is read in every wait loop (bit 1: low battery) |

### The keypad

Scan line 0 (index 09 bit 0), return lines RET0-5 (index 0A, 0 = pressed). At every tick the
BIOS turns a newly pressed button into a keyboard code (with typematic repeat on the pad):

| RET | Button | Code |
|---|---|---|
| 0 | A (○) | 1C0D (Enter) |
| 1 | B (×) | 011B (Esc) |
| 2 | Up | 4800 |
| 3 | Down | 5000 |
| 4 | Right | 4D00 |
| 5 | Left | 4B00 |

### The screen

The programs set the CGA controller to the AT&T 640x400 mode (3D8 = 3A, 3DE = 01): four banks of
8 KB, line *y* at `(y & 3) * 0x2000 + (y >> 2) * 80`. The panel (CRTC index CA = 25: 320x240) is a
window on it, from the Window Start address (CRTC C0/C1, 0 here): the left 40 bytes of each of the
first 240 lines, one bit a pixel, 1 = ink. CRTC C2 bit 0 reverses the whole panel. Grey in the
pictures is dithering. The frame rate is MAME's measurement of the real console's VSync: 69.92 Hz
(HSync 16.78 kHz, 240 lines).

### The buzzer

GPIO3 (index 33 bit 3) switches it; nothing else makes sound (the PC speaker path, port 61 and
the 8254's channel 2, is not used). A pin that is only on or off makes a buzzer with its own
oscillator: one pitch. The BIOS's call
(`INT 15h`, AH=7E: off, on, on for CX ms) has no pitch to give, and none of the three cartridges dumped
programs the 8254's channel 2 for a tone or touches port 61.

On the board (PT-GMAIN01D, seen in the teardown of the same video) it is BZ1, a round sealed buzzer
with its + marked. That, a pin held high giving a tone, and a pitch that drifts a little (below), as one
divided from the crystal would not, all point to a buzzer with its own oscillator inside. **Open**: whether the
VG230's speaker output reaches it too; the traces and the two gates (74HC04, MC14071) are on the back of the
board. If it does, it could switch this tone, not play notes cleanly.

**Measured** on a recording of a real console (James Channel's video): **3781 Hz** at power-on
([16:44](https://youtu.be/MlfJLBbNgvM?t=1003)), steady through the beep; between 3771 and 3803 Hz over the
eleven clearest beeps of the video, the short ones being the highest. Nothing sounds an octave below. By ear it had been
taken for A#7, 3729 Hz, the nearest note.

The lengths agree with what the programs ask for:

| Beep | Asked for (CX) | In the video |
|---|---|---|
| power-on, all three cartridges; the computer's stone in Denshi Goban | 75 ms | 73 ms at power-on; 75-76 ms in a game of Taikyoku-kun I (KS-1001), from 19:30 |
| a stone in Tsuyoku Naru Tesuji (KS-1010) | 20 ms | 19-20 ms, in Tanoshii Tsumego 1 (KS-1002), as at [17:52](https://youtu.be/MlfJLBbNgvM?t=1072) |

The second harmonic (7562 Hz) is strong, 7 dB under the first, and the third weak, 34 dB
under; how much of that is the buzzer and how much the camera's microphone is not known. pasogo-emu
plays these three harmonics at these levels, which by ear is the recording's sound (a square wave is not),
with 1 ms ramps.

## KOEI-OS

Enough DOS for one program: the FAT12 disk on drive A, `INT 21h`, MZ loading. **Open**: which
`INT 21h` functions it has, and whether a program can reach drive 1 through it (Denshi Goban
uses the BIOS directly).

## Open

- What GPIO2 drives; the buzzer's own waveform.
- The V30HL's real cycle counts on this bus (DRAM refresh, video fetches): pasogo-emu uses the
  uPD70116's table with no waits, which puts a menu's drawing at about a second.
- The power switch: how the BIOS sees it (the PMU's inputs) and what happens on power-off;
  nothing seen so far asks the PMU for OFF or SUSPEND.
- KS-1001 (Taikyoku-kun I), KS-1002 and KS-1003 (Tanoshii Tsumego 1 and 2), KS-1005 to
  KS-1008 and KS-1011: real dumps.
