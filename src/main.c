/* pasogo-emu - the window: the picture, the buzzer, the buttons from the keyboard or a game
 * controller, the cartridge's SRAM and the console's clock kept in files
 *
 *   pasogo-emu [CART.ic4 | CARTS.zip] [--scale N] [--buzzer HZ]   or drop one on the window;
 *   --version
 *   --computer white|black|both [--kyu 6-15]: Denshi Goban's own computer player, turned on
 *
 * A zip may hold several cartridges: PageUp / PageDown go through them. The SRAM (on the
 * cartridges that have it) is kept as NAME.sav beside the cartridge (beside the zip for one in
 * a zip); the clock and its CMOS RAM, which live on the console's battery, as pasogo.rtc beside
 * the program (elsewhere than on Windows, in ~/.local/share/pasogo-emu/ if that folder cannot be
 * written to), moved on by the time the program was not running.
 *
 * Keys: arrows = the pad; Z or Enter = A (confirm); X, Backspace or Esc = B (cancel);
 * F2 reset (power off and on), P pause, F11 full screen, F12 a screenshot (PNG);
 * F3 Denshi Goban's computer player: White, Black, both, nobody (it starts again);
 * F5 / F6 the buzzer to the next note down / up (A = 440 Hz; its own pitch is a stop too), F7 a beep to hear it. */
#include <stdio.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#ifndef _WIN32
#include <unistd.h>
#endif

#include <SDL2/SDL.h>

#include "goban.h"
#include "pasogo.h"
#include "png.h"
#include "zip.h"

static pasogo s_p;
static int s_loaded;
static char s_rom_path[1024], s_save_path[1100], s_rtc_path[1100];
static SDL_Window *s_win;
static SDL_Renderer *s_ren;
static SDL_Texture *s_tex;
static SDL_AudioDeviceID s_adev;
static SDL_GameController *s_pad;
static int s_computer;                /* Denshi Goban: bit 0 White, bit 1 Black */
static int s_kyu = KYU_BEST;
static uint32_t s_paper[SCREEN_W * SCREEN_H];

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

/* ---- the SRAM ---- */
static void sram_save(void)
{
	if (!s_loaded || !s_p.has_sram || !s_p.sram_dirty)
		return;
	FILE *f = fopen(s_save_path, "wb");
	if (!f)
		return;
	fwrite(s_p.sram, 1, sizeof s_p.sram, f);
	fclose(f);
	s_p.sram_dirty = 0;
}

/* ---- the console's clock: "PSGRTC1\0", the time saved, 70-7A, the CMOS RAM ---- */
static void rtc_save(void)
{
	FILE *f = fopen(s_rtc_path, "wb");
	if (!f)
		return;
	uint64_t now = (uint64_t)time(NULL);
	fwrite("PSGRTC1", 1, 8, f);
	fwrite(&now, 1, 8, f);
	fwrite(s_p.rtc, 1, 5, f);
	fwrite(s_p.vg + 0x75, 1, 6, f);
	fwrite(s_p.cmos, 1, sizeof s_p.cmos, f);
	fclose(f);
}

static void rtc_load(void)
{
	size_t n;
	uint8_t *d = read_file(s_rtc_path, &n);
	if (d && n == 8 + 8 + 5 + 6 + 64 && !memcmp(d, "PSGRTC1", 8)) {
		uint64_t then;
		memcpy(&then, d + 8, 8);
		memcpy(s_p.rtc, d + 16, 5);
		memcpy(s_p.vg + 0x75, d + 21, 6);
		memcpy(s_p.cmos, d + 27, 64);
		uint64_t now = (uint64_t)time(NULL);
		if (now > then)
			pasogo_rtc_advance(&s_p, now - then);
	}
	free(d);
}

/* ---- cartridges ---- */
static uint8_t *s_zip;
static size_t s_zip_size;
static zip_entry s_ze[256];
static int s_zn, s_zi;
static char s_zip_path[1024];

static const char *base_name(const char *path)
{
	const char *a = strrchr(path, '/'), *b = strrchr(path, '\\');
	if (!a || (b && b > a))
		a = b;
	return a ? a + 1 : path;
}

