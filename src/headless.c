/* pasogo-emu - the headless runner: frames, pictures, logs, traces
 *
 *   pasogo-cli CART.ic4|CART.zip [--frames N] [--png OUT.png] [--log FILE] [--io]
 *              [--trace FILE] [--trace-from FRAME] [--trace-max N] [--ram FILE]
 *              [--keys FRAME:MASK ...] [--shots EVERY PREFIX] [--sram on|off]
 *              [--wav FILE] [--computer white|black|both] [--kyu 6-15]
 *
 * --keys: from that frame on, the buttons held (pasogo.h's KEY_ bits: 1 up, 2 down, 4 left,
 * 8 right, 16 A, 32 B); --shots: a PNG every EVERY frames, as PREFIX_FRAME.png */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "goban.h"
#include "pasogo.h"
#include "png.h"
#include "zip.h"

static pasogo s_p;

static uint8_t *read_file(const char *path, size_t *size)
{
	FILE *f = fopen(path, "rb");
	if (!f)
		return NULL;
	fseek(f, 0, SEEK_END);
	long n = ftell(f);
	fseek(f, 0, SEEK_SET);
	uint8_t *d = n > 0 ? malloc((size_t)n) : NULL;
	if (d && fread(d, 1, (size_t)n, f) != (size_t)n) {
		free(d);
		d = NULL;
	}
	fclose(f);
	*size = (size_t)n;
	return d;
}

/* the cartridge from a file, or the first entry of a zip */
static uint8_t *load_cart(const char *path, size_t *size)
{
	uint8_t *d = read_file(path, size);
	if (!d)
		return NULL;
	zip_entry e[8];
	int n = zip_list(d, *size, e, 8);
	if (n > 0) {
		uint8_t *x = zip_extract(d, *size, &e[0]);
		*size = e[0].size;
		free(d);
		return x;
	}
	return d;
}

static void trace_line(FILE *f, pasogo *p)
{
	v30 *c = &p->cpu;
	uint32_t a = v30_lin(c->sr[CS], c->ip);
	fprintf(f, "%04X:%04X ", c->sr[CS], c->ip);
	for (int k = 0; k < 6; k++)
		fprintf(f, "%02X", v30_peek(c, a + k));
	fprintf(f, " AX=%04X BX=%04X CX=%04X DX=%04X SI=%04X DI=%04X BP=%04X SP=%04X DS=%04X ES=%04X SS=%04X F=%04X\n",
		c->r.w[AX], c->r.w[BX], c->r.w[CX], c->r.w[DX], c->r.w[SI], c->r.w[DI], c->r.w[BP],
		c->r.w[SP], c->sr[DS], c->sr[ES], c->sr[SS], c->f);
}

static FILE *s_tf;
static long s_traced, s_trace_max;

static void trace_hook(pasogo *p)
{
	if (s_traced++ < s_trace_max)
		trace_line(s_tf, p);
}

