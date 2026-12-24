/* pasogo-emu - the machine (see pasogo.h; the register semantics are Vadem's VG230 General
 * Description, what the PasoGo makes of them its cartridges' BIOS: docs/HARDWARE.md) */
#include <math.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>

#include "pasogo.h"
#include "png.h"

static uint8_t s_sink[0x1000];        /* writes to ROM */

static void logf_(pasogo *p, const char *fmt, ...) __attribute__((format(printf, 2, 3)));

static void logf_(pasogo *p, const char *fmt, ...)
{
	if (!p->log)
		return;
	va_list ap;
	va_start(ap, fmt);
	fprintf(p->log, "[%6llu %04X:%04X] ", (unsigned long long)p->frame, p->cpu.op_cs, p->cpu.op_ip);
	vfprintf(p->log, fmt, ap);
	va_end(ap);
}

/* ---- the 8259 ---- */
static void pic_raise(pasogo *p, int n)
{
	p->pic.irr |= (uint8_t)(1 << n);
}

/* the IRQ the CPU would take now, or -1 */
static int pic_pending(const pasogo *p)
{
	uint8_t req = (uint8_t)(p->pic.irr & ~p->pic.imr);
	if (!req)
		return -1;
	for (int n = 0; n < 8; n++) {
		if (p->pic.isr & (1 << n))
			return -1;           /* something of higher priority is in service */
		if (req & (1 << n))
			return n;
	}
	return -1;
}

static int pic_ack(pasogo *p, int n)
{
	p->pic.irr &= (uint8_t)~(1 << n);
	if (!p->pic.auto_eoi)
		p->pic.isr |= (uint8_t)(1 << n);
	return (p->pic.vec & 0xF8) | n;
}

static void pic_write(pasogo *p, int a0, uint8_t v)
{
	pic8259 *c = &p->pic;
	if (!a0) {
		if (v & 0x10) {           /* ICW1 */
			c->icw_step = 2;
			c->icw4 = v & 1;
			c->imr = c->isr = c->irr = 0;
			c->read_isr = 0;
			return;
		}
		if (!(v & 0x08)) {        /* OCW2 */
			int cmd = v >> 5;
			if (cmd == 1) {       /* non-specific EOI */
				for (int n = 0; n < 8; n++)
					if (c->isr & (1 << n)) {
						c->isr &= (uint8_t)~(1 << n);
						break;
					}
			} else if (cmd == 3)  /* specific EOI */
				c->isr &= (uint8_t)~(1 << (v & 7));
			return;
		}
		if (v & 2)                /* OCW3 */
			c->read_isr = v & 1;
		return;
	}
	switch (c->icw_step) {
	case 2:
		c->vec = v;
		c->icw_step = c->icw4 ? 4 : 0;  /* single: no ICW3 */
		return;
	case 4:
		c->auto_eoi = (v & 2) != 0;
		c->icw_step = 0;
		return;
	default:
		c->imr = v;
		return;
	}
}

static uint8_t pic_read(pasogo *p, int a0)
{
	if (a0)
		return p->pic.imr;
	return p->pic.read_isr ? p->pic.isr : p->pic.irr;
}

/* ---- the 8254, at TCLK (CPUOSC / 27 = 1.19 MHz) ---- */
static void pit_write(pasogo *p, int a, uint8_t v)
{
	if (a == 3) {
		int n = v >> 6;
		if (n == 3)
			return;              /* read-back: unused */
		pit_ch *ch = &p->pit[n];
		if ((v & 0x30) == 0) {    /* counter latch */
			ch->latch = ch->count;
			ch->latched = 1;
			ch->read_hi = 0;
			return;
		}
		ch->rw = (v >> 4) & 3;
		ch->mode = (v >> 1) & 7;
		if (ch->mode > 5)
			ch->mode -= 4;
		ch->read_hi = ch->write_hi = 0;
		ch->armed = 0;
		ch->out = ch->mode != 0;
		return;
	}
	pit_ch *ch = &p->pit[a];
	uint16_t val;
	if (ch->rw == 1)
		val = v;
	else if (ch->rw == 2)
		val = (uint16_t)(v << 8);
	else if (!ch->write_hi) {
		ch->wlo = v;
		ch->write_hi = 1;
		if (ch->mode == 0)
			ch->out = 0;
		return;
	} else {
		ch->write_hi = 0;
		val = (uint16_t)(ch->wlo | v << 8);
	}
	ch->reload = ch->count = val;
	ch->armed = 1;
	if (ch->mode == 0)
		ch->out = 0;
}