/* the stops of F5 and F6: the equal-tempered notes at A4 = 440 Hz, to the nearest Hz, and the
 * buzzer's own pitch among them. Each is worked out from scratch, so that no error adds up */
#define NOTE_LOW  56            /* G#3, 208 Hz (MIDI's numbers) */
#define NOTE_HIGH 126           /* F#9, 11840 Hz */

static uint32_t note_hz(int note)
{
	return (uint32_t)(440.0 * pow(2.0, (note - 69) / 12.0) + 0.5);
}

/* the stop next to hz, up (dir > 0) or down; hz itself if there is none */
static uint32_t buzzer_step(uint32_t hz, int dir)
{
	uint32_t best = hz;
	for (int n = NOTE_LOW; n <= NOTE_HIGH + 1; n++) {
		const uint32_t f = n <= NOTE_HIGH ? note_hz(n) : BUZZER_HZ;
		if (dir > 0 ? f > hz && (best == hz || f < best) : f < hz && (best == hz || f > best))
			best = f;
	}
	return best;
}

/* ", A7" if hz is a note's, else "" */
static const char *note_name(uint32_t hz)
{
	static const char *const names[12] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
	static char s[8];
	s[0] = 0;
	for (int n = NOTE_LOW; n <= NOTE_HIGH; n++)
		if (note_hz(n) == hz)
			snprintf(s, sizeof s, ", %s%d", names[n % 12], n / 12 - 1);
	return s;
}

static void set_title(const char *extra)
{
	char t[1600], x[500], y[400];
	if (s_loaded && s_computer && goban_is(&s_p)) {
		static const char *const who[4] = { "", "White", "Black", "both" };
		snprintf(y, sizeof y, " [the computer plays %s, %d kyu]%s", who[s_computer], s_kyu, extra);
		extra = y;
	}
	if (s_p.buzzer_hz != BUZZER_HZ) {
		snprintf(x, sizeof x, "%s [buzzer %u Hz%s]", extra, (unsigned)s_p.buzzer_hz,
			note_name(s_p.buzzer_hz));
		extra = x;
	}
	if (!s_loaded)
		snprintf(t, sizeof t, "pasogo-emu - drop a PasoGo cartridge (or a zip of them) here");
	else if (s_zn > 1)
		snprintf(t, sizeof t, "pasogo-emu - [%d/%d] %s%s (PageUp/PageDown: the others)", s_zi + 1, s_zn,
			base_name(s_rom_path), extra);
	else
		snprintf(t, sizeof t, "pasogo-emu - %s%s", base_name(s_rom_path), extra);
	SDL_SetWindowTitle(s_win, t);
}

/* a cartridge's bytes; name: its file's name (a zip entry's, or the file's), dir_of: the file
 * the SRAM goes beside (NAME.sav in the same folder) */
static int load_data(const uint8_t *data, size_t size, const char *name, const char *dir_of)
{
	sram_save();
	const char *err = pasogo_load(&s_p, data, (uint32_t)size);
	if (err) {
		char m[600];
		snprintf(m, sizeof m, "%s: %s", base_name(name), err);
		SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "pasogo-emu", m, s_win);
		s_loaded = 0;
		return 0;
	}
	snprintf(s_rom_path, sizeof s_rom_path, "%s", name);
	size_t dl = (size_t)(base_name(dir_of) - dir_of);
	snprintf(s_save_path, sizeof s_save_path, "%.*s%s", (int)dl, dir_of, base_name(name));
	char *dot = strrchr(s_save_path, '.');
	if (dot && dot > s_save_path + dl)
		*dot = 0;
	strcat(s_save_path, ".sav");
	if (s_p.has_sram) {
		FILE *f = fopen(s_save_path, "rb");
		if (f) {
			if (fread(s_p.sram, 1, sizeof s_p.sram, f) != sizeof s_p.sram)
				memset(s_p.sram, 0, sizeof s_p.sram);
			fclose(f);
		}
	}
	goban_computer(&s_p, s_computer & 1, s_computer & 2, s_kyu);
	pasogo_reset(&s_p);
	s_loaded = 1;
	set_title("");
	return 1;
}