int main(int argc, char **argv)
{
	const char *cart = NULL, *png = NULL, *logp = NULL, *tracep = NULL, *ramp = NULL;
	long frames = 60, trace_from = 0, trace_max = 2000000, shots = 0;
	const char *shotp = NULL;
	int sram = -1;
	const char *wavp = NULL;
	int io = 0, computer = 0, kyu = KYU_BEST;
	long key_at[64], key_mask[64];
	int nkeys = 0;
	for (int k = 1; k < argc; k++) {
		const char *a = argv[k];
		if (!strcmp(a, "--frames") && k + 1 < argc) frames = atol(argv[++k]);
		else if (!strcmp(a, "--png") && k + 1 < argc) png = argv[++k];
		else if (!strcmp(a, "--log") && k + 1 < argc) logp = argv[++k];
		else if (!strcmp(a, "--io")) io = 1;
		else if (!strcmp(a, "--trace") && k + 1 < argc) tracep = argv[++k];
		else if (!strcmp(a, "--trace-from") && k + 1 < argc) trace_from = atol(argv[++k]);
		else if (!strcmp(a, "--trace-max") && k + 1 < argc) trace_max = atol(argv[++k]);
		else if (!strcmp(a, "--ram") && k + 1 < argc) ramp = argv[++k];
		else if (!strcmp(a, "--wav") && k + 1 < argc) wavp = argv[++k];
		else if (!strcmp(a, "--sram") && k + 1 < argc) sram = !strcmp(argv[++k], "on");
		else if (!strcmp(a, "--computer") && k + 1 < argc) {
			a = argv[++k];
			computer = !strcmp(a, "white") ? 1 : !strcmp(a, "black") ? 2 : !strcmp(a, "both") ? 3 : 0;
		}
		else if (!strcmp(a, "--kyu") && k + 1 < argc) kyu = atoi(argv[++k]);
		else if (!strcmp(a, "--shots") && k + 2 < argc) {
			shots = atol(argv[++k]);
			shotp = argv[++k];
		}
		else if (!strcmp(a, "--keys") && k + 1 < argc && nkeys < 64) {
			char *s = argv[++k];
			key_at[nkeys] = strtol(s, &s, 10);
			key_mask[nkeys] = *s == ':' ? strtol(s + 1, NULL, 0) : 0;
			nkeys++;
		} else if (a[0] != '-') cart = a;
		else {
			fprintf(stderr, "unknown option %s\n", a);
			return 2;
		}
	}
	if (!cart) {
		fprintf(stderr, "usage: pasogo-cli CART [--frames N] [--png OUT] [--log FILE] [--io] [--trace FILE]\n");
		return 2;
	}
	size_t size;
	uint8_t *rom = load_cart(cart, &size);
	if (!rom) {
		fprintf(stderr, "cannot read %s\n", cart);
		return 1;
	}
	const char *err = pasogo_load(&s_p, rom, (uint32_t)size);
	if (err) {
		fprintf(stderr, "%s: %s\n", cart, err);
		return 1;
	}
	if (sram >= 0)
		s_p.has_sram = sram;
	if (computer && !goban_computer(&s_p, computer & 1, computer & 2, kyu))
		fprintf(stderr, "--computer: only for Denshi Goban (KS-1009)\n");
	s_p.log = logp ? fopen(logp, "w") : stderr;
	s_p.log_io = io;
	pasogo_reset(&s_p);
	FILE *tf = tracep ? fopen(tracep, "w") : NULL;
	s_tf = tf;
	s_trace_max = trace_max;

	long beep_frames = 0;
	FILE *wav = wavp ? fopen(wavp, "wb") : NULL;
	uint32_t wav_n = 0;
	if (wav)
		fwrite((uint8_t[44]){ 0 }, 1, 44, wav);   /* the header, written at the end */
	for (long f = 0; f < frames; f++) {
		for (int k = 0; k < nkeys; k++)
			if (key_at[k] == f)
				s_p.keys = (int)key_mask[k];
		s_p.trace = tf && f >= trace_from && s_traced < trace_max ? trace_hook : NULL;
		pasogo_frame(&s_p);
		if (wav) {
			fwrite(s_p.audio, 2, (size_t)s_p.audio_n, wav);
			wav_n += (uint32_t)s_p.audio_n;
		}
		for (int k = 0; k < s_p.audio_n; k++)
			if (s_p.audio[k]) {
				beep_frames++;
				break;
			}
		if (shots && f % shots == shots - 1) {
			char path[1100];
			snprintf(path, sizeof path, "%s_%06ld.png", shotp, f + 1);
			png_write(path, s_p.pixels, SCREEN_W, SCREEN_W, SCREEN_H);
		}
	}
	v30 *c = &s_p.cpu;
	printf("%ld frames, %llu CPU cycles; at %04X:%04X%s; %u unknown accesses; buzzer in %ld frames;"
		" SRAM %s\n", frames, (unsigned long long)c->cyc, c->sr[CS], c->ip, c->halted ? " (halted)" : "",
		s_p.unknown_hits, beep_frames, !s_p.has_sram ? "none" : s_p.sram_dirty ? "written" : "untouched");
	if (png)
		png_write(png, s_p.pixels, SCREEN_W, SCREEN_W, SCREEN_H);
	if (ramp) {
		FILE *f = fopen(ramp, "wb");
		if (f) {
			fwrite(s_p.dram, 1, sizeof s_p.dram, f);
			fclose(f);
		}
	}
	if (tf)
		fclose(tf);
	if (wav) {
		/* RIFF, mono, 16 bits, AUDIO_HZ */
		uint32_t h[11] = { 0x46464952u, 36 + wav_n * 2, 0x45564157u, 0x20746D66u, 16, 0x00010001u,
			AUDIO_HZ, AUDIO_HZ * 2, 0x00100002u, 0x61746164u, wav_n * 2 };
		fseek(wav, 0, SEEK_SET);
		fwrite(h, 4, 11, wav);
		fclose(wav);
	}
	return 0;
}
