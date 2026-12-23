/* pasogo-emu - Denshi Goban's computer player (see goban.h)
 *
 * When a game starts or goes on, GO.EXE copies its record into the variables it plays with, among them
 * whether White and Black are the computer (0 in the record, always) and the strength in kyu (6). Each is
 * MOV AX,ES:[field]: MOV AX,value; NOP takes its place. */
#include <string.h>

#include "goban.h"

#define GOBAN_CRC  0xB6A3F97Cu
#define GO_EXE     0x25800u            /* the file in the ROM */

static const struct { uint32_t at; uint8_t was[4]; } k_load[3] = {
	{ GO_EXE + 0x18006, { 0x26, 0xA1, 0xF8, 0x29 } },     /* White is the computer */
	{ GO_EXE + 0x18016, { 0x26, 0xA1, 0xFC, 0x29 } },     /* Black is the computer */
	{ GO_EXE + 0x18036, { 0x26, 0xA1, 0x0E, 0x2A } },     /* the strength */
};

int goban_is(const pasogo *p)
{
	return p->rom && p->rom_crc == GOBAN_CRC;
}

int goban_computer(pasogo *p, int white, int black, int kyu)
{
	if (!goban_is(p))
		return 0;
	const int on = white || black;
	const int val[3] = { white != 0, black != 0,
		kyu < KYU_BEST ? KYU_BEST : kyu > KYU_WORST ? KYU_WORST : kyu };
	for (int k = 0; k < 3; k++) {
		uint8_t *q = p->rom + k_load[k].at;
		memcpy(q, k_load[k].was, 4);
		if (on) {
			q[0] = 0xB8;
			q[1] = (uint8_t)val[k];
			q[2] = 0;
			q[3] = 0x90;
		}
	}
	return 1;
}