static int load_zip_entry(int i)
{
	uint8_t *d = zip_extract(s_zip, s_zip_size, &s_ze[i]);
	if (!d) {
		SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "pasogo-emu", "Cannot read it from the zip.", s_win);
		return 0;
	}
	s_zi = i;
	int ok = load_data(d, s_ze[i].size, s_ze[i].name, s_zip_path);
	free(d);
	return ok;
}

/* a zip's entries that can be cartridges: 64 KB to 32 MB, a power of two in size */
static int is_cart_entry(const zip_entry *e)
{
	return e->size >= 0x10000 && e->size <= 0x2000000 && !(e->size & (e->size - 1));
}

static int load(const char *path)
{
	size_t size;
	uint8_t *data = read_file(path, &size);
	if (!data) {
		SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "pasogo-emu", "Cannot read the file.", s_win);
		return 0;
	}
	if (size >= 4 && !memcmp(data, "PK\3\4", 4)) {
		static zip_entry all[256];
		int n = zip_list(data, size, all, 256), k = 0;
		for (int i = 0; i < n; i++)
			if (is_cart_entry(&all[i]))
				s_ze[k++] = all[i];
		if (k == 0) {
			SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "pasogo-emu", "No cartridge in this zip.", s_win);
			free(data);
			return 0;
		}
		free(s_zip);
		s_zip = data;
		s_zip_size = size;
		s_zn = k;
		snprintf(s_zip_path, sizeof s_zip_path, "%s", path);
		return load_zip_entry(0);
	}
	int ok = load_data(data, size, path, path);
	free(data);
	if (ok) {
		free(s_zip);
		s_zip = NULL;
		s_zn = 0;
	}
	return ok;
}

/* ---- input, output ---- */
static int buttons(void)
{
	const uint8_t *k = SDL_GetKeyboardState(NULL);
	int b = 0;
	if (k[SDL_SCANCODE_UP]) b |= KEY_UP;
	if (k[SDL_SCANCODE_DOWN]) b |= KEY_DOWN;
	if (k[SDL_SCANCODE_LEFT]) b |= KEY_LEFT;
	if (k[SDL_SCANCODE_RIGHT]) b |= KEY_RIGHT;
	if (k[SDL_SCANCODE_Z] || k[SDL_SCANCODE_RETURN] || k[SDL_SCANCODE_KP_ENTER]) b |= KEY_A;
	if (k[SDL_SCANCODE_X] || k[SDL_SCANCODE_BACKSPACE] || k[SDL_SCANCODE_ESCAPE]) b |= KEY_B;
	if (s_pad) {
		SDL_GameController *p = s_pad;
		const int dz = 16000;
		if (SDL_GameControllerGetButton(p, SDL_CONTROLLER_BUTTON_DPAD_UP) ||
			SDL_GameControllerGetAxis(p, SDL_CONTROLLER_AXIS_LEFTY) < -dz) b |= KEY_UP;
		if (SDL_GameControllerGetButton(p, SDL_CONTROLLER_BUTTON_DPAD_DOWN) ||
			SDL_GameControllerGetAxis(p, SDL_CONTROLLER_AXIS_LEFTY) > dz) b |= KEY_DOWN;
		if (SDL_GameControllerGetButton(p, SDL_CONTROLLER_BUTTON_DPAD_LEFT) ||
			SDL_GameControllerGetAxis(p, SDL_CONTROLLER_AXIS_LEFTX) < -dz) b |= KEY_LEFT;
		if (SDL_GameControllerGetButton(p, SDL_CONTROLLER_BUTTON_DPAD_RIGHT) ||
			SDL_GameControllerGetAxis(p, SDL_CONTROLLER_AXIS_LEFTX) > dz) b |= KEY_RIGHT;
		if (SDL_GameControllerGetButton(p, SDL_CONTROLLER_BUTTON_A)) b |= KEY_A;
		if (SDL_GameControllerGetButton(p, SDL_CONTROLLER_BUTTON_B)) b |= KEY_B;
	}
	return b;
}