static uint8_t pit_read(pasogo *p, int a)
{
	if (a == 3)
		return 0xFF;
	pit_ch *ch = &p->pit[a];
	uint16_t v = ch->latched ? ch->latch : ch->count;
	uint8_t r;
	if (ch->rw == 1 || ch->rw == 2) {
		r = ch->rw == 1 ? (uint8_t)v : (uint8_t)(v >> 8);
		ch->latched = 0;
	} else if (!ch->read_hi) {
		r = (uint8_t)v;
		ch->read_hi = 1;
	} else {
		r = (uint8_t)(v >> 8);
		ch->read_hi = 0;
		ch->latched = 0;
	}
	return r;
}

/* n ticks; how many times OUT rose */
static unsigned pit_run(pit_ch *ch, uint32_t n)
{
	if (!ch->armed || !n)
		return 0;
	const uint32_t period = ch->reload ? ch->reload : 0x10000;
	uint32_t left = ch->count ? ch->count : 0x10000;
	if (ch->mode == 2 || ch->mode == 3) {
		if (n < left) {
			ch->count = (uint16_t)(left - n);
			return 0;
		}
		n -= left;
		ch->count = (uint16_t)(period - n % period);
		return 1 + n / period;
	}
	unsigned rises = 0;
	if (n >= left && !ch->out && ch->mode == 0) {
		ch->out = 1;
		rises = 1;
	}
	ch->count = (uint16_t)(ch->count - n);
	return rises;
}

/* TCLK ticks to channel 0's next interrupt (for skipping a HLT), or a large number */
static uint32_t pit_next(const pasogo *p)
{
	const pit_ch *ch = &p->pit[0];
	if (!ch->armed || (ch->mode != 2 && ch->mode != 3 && ch->out))
		return 0x10000;
	return ch->count ? ch->count : 0x10000;
}

/* ---- the RTC ---- */
static void rtc_tick(pasogo *p, int irq)
{
	uint8_t *r = p->rtc;
	if (++r[0] >= 60) {
		r[0] = 0;
		if (++r[1] >= 60) {
			r[1] = 0;
			if (++r[2] >= 24) {
				r[2] = 0;
				uint16_t d = (uint16_t)(((r[4] << 8) | r[3]) + 1);
				r[3] = (uint8_t)d;
				r[4] = (uint8_t)((d >> 8) & 15);
			}
		}
	}
	if (!irq)
		return;
	const uint8_t mode = p->vg[0x79];
	int fire = 0;
	if (mode & 1) {
		p->vg[0x7A] |= 1;
		fire = 1;
	}
	if ((mode & 2) && r[0] == p->vg[0x75] && r[1] == p->vg[0x76] && r[2] == p->vg[0x77] &&
		(r[3] & 31) == p->vg[0x78]) {
		p->vg[0x7A] |= 2;
		fire = 1;
	}
	if (fire)
		pic_raise(p, 2);
}

void pasogo_rtc_advance(pasogo *p, uint64_t s)
{
	/* whole days at once, then the rest second by second */
	uint64_t days = s / 86400;
	uint16_t d = (uint16_t)((((p->rtc[4] << 8) | p->rtc[3]) + days) & 0xFFF);
	p->rtc[3] = (uint8_t)d;
	p->rtc[4] = (uint8_t)(d >> 8);
	for (s %= 86400; s; s--)
		rtc_tick(p, 0);
}

/* ---- time ---- */
/* the buzzer's tone: its first three harmonics, as loud as in a recording of a real console
 * (docs/HARDWARE.md), those below half the sample rate; switched with 1 ms ramps */
