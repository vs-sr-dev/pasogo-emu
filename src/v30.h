/* pasogo-emu - the NEC V30 (uPD70116), as the Vadem VG230 runs it: an 8086 with the 80186's
 * additions (PUSH imm, PUSHA/POPA, IMUL imm, shifts by imm, ENTER/LEAVE, BOUND, INS/OUTS)
 * and NEC's own (the 0F group: bit operations, BCD strings, nibble rotates, bit fields;
 * REPC/REPNC). No 8080 emulation mode: nothing on the PasoGo enters it.
 *
 * The flags are kept as the FLAGS word itself. Cycle counts are the uPD70116's table
 * (NEC's V20/V30 user's manual), memory waits left to the bus. */
#ifndef PSG_V30_H
#define PSG_V30_H

#include <stdint.h>

/* registers, in encoding order: AW CW DW BW SP BP IX IY = ax cx dx bx sp bp si di */
enum { AX, CX, DX, BX, SP, BP, SI, DI };
enum { ES, CS, SS, DS };

/* FLAGS */
enum {
	F_CF = 0x0001, F_PF = 0x0004, F_AF = 0x0010, F_ZF = 0x0040, F_SF = 0x0080,
	F_TF = 0x0100, F_IF = 0x0200, F_DF = 0x0400, F_OF = 0x0800, F_MD = 0x8000,
};

typedef struct v30
{
	union { uint16_t w[8]; uint8_t b[16]; } r;
	uint16_t sr[4];
	uint16_t ip;
	uint16_t f;
	uint16_t op_ip, op_cs;       /* where the current instruction began */
	uint8_t halted;
	uint8_t no_irq;              /* after MOV/POP to a segment register, a prefix: none taken */
	uint64_t cyc;

	/* the 1 MB in 4 KB pages; a NULL page goes to the bus's handlers */
	const uint8_t *rd[256];
	uint8_t *wr[256];
	void *bus;
	uint8_t (*mrd)(void *bus, uint32_t a);
	void (*mwr)(void *bus, uint32_t a, uint8_t v);
	uint16_t (*in)(void *bus, uint16_t port, int word);
	void (*out)(void *bus, uint16_t port, uint16_t v, int word);
	/* an opcode the V30 has no use for (or BRKEM): reported, then run as a NOP */
	void (*bad)(void *bus, struct v30 *c, uint8_t op, uint8_t op2);
} v30;

void v30_reset(v30 *c);
/* one instruction (with its prefixes), or one element of a repeated string instruction */
void v30_step(v30 *c);
/* a maskable interrupt through vector n (the caller checks IF and no_irq), or NMI (n = 2) */
void v30_interrupt(v30 *c, int n);

static inline uint32_t v30_lin(uint16_t seg, uint16_t off)
{
	return (((uint32_t)seg << 4) + off) & 0xFFFFF;
}

static inline uint8_t v30_peek(v30 *c, uint32_t a)
{
	a &= 0xFFFFF;
	const uint8_t *p = c->rd[a >> 12];
	return p ? p[a & 0xFFF] : c->mrd(c->bus, a);
}

#endif
