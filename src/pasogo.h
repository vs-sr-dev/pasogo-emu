/* pasogo-emu - the Koei PasoGo: a Vadem VG230 (a V30 with PC/XT logic around it, an LCD
 * controller, EMS-style memory mapping, an RTC and a power manager), 1 MB of DRAM, a
 * cartridge (a 16-bit mask ROM that holds the BIOS, KOEI-OS and a FAT disk; on some, 32 KB of
 * battery SRAM wired as PC Card A), a d-pad, two buttons and a buzzer.
 * See docs/HARDWARE.md for what is known and how. */
#ifndef PSG_PASOGO_H
#define PSG_PASOGO_H

#include <stdint.h>
#include <stdio.h>

#include "v30.h"

#define MASTER_HZ   32220000u           /* X1 (CPUOSC); the CPU runs at a fraction of it */
#define TCLK_DIV    27u                 /* the 8254's 1.19 MHz */
#define FRAME_HZ    69.9161             /* the LCD's measured VSync */
#define MASTER_PER_FRAME 460836u        /* MASTER_HZ / FRAME_HZ */
#define SCREEN_W    320
#define SCREEN_H    240
#define AUDIO_HZ    44100
#define BUZZER_HZ   3729                /* A#7: by ear, from a recording (docs/HARDWARE.md) */

/* the buttons, as bits of pasogo.keys (1: down) */
enum {
	KEY_UP = 1, KEY_DOWN = 2, KEY_LEFT = 4, KEY_RIGHT = 8,
	KEY_A = 16, KEY_B = 32,
};

typedef struct pic8259
{
	uint8_t irr, isr, imr;
	uint8_t vec;                 /* ICW2 */
	uint8_t icw_step, icw4;
	uint8_t read_isr;            /* OCW3 */
	uint8_t auto_eoi;
} pic8259;

typedef struct pit_ch
{
	uint16_t reload, count;
	uint8_t mode, rw;            /* rw: 1 lo, 2 hi, 3 lo then hi */
	uint8_t latched, read_hi;
	uint16_t latch;
	uint8_t wlo, write_hi;
	uint8_t out, armed;
} pit_ch;

typedef struct pasogo
{
	v30 cpu;
	uint8_t dram[0x100000];
	uint8_t *rom;
	uint32_t rom_size;           /* a power of two, >= 64 KB */
	uint32_t rom_crc;
	uint8_t sram[0x8000];
	int has_sram;
	int sram_dirty;

	/* the 28 map registers (80000-EFFFF in 16 KB pages), through ports 6C/6E/6F */
	uint8_t map_index;
	uint16_t map[28];

	/* the VG230's own registers, through ports 26/27 */
	uint8_t vgi;
	uint8_t vg[256];
	uint8_t pmu_locked;          /* C1 bit 0: the PMU registers until C1 is read */
	unsigned cpu_div;            /* CPUCLK = CPUOSC / cpu_div (index 01) */

	pic8259 pic;
	pit_ch pit[3];
	uint32_t tclk_frac;          /* master clocks not yet a TCLK tick */
	uint16_t time_base;          /* index 30/31: up-counter at TCLK */

	/* the CGA LCD controller */
	uint8_t crtc_index, crtc[256];
	uint8_t mode_a, mode_b;      /* 3D8, 3DE */
	uint8_t ppia, ppib;          /* ports 60 (the BIOS's translated scan code), 61 */
	uint8_t nmi_mask;            /* port A0 */
	uint8_t dma[0x20];

	/* the RTC: binary seconds, minutes, hours and a 12-bit day count; 64 bytes of CMOS RAM */
	uint64_t rtc_frac;           /* master clocks into this second */
	uint8_t rtc[8];              /* 70-74 as kept (sec, min, hour, day lo, day hi) */
	uint8_t cmos[64];

	/* the buzzer (GPIO3) as samples */
	int16_t audio[4096];
	int audio_n;
	uint32_t audio_frac;
	uint32_t buzz_phase;
	float buzz_level;            /* 0 silent .. 1 on, ramped */
	uint32_t buzzer_hz;          /* the buzzer's own oscillator */
	uint32_t test_beep;          /* samples of a beep not asked for by the program (tuning) */

	int keys;
	int powered_off;             /* the PMU was told OFF or SUSPEND */
	uint64_t frame;
	uint64_t master;             /* master clocks run */
	uint64_t frame_master;       /* where this frame ends */
	uint32_t pixels[SCREEN_W * SCREEN_H];

	/* reporting; trace: called before each instruction */
	void (*trace)(struct pasogo *p);
	FILE *log;
	int log_io;                  /* every port access */
	uint32_t unknown_hits;
} pasogo;

/* 0, or an error message */
const char *pasogo_load(pasogo *p, const uint8_t *rom, uint32_t size);
/* a cold start: the DRAM cleared (the SRAM, the RTC and its CMOS RAM are kept) */
void pasogo_reset(pasogo *p);
/* runs one LCD frame (69.9 Hz) and draws it into pixels; the buzzer's samples are in audio */
void pasogo_frame(pasogo *p);
/* the display memory into pixels, as the panel shows it */
void pasogo_render(pasogo *p);
/* the RTC moved on by s seconds (for the time the emulator was not running) */
void pasogo_rtc_advance(pasogo *p, uint64_t s);

#endif