static void audio_sample(pasogo *p)
{
	/* GPIO3, programmed as an output (index 32 bits 7-6 = 10), drives the buzzer */
	int on = (p->vg[0x33] & 8) && (p->vg[0x32] & 0xC0) == 0x80;
	if (p->test_beep) {
		p->test_beep--;
		on = 1;
	}
	const float ramp = 1000.0f / AUDIO_HZ;
	if (on)
		p->buzz_level = p->buzz_level + ramp > 1.0f ? 1.0f : p->buzz_level + ramp;
	else
		p->buzz_level = p->buzz_level - ramp < 0.0f ? 0.0f : p->buzz_level - ramp;
	int16_t v = 0;
	if (p->buzz_level > 0.0f) {
		p->buzz_phase += (uint32_t)((uint64_t)p->buzzer_hz * 0x100000000ull / AUDIO_HZ);
		const float ph = (float)p->buzz_phase * (6.2831853f / 4294967296.0f);
		static const float level[3] = { 1.0f, 0.427f, 0.020f };   /* 0, -7.4, -33.9 dB */
		float x = 0.0f;
		for (uint32_t k = 1; k <= 3 && k * p->buzzer_hz < AUDIO_HZ / 2; k++)
			x += level[k - 1] * sinf(ph * (float)k);
		v = (int16_t)(x * p->buzz_level * 6000.0f);
	}
	if (p->audio_n < (int)(sizeof p->audio / sizeof p->audio[0]))
		p->audio[p->audio_n++] = v;
}

/* m master clocks go by */
static void advance(pasogo *p, uint32_t m)
{
	p->master += m;
	uint32_t t = p->tclk_frac + m;
	uint32_t ticks = t / TCLK_DIV;
	p->tclk_frac = t % TCLK_DIV;
	if (ticks) {
		p->time_base = (uint16_t)(p->time_base + ticks);
		if (pit_run(&p->pit[0], ticks))
			pic_raise(p, 0);
		pit_run(&p->pit[1], ticks);
		pit_run(&p->pit[2], ticks);
	}
	p->rtc_frac += m;
	if (p->rtc_frac >= MASTER_HZ) {
		p->rtc_frac -= MASTER_HZ;
		if (!(p->vg[0x79] & 0x20))   /* UPDATE: the clock paused */
			rtc_tick(p, 1);
	}
	/* samples at AUDIO_HZ: MASTER_HZ and AUDIO_HZ both divided by 100 */
	p->audio_frac += m * (uint32_t)(AUDIO_HZ / 100);
	while (p->audio_frac >= MASTER_HZ / 100) {
		p->audio_frac -= MASTER_HZ / 100;
		audio_sample(p);
	}
}

/* ---- memory ---- */
/* the map register covering a 16 KB page (addr >> 14), or -1: B8000-BFFFF (the CGA buffer)
 * and F0000-FFFFF (the BIOS) have none */
static int map_reg(int page16)
{
	if (page16 < 0x20 || page16 >= 0x3C || page16 == 0x2E || page16 == 0x2F)
		return -1;
	return page16 - 0x20;
}

static int map_enabled(const pasogo *p, uint16_t v)
{
	return (p->vg[0x04] & 0x80) && (v & 0x8000);
}

/* PC Card A (the cartridge's SRAM, 8 bits on the low byte lane): the byte at a, or -1 */
static int card_byte(const pasogo *p, uint32_t a)
{
	int r = map_reg((int)(a >> 14));
	if (r < 0 || !map_enabled(p, p->map[r]) || ((p->map[r] >> 12) & 7) != 4 || !p->has_sram)
		return -1;
	uint32_t o = ((p->map[r] & 0xFFFu) << 14) + (a & 0x3FFF);
	if ((o & 1) || (o >> 1) >= sizeof p->sram)
		return -1;
	return (int)(o >> 1);
}

static uint8_t mem_rd(void *bus, uint32_t a)
{
	pasogo *p = bus;
	int k = card_byte(p, a);
	return k < 0 ? 0xFF : p->sram[k];
}

static void mem_wr(void *bus, uint32_t a, uint8_t v)
{
	pasogo *p = bus;
	int k = card_byte(p, a);
	if (k >= 0 && p->sram[k] != v) {
		p->sram[k] = v;
		p->sram_dirty = 1;
	}
}

static uint32_t cga_base(const pasogo *p)
{
	/* the top 32 KB of RAM, or where index 06 puts it */
	return (p->vg[0x06] & 0x80) ? (uint32_t)(p->vg[0x06] & 0x7F) << 15 : 0xF8000;
}

