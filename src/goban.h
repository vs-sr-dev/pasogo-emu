/* pasogo-emu - Denshi Goban's computer player (KS-1009, a board for two people): the program has
 * one, complete, and never turns it on. See docs/HARDWARE.md. */
#ifndef PSG_GOBAN_H
#define PSG_GOBAN_H

#include "pasogo.h"

#define KYU_BEST  6
#define KYU_WORST 15

/* is the cartridge Denshi Goban? */
int goban_is(const pasogo *p);
/* who the computer plays for from the next pasogo_reset (0, 0: nobody, as on the cartridge), and how
 * well; only in the copy of the ROM in memory. 0 if the cartridge is not Denshi Goban */
int goban_computer(pasogo *p, int white, int black, int kyu);

#endif