static void screenshot(void)
{
	char path[1200];
	snprintf(path, sizeof path, "%s", s_save_path);
	char *dot = strrchr(path, '.');
	if (dot)
		*dot = 0;
	char tail[48];
	snprintf(tail, sizeof tail, "_%06llu.png", (unsigned long long)s_p.frame);
	strcat(path, tail);
	if (png_write(path, s_p.pixels, SCREEN_W, SCREEN_W, SCREEN_H))
		printf("screenshot: %s\n", path);
}

int main(int argc, char **argv)
{
	const char *rom = NULL;
	int scale = 3;
	for (int i = 1; i < argc; i++) {
		if (!strcmp(argv[i], "--version")) {
			printf("pasogo-emu %s\n", PSG_VERSION);
			return 0;
		}
		if (!strcmp(argv[i], "--scale") && i + 1 < argc)
			scale = atoi(argv[++i]);
		else if (!strcmp(argv[i], "--buzzer") && i + 1 < argc)
			s_p.buzzer_hz = (uint32_t)atoi(argv[++i]);
		else if (!strcmp(argv[i], "--computer") && i + 1 < argc) {
			const char *w = argv[++i];
			s_computer = !strcmp(w, "white") ? 1 : !strcmp(w, "black") ? 2 : !strcmp(w, "both") ? 3 : 0;
		} else if (!strcmp(argv[i], "--kyu") && i + 1 < argc) {
			s_kyu = atoi(argv[++i]);
			s_kyu = s_kyu < KYU_BEST ? KYU_BEST : s_kyu > KYU_WORST ? KYU_WORST : s_kyu;
		}
		else
			rom = argv[i];
	}
	if (scale < 1)
		scale = 1;
	SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "0");
	if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO | SDL_INIT_GAMECONTROLLER) != 0) {
		fprintf(stderr, "SDL: %s\n", SDL_GetError());
		return 1;
	}
	char *base = SDL_GetBasePath();
#ifndef _WIN32
	if (!base || access(base, W_OK) != 0) {      /* installed system-wide, say */
		SDL_free(base);
		base = SDL_GetPrefPath(NULL, "pasogo-emu");
	}