static void map_pages(pasogo *p)
{
	v30 *c = &p->cpu;
	for (int pg = 0; pg < 0x80; pg++)
		c->rd[pg] = c->wr[pg] = p->dram + pg * 0x1000;
	for (int pg = 0x80; pg < 0xF0; pg++) {
		int r = map_reg(pg >> 2);
		const uint8_t *rd = NULL;
		uint8_t *wr = NULL;
		if (r < 0) {
			rd = wr = p->dram + ((cga_base(p) + (uint32_t)(pg - 0xB8) * 0x1000) & 0xFFFFF);
		} else if (map_enabled(p, p->map[r])) {
			uint32_t ofs = ((p->map[r] & 0xFFFu) << 14) + (uint32_t)(pg & 3) * 0x1000;
			switch ((p->map[r] >> 12) & 7) {
			case 1:
				rd = wr = p->dram + (ofs & 0xFFFFF);
				break;
			case 2:
				if (ofs < p->rom_size) {
					rd = p->rom + ofs;
					wr = s_sink;
				}
				break;
			default:                 /* ROM #1, the PC Cards, nothing: per byte */
				break;
			}
		} else if (pg < 0xA0)
			rd = wr = p->dram + pg * 0x1000;   /* unmapped: plain system RAM */
		c->rd[pg] = rd;
		c->wr[pg] = wr;
	}
	for (int pg = 0xF0; pg < 0x100; pg++) {
		c->rd[pg] = p->rom + (pg - 0xF0) * 0x1000;
		c->wr[pg] = s_sink;
	}
}

/* ---- the VG230's indexed registers ---- */
static void set_clock(pasogo *p)
{
	static const uint8_t div[8] = { 2, 3, 4, 6, 8, 8, 8, 8 };
	p->cpu_div = div[p->vg[0x01] >> 5];
}

static uint8_t vg_read(pasogo *p, uint8_t i)
{
	switch (i) {
	case 0x0A: {
		/* RET0-5 on scan line 0: Enter (A), Esc (B), Up, Down, Right, Left; closed = 0 */
		if (!(p->vg[0x09] & 1))
			return 0xFF;
		uint8_t k = 0;
		if (p->keys & KEY_A) k |= 0x01;
		if (p->keys & KEY_B) k |= 0x02;
		if (p->keys & KEY_UP) k |= 0x04;
		if (p->keys & KEY_DOWN) k |= 0x08;
		if (p->keys & KEY_RIGHT) k |= 0x10;
		if (p->keys & KEY_LEFT) k |= 0x20;
		return (uint8_t)~k;
	}
	case 0x0B: return 0xFF;
	case 0x0C: return (uint8_t)(p->vg[0x0C] | 1);
	case 0x30: return (uint8_t)p->time_base;
	case 0x31: return (uint8_t)(p->time_base >> 8);
	case 0x70: case 0x71: case 0x72: case 0x73: case 0x74:
		return p->rtc[i - 0x70];
	case 0xC1: {
		/* the supply: no low battery, no activity; bit 0 until this read */
		uint8_t v = p->pmu_locked;
		p->pmu_locked = 0;
		return v;
	}
	default:
		if (i >= 0x80 && i < 0xC0)
			return p->cmos[i - 0x80];
		return p->vg[i];
	}
}

static void vg_write(pasogo *p, uint8_t i, uint8_t v)
{
	switch (i) {
	case 0x01:
		p->vg[i] = v;
		set_clock(p);
		return;
	case 0x04: case 0x06:
		p->vg[i] = v;
		map_pages(p);
		return;
	case 0x70: p->rtc[0] = v & 0x3F; return;
	case 0x71: p->rtc[1] = v & 0x3F; return;
	case 0x72: p->rtc[2] = v & 0x1F; return;
	case 0x73: p->rtc[3] = v; return;
	case 0x74: p->rtc[4] = v & 15; return;
	case 0x7A:
		/* VALID is written; ALARM and PERIODIC are cleared by writing 1s */
		p->vg[0x7A] = (uint8_t)((v & 0x80) | (p->vg[0x7A] & 3 & ~v));
		return;
	case 0xC0:
		p->vg[i] = (uint8_t)((p->vg[i] & 0xFC) | (v & 3));
		if ((v & 3) == 3) {
			logf_(p, "PMU: %s\n", (v & 0xF8) == 0xF8 ? "OFF" : "SUSPEND");
			p->powered_off = 1;
		}
		return;
	default:
		if (i >= 0x80 && i < 0xC0) {
			p->cmos[i - 0x80] = v;
			return;
		}
		p->vg[i] = v;
		return;
	}
}