#endif
	snprintf(s_rtc_path, sizeof s_rtc_path, "%spasogo.rtc", base ? base : "");
	SDL_free(base);
	rtc_load();

	s_win = SDL_CreateWindow("pasogo-emu", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
		SCREEN_W * scale, SCREEN_H * scale, SDL_WINDOW_RESIZABLE);
	s_ren = SDL_CreateRenderer(s_win, -1, 0);    /* accelerated if it can be, else software */
	SDL_RenderSetLogicalSize(s_ren, SCREEN_W, SCREEN_H);
	SDL_RenderSetIntegerScale(s_ren, SDL_TRUE);
	s_tex = SDL_CreateTexture(s_ren, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING, SCREEN_W, SCREEN_H);
	SDL_AudioSpec want = { 0 }, have;
	want.freq = AUDIO_HZ;
	want.format = AUDIO_S16SYS;
	want.channels = 1;
	want.samples = 512;
	s_adev = SDL_OpenAudioDevice(NULL, 0, &want, &have, 0);
	if (s_adev)
		SDL_PauseAudioDevice(s_adev, 0);
	for (int i = 0; i < SCREEN_W * SCREEN_H; i++)
		s_paper[i] = 0xB4BEAA;
	set_title("");
	if (rom)
		load(rom);

	int paused = 0, run = 1;
	const uint64_t freq = SDL_GetPerformanceFrequency();
	uint64_t next = SDL_GetPerformanceCounter();
	uint32_t last_save = SDL_GetTicks();
	while (run) {
		SDL_Event e;
		while (SDL_PollEvent(&e)) {
			switch (e.type) {
			case SDL_QUIT: run = 0; break;
			case SDL_DROPFILE:
				load(e.drop.file);
				SDL_free(e.drop.file);
				break;
			case SDL_CONTROLLERDEVICEADDED:
				if (!s_pad)
					s_pad = SDL_GameControllerOpen(e.cdevice.which);
				break;
			case SDL_CONTROLLERDEVICEREMOVED:
				if (s_pad && e.cdevice.which == SDL_JoystickInstanceID(SDL_GameControllerGetJoystick(s_pad))) {
					SDL_GameControllerClose(s_pad);
					s_pad = NULL;
				}
				break;
			case SDL_KEYDOWN:
				if (e.key.repeat)
					break;
				switch (e.key.keysym.sym) {
				case SDLK_F2:
					if (s_loaded) {
						sram_save();
						pasogo_reset(&s_p);
					}
					break;
				case SDLK_F3:
					if (s_loaded && goban_is(&s_p)) {
						sram_save();
						s_computer = (s_computer + 1) & 3;
						goban_computer(&s_p, s_computer & 1, s_computer & 2, s_kyu);
						pasogo_reset(&s_p);
						set_title(paused ? " (paused)" : "");
					}
					break;
				case SDLK_F5:
				case SDLK_F6:
					s_p.buzzer_hz = buzzer_step(s_p.buzzer_hz ? s_p.buzzer_hz : BUZZER_HZ,
						e.key.keysym.sym == SDLK_F6 ? 1 : -1);
					s_p.test_beep = AUDIO_HZ * 7 / 100;
					printf("buzzer: %u Hz%s\n", (unsigned)s_p.buzzer_hz, note_name(s_p.buzzer_hz));
					set_title(paused ? " (paused)" : "");
					break;
				case SDLK_F7:
					s_p.test_beep = AUDIO_HZ * 7 / 100;   /* the BIOS's start-up beep: 70 ms */
					break;
				case SDLK_p:
					paused = !paused;
					set_title(paused ? " (paused)" : "");
					break;
				case SDLK_F11: {
					uint32_t fs = SDL_GetWindowFlags(s_win) & SDL_WINDOW_FULLSCREEN_DESKTOP;
					SDL_SetWindowFullscreen(s_win, fs ? 0 : SDL_WINDOW_FULLSCREEN_DESKTOP);
					break;
				}
				case SDLK_PAGEUP:
				case SDLK_PAGEDOWN:
					if (s_zn > 1)
						load_zip_entry((s_zi + (e.key.keysym.sym == SDLK_PAGEDOWN ? 1 : s_zn - 1)) % s_zn);
					break;
				case SDLK_F12:
					if (s_loaded)
						screenshot();
					break;
				}
				break;
			}
		}
		const uint32_t *px = s_paper;
		if (s_loaded && !paused) {
			s_p.keys = buttons();
			pasogo_frame(&s_p);
			/* keep about 4 frames queued; drop rather than drift */
			if (s_adev && s_p.audio_n > 0 &&
				SDL_GetQueuedAudioSize(s_adev) < (uint32_t)(AUDIO_HZ / 70 * 4 * 2))
				SDL_QueueAudio(s_adev, s_p.audio, (uint32_t)s_p.audio_n * 2);
		}
		if (s_loaded)
			px = s_p.pixels;
		SDL_UpdateTexture(s_tex, NULL, px, SCREEN_W * 4);
		SDL_SetRenderDrawColor(s_ren, 0x20, 0x20, 0x20, 255);
		SDL_RenderClear(s_ren);
		SDL_RenderCopy(s_ren, s_tex, NULL, NULL);
		SDL_RenderPresent(s_ren);
		if (SDL_GetTicks() - last_save > 5000) {
			last_save = SDL_GetTicks();
			sram_save();
			rtc_save();
		}
		next += (uint64_t)(freq / FRAME_HZ);
		uint64_t now = SDL_GetPerformanceCounter();
		if (next > now)
			SDL_Delay((uint32_t)((next - now) * 1000 / freq));
		else if (now - next > freq / 4)
			next = now;          /* far behind: start again from now */
	}
	sram_save();
	rtc_save();
	SDL_Quit();
	return 0;
}