/* ---- ports ---- */
static void crtc_write(pasogo *p, uint8_t v)
{
	p->crtc[p->crtc_index] = v;
	if (p->crtc_index == 0x0C)
		p->crtc[0xC0] = v & 0x1F;
	else if (p->crtc_index == 0x0D)
		p->crtc[0xC1] = v;
}

static int quiet_port(uint16_t port)
{
	/* the parallel ports' control registers, written once by the BIOS, nothing behind them */
	return port == 0x172 || port == 0x27A || port == 0x37A || port == 0x3BE;
}

static uint8_t io_rd8(pasogo *p, uint16_t port)
{
	switch (port) {
	case 0x20: case 0x21: return pic_read(p, port & 1);
	case 0x26: return p->vgi;
	case 0x27: return vg_read(p, p->vgi);
	case 0x40: case 0x41: case 0x42: case 0x43: return pit_read(p, port & 3);
	case 0x60: return p->ppia;
	case 0x61: return p->ppib;
	case 0x62:
		/* PPIC: SW1-4 high, TOUT2, *SPKR (the speaker pin is not the buzzer: off) */
		return (uint8_t)(0x1F | (p->pit[2].out ? 0x20 : 0));
	case 0x6C: return (uint8_t)(p->map_index & 0xFC);
	case 0x6E: case 0x6F: {
		int r = map_reg(p->map_index >> 2);
		uint16_t v = r >= 0 ? p->map[r] : 0;
		return (uint8_t)(port & 1 ? v >> 8 : v);
	}
	case 0xA0: return p->nmi_mask;
	case 0x3D0: case 0x3D2: case 0x3D4: case 0x3D6: return p->crtc_index;
	case 0x3D1: case 0x3D3: case 0x3D5: case 0x3D7: return p->crtc[p->crtc_index];
	case 0x3D8: return p->mode_a;
	case 0x3DA: {
		/* simulated retrace: VSYNC in the frame's last 1/16, HSYNC at the start of each line */
		uint64_t into = p->master + MASTER_PER_FRAME - p->frame_master;
		uint8_t s = 0xF4;
		if (into > MASTER_PER_FRAME - MASTER_PER_FRAME / 16)
			s |= 8;
		if ((into % (MASTER_PER_FRAME / 240)) < MASTER_PER_FRAME / 240 / 8)
			s |= 1;
		return s;
	}
	case 0x3DE: return p->mode_b;
	default:
		if (port < 0x10 || (port >= 0x80 && port < 0x90))
			return p->dma[port & 0x1F];
		break;
	}
	p->unknown_hits++;
	logf_(p, "in  %03X ?\n", port);
	return 0xFF;
}

static void io_wr8(pasogo *p, uint16_t port, uint8_t v)
{
	switch (port) {
	case 0x20: case 0x21: pic_write(p, port & 1, v); return;
	case 0x26: p->vgi = v; return;
	case 0x27: vg_write(p, p->vgi, v); return;
	case 0x40: case 0x41: case 0x42: case 0x43: pit_write(p, port & 3, v); return;
	case 0x60: p->ppia = v; return;
	case 0x61: p->ppib = v; return;
	case 0x6C: p->map_index = v; return;
	case 0x6E: case 0x6F: {
		int r = map_reg(p->map_index >> 2);
		if (r < 0) {
			logf_(p, "map register %02X does not exist\n", p->map_index);
			return;
		}
		uint16_t *e = &p->map[r];
		*e = port & 1 ? (uint16_t)((*e & 0xFF) | v << 8) : (uint16_t)((*e & 0xFF00) | v);
		map_pages(p);
		return;
	}
	case 0xA0: p->nmi_mask = v; return;
	case 0x3D0: case 0x3D2: case 0x3D4: case 0x3D6: p->crtc_index = v; return;
	case 0x3D1: case 0x3D3: case 0x3D5: case 0x3D7: crtc_write(p, v); return;
	case 0x3D8: p->mode_a = v; return;
	case 0x3DE: p->mode_b = v; return;
	default:
		if (port < 0x10 || (port >= 0x80 && port < 0x90)) {
			p->dma[port & 0x1F] = v;
			return;
		}
		if (quiet_port(port))
			return;
		break;
	}
	p->unknown_hits++;
	logf_(p, "out %03X = %02X ?\n", port, v);
}

static uint16_t io_in(void *bus, uint16_t port, int word)
{
	pasogo *p = bus;
	uint16_t v = io_rd8(p, port);
	if (word)
		v |= (uint16_t)(io_rd8(p, (uint16_t)(port + 1)) << 8);
	if (p->log_io)
		logf_(p, "IN  %03X -> %0*X (vgi %02X)\n", port, word ? 4 : 2, v, p->vgi);
	return v;
}

static void io_out(void *bus, uint16_t port, uint16_t v, int word)
{
	pasogo *p = bus;
	if (p->log_io)
		logf_(p, "OUT %03X <- %0*X (vgi %02X)\n", port, word ? 4 : 2, v, p->vgi);
	io_wr8(p, port, (uint8_t)v);
	if (word)
		io_wr8(p, (uint16_t)(port + 1), (uint8_t)(v >> 8));
}

static void bad_op(void *bus, v30 *c, uint8_t op, uint8_t op2)
{
	pasogo *p = bus;
	p->unknown_hits++;
	logf_(p, "undefined opcode %02X %02X\n", op, op2);
}

/* ---- the machine ---- */
/* the cartridges known to go without the SRAM (the others, an unknown one too: with it).
 * KS-1009 (Denshi Goban) keeps its game records in it and stops at "the records are broken"
 * without it; KS-1010 probably has none and does not look for it (docs/HARDWARE.md) */
static int cart_has_sram(uint32_t crc)
{
	switch (crc) {
	case 0x2D78A2B8u:          /* KS-1002 Tanoshii Tsumego 1 */
	case 0x4796155Bu:          /* KS-1003 Tanoshii Tsumego 2 */
	case 0x32F9C38Au:          /* KS-1004 Igo Meikyokushuu 1 */
		return 0;
	default:
		return 1;
	}
}

const char *pasogo_load(pasogo *p, const uint8_t *rom, uint32_t size)
{
	if (size < 0x10000)
		return "too small for a PasoGo cartridge (its first 64 KB are the BIOS)";
	if (size > 0x2000000)
		return "too big for a PasoGo cartridge";
	uint32_t n = 0x10000;
	while (n < size)
		n <<= 1;
	uint8_t *r = malloc(n);
	if (!r)
		return "out of memory";
	memset(r, 0xFF, n);
	memcpy(r, rom, size);
	free(p->rom);
	p->rom = r;
	p->rom_size = n;
	p->rom_crc = crc32_update(0, rom, size);
	p->has_sram = cart_has_sram(p->rom_crc);
	if (!p->buzzer_hz)
		p->buzzer_hz = BUZZER_HZ;
	memset(p->sram, 0, sizeof p->sram);
	p->sram_dirty = 0;
	return 0;
}

void pasogo_reset(pasogo *p)
{
	memset(p->dram, 0, sizeof p->dram);
	memset(&p->pic, 0, sizeof p->pic);
	memset(p->pit, 0, sizeof p->pit);
	/* the RTC's registers (70-7A) live on its battery; the rest come up as the defaults */
	uint8_t keep[11];
	memcpy(keep, p->vg + 0x70, sizeof keep);
	memset(p->vg, 0, sizeof p->vg);
	memcpy(p->vg + 0x70, keep, sizeof keep);
	p->vg[0x01] = 0x42;           /* CPUOSC / 4, SYSCLK = CPUCLK / 2 */
	p->vg[0x02] = 0xD4;
	p->vg[0x03] = 0xEE;
	p->vg[0x0A] = 0xFF;
	p->vg[0x38] = 0x28;
	p->vg[0xC3] = 0x84;
	p->vg[0xC4] = 0x7E;
	p->vg[0xC6] = 0xFE;
	p->vg[0xC7] = 0xFF;
	p->vg[0xC8] = 0x0C;
	p->vg[0xCA] = 0xFF;
	p->vg[0xCC] = p->vg[0xCD] = p->vg[0xCF] = 0x0A;
	p->pmu_locked = 1;
	set_clock(p);
	memset(p->map, 0, sizeof p->map);
	memset(p->dma, 0, sizeof p->dma);
	memset(p->crtc, 0, sizeof p->crtc);
	p->vgi = p->map_index = p->crtc_index = 0;
	p->mode_a = p->mode_b = 0;
	p->ppia = p->ppib = 0;
	p->nmi_mask = 0;
	p->tclk_frac = 0;
	p->time_base = 0;
	p->audio_n = 0;
	p->powered_off = 0;
	p->frame = 0;
	p->master = 0;
	p->frame_master = MASTER_PER_FRAME;
	v30 *c = &p->cpu;
	v30_reset(c);
	c->bus = p;
	c->mrd = mem_rd;
	c->mwr = mem_wr;
	c->in = io_in;
	c->out = io_out;
	c->bad = bad_op;
	map_pages(p);
}

void pasogo_frame(pasogo *p)
{
	v30 *c = &p->cpu;
	p->audio_n = 0;
	while (p->master < p->frame_master) {
		if (p->powered_off) {
			advance(p, (uint32_t)(p->frame_master - p->master));
			break;
		}
		if (c->no_irq)
			c->no_irq = 0;
		else if (c->f & F_IF) {
			int n = pic_pending(p);
			if (n >= 0) {
				uint64_t b = c->cyc;
				v30_interrupt(c, pic_ack(p, n));
				advance(p, (uint32_t)(c->cyc - b) * p->cpu_div);
			}
		}
		if (c->halted) {
			/* on to channel 0's interrupt, the RTC's second or the end of the frame */
			uint64_t m = (uint64_t)pit_next(p) * TCLK_DIV - p->tclk_frac;
			uint64_t to_sec = MASTER_HZ - p->rtc_frac;
			if (m > to_sec)
				m = to_sec;
			if (m > p->frame_master - p->master)
				m = p->frame_master - p->master;
			if (m > 4096)
				m = 4096;          /* the buzzer and the timer stay fine-grained */
			advance(p, m ? (uint32_t)m : 1);
			continue;
		}
		if (p->trace)
			p->trace(p);
		uint64_t b = c->cyc;
		v30_step(c);
		advance(p, (uint32_t)(c->cyc - b) * p->cpu_div);
	}
	p->frame_master += MASTER_PER_FRAME;
	p->frame++;
	pasogo_render(p);
}

/* the panel: 320x240, a window on the CGA buffer at the Window Start address (in the AT&T
 * 640x400 mode the PasoGo uses: four banks of 8 KB, 80 bytes a line) */
void pasogo_render(pasogo *p)
{
	static const uint32_t ink = 0x283C78, paper = 0xB4BEAA;
	const uint8_t *buf = p->dram + cga_base(p);
	const int lcd_off = (p->vg[0x07] & 0x80) || p->powered_off;
	const int graph = p->mode_a & 2, hires = p->mode_a & 0x10;
	const int banks = (p->mode_b & 1) ? 4 : 2;
	const int reverse = p->crtc[0xC2] & 1;
	const uint32_t start = (uint32_t)((p->crtc[0xC0] << 8) | p->crtc[0xC1]) * 2;
	for (int y = 0; y < SCREEN_H; y++) {
		uint32_t *out = p->pixels + y * SCREEN_W;
		if (lcd_off || !graph) {
			/* no cartridge known shows text mode: blank, as with the LCD off */
			for (int x = 0; x < SCREEN_W; x++)
				out[x] = paper;
			continue;
		}
		uint32_t line = (uint32_t)(y % banks) * 0x2000 + (uint32_t)(y / banks) * 80 + start;
		for (int x = 0; x < SCREEN_W; x++) {
			int on;
			if (hires) {
				uint8_t b = buf[(line + (uint32_t)x / 8) & 0x7FFF];
				on = (b >> (7 - (x & 7))) & 1;
			} else {
				/* 320x200 four-colour: two bits a pixel, shown as on from level 2 */
				uint8_t b = buf[(line + (uint32_t)x / 4) & 0x7FFF];
				on = ((b >> (6 - 2 * (x & 3))) & 3) >= 2;
			}
			out[x] = (on ^ reverse) ? ink : paper;
		}
	}
}
