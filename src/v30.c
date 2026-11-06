/* pasogo-emu - the NEC V30 (see v30.h)
 *
 * A REP string instruction runs one element per v30_step and leaves IP on its first prefix
 * until it is done, so that interrupts come in between elements and return to it whole (the
 * V30 keeps all its prefixes across an interrupt, unlike the 8086). Not modelled: the
 * prefetch queue. */
#include <string.h>

#include "v30.h"

static uint8_t s_parity[256];   /* F_PF if the byte has an even number of bits */

/* ---- the bus ---- */
static inline uint8_t rd8(v30 *c, uint32_t a)
{
	const uint8_t *p = c->rd[a >> 12];
	return p ? p[a & 0xFFF] : c->mrd(c->bus, a);
}

static inline void wr8(v30 *c, uint32_t a, uint8_t v)
{
	uint8_t *p = c->wr[a >> 12];
	if (p)
		p[a & 0xFFF] = v;
	else
		c->mwr(c->bus, a, v);
}

static inline uint8_t rb(v30 *c, uint16_t seg, uint16_t off)
{
	return rd8(c, v30_lin(seg, off));
}

static inline void wb(v30 *c, uint16_t seg, uint16_t off, uint8_t v)
{
	wr8(c, v30_lin(seg, off), v);
}

/* a word at an odd address takes two bus cycles (the second byte wraps in the segment) */
static inline uint16_t rw(v30 *c, uint16_t seg, uint16_t off)
{
	if (off & 1)
		c->cyc += 4;
	return (uint16_t)(rb(c, seg, off) | rb(c, seg, (uint16_t)(off + 1)) << 8);
}

static inline void ww(v30 *c, uint16_t seg, uint16_t off, uint16_t v)
{
	if (off & 1)
		c->cyc += 4;
	wb(c, seg, off, (uint8_t)v);
	wb(c, seg, (uint16_t)(off + 1), (uint8_t)(v >> 8));
}

static uint16_t port_in(v30 *c, uint16_t port, int word)
{
	if (word && (port & 1)) {
		c->cyc += 4;
		return (uint16_t)(c->in(c->bus, port, 0) | c->in(c->bus, (uint16_t)(port + 1), 0) << 8);
	}
	return c->in(c->bus, port, word);
}

static void port_out(v30 *c, uint16_t port, uint16_t v, int word)
{
	if (word && (port & 1)) {
		c->cyc += 4;
		c->out(c->bus, port, (uint8_t)v, 0);
		c->out(c->bus, (uint16_t)(port + 1), (uint8_t)(v >> 8), 0);
		return;
	}
	c->out(c->bus, port, word ? v : (uint8_t)v, word);
}

/* ---- registers, the stack ---- */
#define AL (c->r.b[0])
#define AH (c->r.b[1])
#define CL (c->r.b[2])
#define R16(n) (c->r.w[n])

static inline uint8_t r8(const v30 *c, int n)
{
	return c->r.b[n < 4 ? n * 2 : (n - 4) * 2 + 1];
}

static inline void s8(v30 *c, int n, uint8_t v)
{
	c->r.b[n < 4 ? n * 2 : (n - 4) * 2 + 1] = v;
}

static inline void push(v30 *c, uint16_t v)
{
	c->r.w[SP] -= 2;
	ww(c, c->sr[SS], c->r.w[SP], v);
}

static inline uint16_t pop(v30 *c)
{
	uint16_t v = rw(c, c->sr[SS], c->r.w[SP]);
	c->r.w[SP] += 2;
	return v;
}

/* ---- flags ---- */
#define FL(x) ((c->f & (x)) != 0)

static inline void setf(v30 *c, uint16_t m, int on)
{
	c->f = on ? (uint16_t)(c->f | m) : (uint16_t)(c->f & ~m);
}

static inline void szp8(v30 *c, uint32_t r)
{
	r &= 0xFF;
	c->f = (uint16_t)((c->f & ~(F_SF | F_ZF | F_PF)) | (r & 0x80 ? F_SF : 0) | (r ? 0 : F_ZF) |
		s_parity[r]);
}

static inline void szp16(v30 *c, uint32_t r)
{
	r &= 0xFFFF;
	c->f = (uint16_t)((c->f & ~(F_SF | F_ZF | F_PF)) | (r & 0x8000 ? F_SF : 0) | (r ? 0 : F_ZF) |
		s_parity[r & 0xFF]);
}

static inline void szpw(v30 *c, uint32_t r, int w)
{
	if (w)
		szp16(c, r);
	else
		szp8(c, r);
}

/* the stored form: bits 12-14 read as 1, bit 1 as 1, bit 15 is the mode flag (1: native) */
static inline uint16_t flags_word(const v30 *c)
{
	return (uint16_t)((c->f & 0x0FD5) | 0x7002 | F_MD);
}

static inline void flags_load(v30 *c, uint16_t v)
{
	c->f = (uint16_t)(v & 0x0FD5);
}

static int cond(const v30 *c, int cc)
{
	const int sf = FL(F_SF), of = FL(F_OF), zf = FL(F_ZF), cf = FL(F_CF);
	int r;
	switch (cc >> 1) {
	case 0: r = of; break;
	case 1: r = cf; break;
	case 2: r = zf; break;
	case 3: r = cf || zf; break;
	case 4: r = sf; break;
	case 5: r = FL(F_PF); break;
	case 6: r = sf != of; break;
	default: r = zf || (sf != of); break;
	}
	return (cc & 1) ? !r : r;
}

/* ---- the ALU (w: word) ---- */
static uint32_t add(v30 *c, uint32_t d, uint32_t s, uint32_t ci, int w)
{
	const uint32_t m = w ? 0xFFFF : 0xFF, top = w ? 0x8000 : 0x80;
	d &= m;
	s &= m;
	uint32_t r = d + s + ci;
	setf(c, F_CF, r > m);
	setf(c, F_OF, (r ^ d) & (r ^ s) & top);
	setf(c, F_AF, (r ^ d ^ s) & 0x10);
	szpw(c, r, w);
	return r & m;
}

static uint32_t sub(v30 *c, uint32_t d, uint32_t s, uint32_t ci, int w)
{
	const uint32_t m = w ? 0xFFFF : 0xFF, top = w ? 0x8000 : 0x80;
	d &= m;
	s &= m;
	uint32_t r = d - s - ci;
	setf(c, F_CF, d < s + ci);
	setf(c, F_OF, (d ^ s) & (d ^ r) & top);
	setf(c, F_AF, (r ^ d ^ s) & 0x10);
	szpw(c, r, w);
	return r & m;
}

static uint32_t logic(v30 *c, uint32_t r, int w)
{
	c->f &= (uint16_t)~(F_CF | F_OF | F_AF);
	szpw(c, r, w);
	return r & (w ? 0xFFFF : 0xFF);
}

/* the row of the 00-3F and 80-83 groups: add or adc sbb and sub xor cmp (cmp returns d) */
static uint32_t alu(v30 *c, int op, uint32_t d, uint32_t s, int w)
{
	switch (op) {
	case 0: return add(c, d, s, 0, w);
	case 1: return logic(c, d | s, w);
	case 2: return add(c, d, s, FL(F_CF), w);
	case 3: return sub(c, d, s, FL(F_CF), w);
	case 4: return logic(c, d & s, w);
	case 5: return sub(c, d, s, 0, w);
	case 6: return logic(c, d ^ s, w);
	default: sub(c, d, s, 0, w); return d;
	}
}

static uint32_t incdec(v30 *c, uint32_t d, int dec, int w)
{
	const uint16_t cf = c->f & F_CF;
	uint32_t r = dec ? sub(c, d, 1, 0, w) : add(c, d, 1, 0, w);
	c->f = (uint16_t)((c->f & ~F_CF) | cf);
	return r;
}

/* shifts and rotates (op: rol ror rcl rcr shl shr - sar); the count is not masked */
static uint32_t shift(v30 *c, int op, uint32_t v, unsigned cnt, int w)
{
	const uint32_t top = w ? 0x8000 : 0x80, m = w ? 0xFFFF : 0xFF;
	uint32_t d = v & m;
	if (cnt == 0)
		return d;
	for (unsigned k = 0; k < cnt; k++) {
		uint32_t cf;
		switch (op) {
		case 0: cf = d & top; d = ((d << 1) | (cf ? 1 : 0)) & m; break;
		case 1: cf = d & 1; d = (d >> 1) | (cf ? top : 0); break;
		case 2: cf = d & top; d = ((d << 1) | FL(F_CF)) & m; break;
		case 3: cf = d & 1; d = (d >> 1) | (FL(F_CF) ? top : 0); break;
		case 4: case 6: cf = d & top; d = (d << 1) & m; break;
		case 5: cf = d & 1; d >>= 1; break;
		default: cf = d & 1; d = (d >> 1) | (d & top); break;
		}
		setf(c, F_CF, cf);
	}
	/* OF as the last step leaves it (defined for a count of 1) */
	switch (op) {
	case 0: case 2: case 4: case 6:
		setf(c, F_OF, ((d & top) != 0) != FL(F_CF));
		break;
	case 1: case 3:
		setf(c, F_OF, ((d ^ (d << 1)) & top) != 0);
		break;
	case 5:
		setf(c, F_OF, cnt == 1 ? (v & top) != 0 : 0);
		break;
	default:
		c->f &= (uint16_t)~F_OF;
		break;
	}
	if (op >= 4) {
		szpw(c, d, w);
		c->f &= (uint16_t)~F_AF;
	}
	return d;
}

/* ---- the instruction being run ---- */
typedef struct insn
{
	v30 *c;
	uint16_t cs, pos;            /* the fetch position */
	int seg;                     /* a segment override (-1: none) */
	int rep;                     /* F2 F3 64 65, or 0 */
	uint8_t m;                   /* ModRM */
	int isreg;
	uint16_t eo, es;             /* the memory operand */
} insn;

static inline uint8_t fetch(insn *i)
{
	return rb(i->c, i->cs, i->pos++);
}

static inline uint16_t fetchw(insn *i)
{
	uint16_t lo = fetch(i);
	return (uint16_t)(lo | fetch(i) << 8);
}

static void modrm(insn *i)
{
	v30 *c = i->c;
	i->m = fetch(i);
	i->isreg = i->m >= 0xC0;
	if (i->isreg)
		return;
	const int mod = i->m >> 6, rm = i->m & 7;
	uint16_t disp = 0, eo;
	if (mod == 1)
		disp = (uint16_t)(int16_t)(int8_t)fetch(i);
	else if (mod == 2)
		disp = fetchw(i);
	int seg = DS;
	switch (rm) {
	case 0: eo = (uint16_t)(R16(BX) + R16(SI)); break;
	case 1: eo = (uint16_t)(R16(BX) + R16(DI)); break;
	case 2: eo = (uint16_t)(R16(BP) + R16(SI)); seg = SS; break;
	case 3: eo = (uint16_t)(R16(BP) + R16(DI)); seg = SS; break;
	case 4: eo = R16(SI); break;
	case 5: eo = R16(DI); break;
	case 6:
		if (mod == 0)
			eo = fetchw(i);
		else {
			eo = R16(BP);
			seg = SS;
		}
		break;
	default: eo = R16(BX); break;
	}
	i->eo = (uint16_t)(eo + disp);
	i->es = c->sr[i->seg >= 0 ? i->seg : seg];
}

static inline uint32_t getrm(insn *i, int w)
{
	if (i->isreg)
		return w ? i->c->r.w[i->m & 7] : r8(i->c, i->m & 7);
	return w ? rw(i->c, i->es, i->eo) : rb(i->c, i->es, i->eo);
}

static inline void putrm(insn *i, uint32_t v, int w)
{
	if (i->isreg) {
		if (w)
			i->c->r.w[i->m & 7] = (uint16_t)v;
		else
			s8(i->c, i->m & 7, (uint8_t)v);
	} else if (w)
		ww(i->c, i->es, i->eo, (uint16_t)v);
	else
		wb(i->c, i->es, i->eo, (uint8_t)v);
}

static inline uint32_t getreg(v30 *c, int n, int w)
{
	return w ? c->r.w[n] : r8(c, n);
}

static inline void putreg(v30 *c, int n, uint32_t v, int w)
{
	if (w)
		c->r.w[n] = (uint16_t)v;
	else
		s8(c, n, (uint8_t)v);
}

/* the cycles: r with a register operand, mm with memory */
static inline void clk(insn *i, uint32_t r, uint32_t mm)
{
	i->c->cyc += i->isreg ? r : mm;
}

/* ---- interrupts ---- */
static void enter_vector(v30 *c, int n, uint16_t ret)
{
	push(c, flags_word(c));
	c->f &= (uint16_t)~(F_TF | F_IF);
	push(c, c->sr[CS]);
	push(c, ret);
	c->ip = rw(c, 0, (uint16_t)(n * 4));
	c->sr[CS] = rw(c, 0, (uint16_t)(n * 4 + 2));
}

void v30_interrupt(v30 *c, int n)
{
	c->halted = 0;
	c->cyc += 50;
	enter_vector(c, n & 0xFF, c->ip);
}

/* ---- multiply, divide, BCD ---- */
static void mul(v30 *c, uint32_t v, int w, int sign)
{
	int big;
	if (!w) {
		int32_t r = sign ? (int8_t)AL * (int8_t)v : (int32_t)(AL * (v & 0xFF));
		R16(AX) = (uint16_t)r;
		big = sign ? r != (int8_t)r : AH != 0;
	} else {
		int64_t r = sign ? (int64_t)(int16_t)R16(AX) * (int16_t)v
			: (int64_t)((uint32_t)R16(AX) * (v & 0xFFFF));
		R16(AX) = (uint16_t)r;
		R16(DX) = (uint16_t)((uint32_t)r >> 16);
		big = sign ? r != (int16_t)r : R16(DX) != 0;
	}
	setf(c, F_CF | F_OF, big);
}

/* 0 when it traps (a zero divisor, a quotient too big) */
static int divide(v30 *c, uint32_t v, int w, int sign)
{
	if (!w && !sign) {
		v &= 0xFF;
		if (!v)
			return 0;
		uint32_t a = R16(AX), q = a / v;
		if (q > 0xFF)
			return 0;
		AH = (uint8_t)(a % v);
		AL = (uint8_t)q;
	} else if (!w) {
		int32_t d = (int8_t)v;
		if (!d)
			return 0;
		int32_t a = (int16_t)R16(AX), q = a / d;
		if (q > 127 || q < -128)
			return 0;
		AH = (uint8_t)(a % d);
		AL = (uint8_t)q;
	} else if (!sign) {
		v &= 0xFFFF;
		if (!v)
			return 0;
		uint32_t a = (uint32_t)R16(DX) << 16 | R16(AX), q = a / v;
		if (q > 0xFFFF)
			return 0;
		R16(DX) = (uint16_t)(a % v);
		R16(AX) = (uint16_t)q;
	} else {
		int32_t d = (int16_t)v;
		if (!d)
			return 0;
		int64_t a = (int32_t)((uint32_t)R16(DX) << 16 | R16(AX)), q = a / d;
		if (q > 32767 || q < -32768)
			return 0;
		R16(DX) = (uint16_t)(a % d);
		R16(AX) = (uint16_t)q;
	}
	return 1;
}

static void daa_das(v30 *c, int das)
{
	uint8_t old = AL;
	int cf = FL(F_CF);
	if ((AL & 0x0F) > 9 || FL(F_AF)) {
		AL = (uint8_t)(das ? AL - 6 : AL + 6);
		c->f |= F_AF;
	} else
		c->f &= (uint16_t)~F_AF;
	if (old > 0x99 || cf) {
		AL = (uint8_t)(das ? AL - 0x60 : AL + 0x60);
		c->f |= F_CF;
	} else
		c->f &= (uint16_t)~F_CF;
	szp8(c, AL);
}

static void aaa_aas(v30 *c, int aas)
{
	if ((AL & 0x0F) > 9 || FL(F_AF)) {
		if (aas) {
			AL = (uint8_t)(AL - 6);
			AH = (uint8_t)(AH - 1);
		} else {
			R16(AX) = (uint16_t)(R16(AX) + 0x106);
		}
		c->f |= F_AF | F_CF;
	} else
		c->f &= (uint16_t)~(F_AF | F_CF);
	AL &= 0x0F;
}

/* ---- strings ---- */
static inline int is_string(uint8_t b)
{
	return (b >= 0x6C && b <= 0x6F) || (b >= 0xA4 && b <= 0xA7) || (b >= 0xAA && b <= 0xAF);
}

/* one element; seg: the source segment (DS or the override) */
static void string_one(v30 *c, int op, uint16_t seg)
{
	const int w = op & 1, step = FL(F_DF) ? -(1 + w) : 1 + w;
	uint16_t *si = &c->r.w[SI], *di = &c->r.w[DI];
	switch (op) {
	case 0x6C: case 0x6D: {
		uint16_t v = port_in(c, R16(DX), w);
		if (w)
			ww(c, c->sr[ES], *di, v);
		else
			wb(c, c->sr[ES], *di, (uint8_t)v);
		*di += step;
		break;
	}
	case 0x6E: case 0x6F:
		port_out(c, R16(DX), w ? rw(c, seg, *si) : rb(c, seg, *si), w);
		*si += step;
		break;
	case 0xA4: case 0xA5:
		if (w)
			ww(c, c->sr[ES], *di, rw(c, seg, *si));
		else
			wb(c, c->sr[ES], *di, rb(c, seg, *si));
		*si += step;
		*di += step;
		break;
	case 0xA6: case 0xA7: {
		uint32_t s = w ? rw(c, seg, *si) : rb(c, seg, *si);
		uint32_t d = w ? rw(c, c->sr[ES], *di) : rb(c, c->sr[ES], *di);
		sub(c, s, d, 0, w);
		*si += step;
		*di += step;
		break;
	}
	case 0xAA: case 0xAB:
		if (w)
			ww(c, c->sr[ES], *di, R16(AX));
		else
			wb(c, c->sr[ES], *di, AL);
		*di += step;
		break;
	case 0xAC: case 0xAD:
		if (w)
			R16(AX) = rw(c, seg, *si);
		else
			AL = rb(c, seg, *si);
		*si += step;
		break;
	default:
		sub(c, w ? R16(AX) : AL, w ? rw(c, c->sr[ES], *di) : rb(c, c->sr[ES], *di), 0, w);
		*di += step;
		break;
	}
}

/* cycles: the first element (with the set-up), each further one */
static const uint8_t s_str_first[16] = { 9, 9, 9, 9, 11, 11, 13, 13, 0, 0, 7, 7, 7, 7, 7, 7 };
static const uint8_t s_str_each[16] = { 8, 8, 8, 8, 8, 8, 14, 14, 0, 0, 4, 4, 9, 9, 10, 10 };

static inline int str_index(int op)
{
	return op < 0xA0 ? op - 0x6C : op - 0xA4 + 4;
}

/* ---- the 0F group (NEC) ---- */
static unsigned bcd_len(v30 *c)
{
	return (unsigned)(CL + 1) / 2;
}

/* ADD4S SUB4S CMP4S: the packed BCD string at DS:IX against the one at ES:IY, CL digits */
static void bcd_string(v30 *c, int op, uint16_t seg)
{
	unsigned n = bcd_len(c);
	int carry = 0, zero = 1;
	for (unsigned k = 0; k < n; k++) {
		uint8_t s = rb(c, seg, (uint16_t)(R16(SI) + k));
		uint8_t d = rb(c, c->sr[ES], (uint16_t)(R16(DI) + k));
		int lo, hi;
		if (op == 0x20) {
			lo = (d & 15) + (s & 15) + carry;
			carry = lo > 9;
			if (carry) lo -= 10;
			hi = (d >> 4) + (s >> 4) + carry;
			carry = hi > 9;
			if (carry) hi -= 10;
		} else {
			lo = (d & 15) - (s & 15) - carry;
			carry = lo < 0;
			if (carry) lo += 10;
			hi = (d >> 4) - (s >> 4) - carry;
			carry = hi < 0;
			if (carry) hi += 10;
		}
		uint8_t r = (uint8_t)(hi << 4 | lo);
		if (r)
			zero = 0;
		if (op != 0x26)
			wb(c, c->sr[ES], (uint16_t)(R16(DI) + k), r);
	}
	setf(c, F_CF, carry);
	setf(c, F_ZF, zero);
	c->cyc += 7 + 19 * n;
}

/* INS and EXT: a bit field of len bits at bit offset *ofs from seg:*ptr, the pointer and the
 * offset moved past it */
static void bit_field(v30 *c, int ins, int ofsreg, unsigned len)
{
	uint16_t *ptr = &c->r.w[ins ? DI : SI];
	uint16_t seg = c->sr[ins ? ES : DS];
	unsigned ofs = r8(c, ofsreg) & 15;
	uint32_t lo = rw(c, seg, *ptr), hi = rw(c, seg, (uint16_t)(*ptr + 2));
	uint32_t win = lo | hi << 16, mask = ((1u << len) - 1) << ofs;
	if (ins) {
		win = (win & ~mask) | (((uint32_t)R16(AX) << ofs) & mask);
		ww(c, seg, *ptr, (uint16_t)win);
		if (ofs + len > 16)
			ww(c, seg, (uint16_t)(*ptr + 2), (uint16_t)(win >> 16));
	} else
		R16(AX) = (uint16_t)((win & mask) >> ofs);
	ofs += len;
	if (ofs >= 16) {
		*ptr += 2;
		ofs -= 16;
	}
	s8(c, ofsreg, (uint8_t)ofs);
	c->cyc += ins ? 39 : 34;
}

static void op_0f(insn *i, uint8_t *op2out)
{
	v30 *c = i->c;
	uint8_t op2 = fetch(i);
	*op2out = op2;
	if (op2 >= 0x10 && op2 <= 0x1F) {
		/* TEST1 CLR1 SET1 NOT1, the bit number in CL or an immediate */
		const int w = op2 & 1, kind = (op2 >> 1) & 3;
		modrm(i);
		uint32_t v = getrm(i, w);
		unsigned bit = (op2 & 8) ? fetch(i) : CL;
		bit &= w ? 15 : 7;
		const uint32_t m = 1u << bit;
		switch (kind) {
		case 0:
			c->f &= (uint16_t)~(F_CF | F_OF);
			setf(c, F_ZF, !(v & m));
			clk(i, 3, 12);
			return;
		case 1: v &= ~m; break;
		case 2: v |= m; break;
		default: v ^= m; break;
		}
		putrm(i, v, w);
		clk(i, 5, 14);
		return;
	}
	switch (op2) {
	case 0x20: case 0x22: case 0x26:
		bcd_string(c, op2, c->sr[i->seg >= 0 ? i->seg : DS]);
		return;
	case 0x28: case 0x2A: {
		modrm(i);
		uint8_t v = (uint8_t)getrm(i, 0), a = AL;
		if (op2 == 0x28) {
			putrm(i, (uint8_t)(v << 4 | (a & 15)), 0);
			AL = (uint8_t)((a & 0xF0) | v >> 4);
		} else {
			putrm(i, (uint8_t)((a & 15) << 4 | v >> 4), 0);
			AL = (uint8_t)((a & 0xF0) | (v & 15));
		}
		clk(i, 25, 28);
		return;
	}
	case 0x31: case 0x33: {
		modrm(i);
		bit_field(c, op2 == 0x31, i->m & 7, (unsigned)(r8(c, (i->m >> 3) & 7) & 15) + 1);
		return;
	}
	case 0x39: case 0x3B: {
		modrm(i);
		bit_field(c, op2 == 0x39, i->m & 7, (unsigned)(fetch(i) & 15) + 1);
		return;
	}
	default:
		/* BRKEM (FF) and the rest */
		c->bad(c->bus, c, 0x0F, op2);
		c->cyc += 2;
		return;
	}
}

/* ---- the step ---- */
static const uint8_t s_has_modrm[256] = {
	1,1,1,1,0,0,0,0, 1,1,1,1,0,0,0,0,  1,1,1,1,0,0,0,0, 1,1,1,1,0,0,0,0,   /* 00-1F */
	1,1,1,1,0,0,0,0, 1,1,1,1,0,0,0,0,  1,1,1,1,0,0,0,0, 1,1,1,1,0,0,0,0,   /* 20-3F */
	0,0,0,0,0,0,0,0, 0,0,0,0,0,0,0,0,  0,0,0,0,0,0,0,0, 0,0,0,0,0,0,0,0,   /* 40-5F */
	0,0,1,0,0,0,0,0, 0,1,0,1,0,0,0,0,  0,0,0,0,0,0,0,0, 0,0,0,0,0,0,0,0,   /* 60-7F */
	1,1,1,1,1,1,1,1, 1,1,1,1,1,1,1,1,  0,0,0,0,0,0,0,0, 0,0,0,0,0,0,0,0,   /* 80-9F */
	0,0,0,0,0,0,0,0, 0,0,0,0,0,0,0,0,  0,0,0,0,0,0,0,0, 0,0,0,0,0,0,0,0,   /* A0-BF */
	1,1,0,0,1,1,1,1, 0,0,0,0,0,0,0,0,  1,1,1,1,0,0,0,0, 1,1,1,1,1,1,1,1,   /* C0-DF */
	0,0,0,0,0,0,0,0, 0,0,0,0,0,0,0,0,  0,0,0,0,0,0,1,1, 0,0,0,0,0,0,1,1,   /* E0-FF */
};

/* the cycles of the 00-3F rows, by (op & 7): r/m,r  r/m,r  r,r/m  r,r/m  (reg, mem) */
void v30_step(v30 *c)
{
	insn I, *i = &I;
	i->c = c;
	i->cs = c->sr[CS];
	i->pos = c->ip;
	i->seg = -1;
	i->rep = 0;
	i->isreg = 1;
	i->m = 0;
	c->op_cs = c->sr[CS];
	c->op_ip = c->ip;
	const int trap = FL(F_TF);
	uint16_t ip = 0;
	int xfer = 0;
#define JUMP(t) do { ip = (uint16_t)(t); xfer = 1; } while (0)

	uint8_t op;
	for (;;) {
		op = fetch(i);
		if (op == 0x26 || op == 0x2E || op == 0x36 || op == 0x3E)
			i->seg = (op >> 3) & 3;
		else if (op == 0xF2 || op == 0xF3 || op == 0x64 || op == 0x65)
			i->rep = op;
		else if (op != 0xF0)
			break;
		c->cyc += 2;
	}
	if (s_has_modrm[op])
		modrm(i);
	const int rf = (i->m >> 3) & 7;
	const uint16_t dseg = c->sr[i->seg >= 0 ? i->seg : DS];

	if (op < 0x40 && (op & 7) < 6) {
		const int a = op >> 3, w = op & 1;
		uint32_t r;
		switch (op & 7) {
		case 0: case 1:
			clk(i, 2, a == 7 ? 11 : 16);
			r = alu(c, a, getrm(i, w), getreg(c, rf, w), w);
			if (a != 7)
				putrm(i, r, w);
			break;
		case 2: case 3:
			clk(i, 2, 11);
			r = alu(c, a, getreg(c, rf, w), getrm(i, w), w);
			if (a != 7)
				putreg(c, rf, r, w);
			break;
		default: {
			uint32_t s = w ? fetchw(i) : fetch(i);
			c->cyc += 4;
			r = alu(c, a, w ? R16(AX) : AL, s, w);
			if (a != 7)
				putreg(c, AX, r, w);
			break;
		}
		}
	} else switch (op) {
	case 0x06: case 0x0E: case 0x16: case 0x1E:
		c->cyc += 8;
		push(c, c->sr[op >> 3]);
		break;
	case 0x07: case 0x17: case 0x1F:
		c->cyc += 8;
		c->sr[op >> 3] = pop(c);
		c->no_irq = 1;
		break;
	case 0x0F: {
		uint8_t op2;
		op_0f(i, &op2);
		break;
	}
	case 0x27: c->cyc += 3; daa_das(c, 0); break;
	case 0x2F: c->cyc += 3; daa_das(c, 1); break;
	case 0x37: c->cyc += 7; aaa_aas(c, 0); break;
	case 0x3F: c->cyc += 7; aaa_aas(c, 1); break;
	case 0x40: case 0x41: case 0x42: case 0x43: case 0x44: case 0x45: case 0x46: case 0x47:
		c->cyc += 2;
		R16(op & 7) = (uint16_t)incdec(c, R16(op & 7), 0, 1);
		break;
	case 0x48: case 0x49: case 0x4A: case 0x4B: case 0x4C: case 0x4D: case 0x4E: case 0x4F:
		c->cyc += 2;
		R16(op & 7) = (uint16_t)incdec(c, R16(op & 7), 1, 1);
		break;
	case 0x50: case 0x51: case 0x52: case 0x53: case 0x54: case 0x55: case 0x56: case 0x57:
		c->cyc += 8;
		push(c, op == 0x54 ? (uint16_t)(R16(SP) - 2) : R16(op & 7));
		break;
	case 0x58: case 0x59: case 0x5A: case 0x5B: case 0x5C: case 0x5D: case 0x5E: case 0x5F:
		c->cyc += 8;
		R16(op & 7) = pop(c);
		break;
	case 0x60: {
		c->cyc += 35;
		uint16_t t = R16(SP);
		push(c, R16(AX)); push(c, R16(CX)); push(c, R16(DX)); push(c, R16(BX));
		push(c, t); push(c, R16(BP)); push(c, R16(SI)); push(c, R16(DI));
		break;
	}
	case 0x61:
		c->cyc += 43;
		R16(DI) = pop(c); R16(SI) = pop(c); R16(BP) = pop(c); pop(c);
		R16(BX) = pop(c); R16(DX) = pop(c); R16(CX) = pop(c); R16(AX) = pop(c);
		break;
	case 0x62: {
		/* BOUND (CHKIND) */
		int16_t lo = (int16_t)rw(c, i->es, i->eo), hi = (int16_t)rw(c, i->es, (uint16_t)(i->eo + 2));
		int16_t t = (int16_t)R16(rf);
		c->cyc += 20;
		if (t < lo || t > hi) {
			enter_vector(c, 5, c->op_ip);
			c->cyc += 30;
			JUMP(c->ip);
		}
		break;
	}
	case 0x68: { uint16_t v = fetchw(i); c->cyc += 7; push(c, v); break; }
	case 0x6A: { uint16_t v = (uint16_t)(int8_t)fetch(i); c->cyc += 7; push(c, v); break; }
	case 0x69: case 0x6B: {
		int32_t d = (int16_t)getrm(i, 1);
		int32_t v = op == 0x69 ? (int16_t)fetchw(i) : (int8_t)fetch(i);
		int32_t r = d * v;
		clk(i, 30, 36);
		R16(rf) = (uint16_t)r;
		setf(c, F_CF | F_OF, r != (int16_t)r);
		break;
	}
	case 0x6C: case 0x6D: case 0x6E: case 0x6F:
	case 0xA4: case 0xA5: case 0xA6: case 0xA7: case 0xAA: case 0xAB: case 0xAC: case 0xAD: case 0xAE: case 0xAF: {
		const int k = str_index(op);
		if (!i->rep) {
			c->cyc += s_str_first[k];
			string_one(c, op, dseg);
			break;
		}
		/* one element per step: IP stays on the prefixes until the count runs out */
		if (R16(CX) == 0) {
			c->cyc += 2;
			break;
		}
		c->cyc += s_str_each[k];
		string_one(c, op, dseg);
		R16(CX)--;
		int more = R16(CX) != 0;
		if (op == 0xA6 || op == 0xA7 || op == 0xAE || op == 0xAF) {
			if (i->rep == 0xF3)
				more = more && FL(F_ZF);
			else if (i->rep == 0xF2)
				more = more && !FL(F_ZF);
		}
		if (i->rep == 0x65)
			more = more && FL(F_CF);
		else if (i->rep == 0x64)
			more = more && !FL(F_CF);
		if (more)
			JUMP(c->op_ip);
		break;
	}
	case 0x70: case 0x71: case 0x72: case 0x73: case 0x74: case 0x75: case 0x76: case 0x77:
	case 0x78: case 0x79: case 0x7A: case 0x7B: case 0x7C: case 0x7D: case 0x7E: case 0x7F: {
		int8_t d = (int8_t)fetch(i);
		if (cond(c, op & 15)) {
			c->cyc += 14;
			JUMP(i->pos + d);
		} else
			c->cyc += 4;
		break;
	}
	case 0x80: case 0x81: case 0x82: case 0x83: {
		const int w = op & 1;
		uint32_t d = getrm(i, w);
		uint32_t s = op == 0x81 ? fetchw(i) : op == 0x83 ? (uint16_t)(int8_t)fetch(i) : fetch(i);
		clk(i, 4, rf == 7 ? 13 : 18);
		uint32_t r = alu(c, rf, d, s, w);
		if (rf != 7)
			putrm(i, r, w);
		break;
	}
	case 0x84: case 0x85: {
		const int w = op & 1;
		clk(i, 2, 10);
		logic(c, getrm(i, w) & getreg(c, rf, w), w);
		break;
	}
	case 0x86: case 0x87: {
		const int w = op & 1;
		clk(i, 3, 16);
		uint32_t s = getreg(c, rf, w), d = getrm(i, w);
		putreg(c, rf, d, w);
		putrm(i, s, w);
		break;
	}
	case 0x88: case 0x89: clk(i, 2, 9); putrm(i, getreg(c, rf, op & 1), op & 1); break;
	case 0x8A: case 0x8B: clk(i, 2, 11); putreg(c, rf, getrm(i, op & 1), op & 1); break;
	case 0x8C: clk(i, 2, 10); putrm(i, c->sr[rf & 3], 1); break;
	case 0x8D: c->cyc += 4; R16(rf) = i->eo; break;
	case 0x8E: {
		uint32_t v = getrm(i, 1);
		clk(i, 2, 11);
		c->sr[rf & 3] = (uint16_t)v;
		c->no_irq = 1;
		break;
	}
	case 0x8F: { clk(i, 8, 17); uint16_t v = pop(c); putrm(i, v, 1); break; }
	case 0x90: c->cyc += 3; break;
	case 0x91: case 0x92: case 0x93: case 0x94: case 0x95: case 0x96: case 0x97: {
		c->cyc += 3;
		uint16_t t = R16(op & 7);
		R16(op & 7) = R16(AX);
		R16(AX) = t;
		break;
	}
	case 0x98: c->cyc += 2; AH = (AL & 0x80) ? 0xFF : 0; break;
	case 0x99: c->cyc += (AH & 0x80) ? 5 : 4; R16(DX) = (AH & 0x80) ? 0xFFFF : 0; break;
	case 0x9A: {
		uint16_t o = fetchw(i), s = fetchw(i);
		c->cyc += 21;
		push(c, c->sr[CS]);
		push(c, i->pos);
		c->sr[CS] = s;
		JUMP(o);
		break;
	}
	case 0x9B: c->cyc += 2; break;
	case 0x9C: c->cyc += 8; push(c, flags_word(c)); break;
	case 0x9D: c->cyc += 8; flags_load(c, pop(c)); break;
	case 0x9E: c->cyc += 3; c->f = (uint16_t)((c->f & 0xFF00) | (AH & 0xD5)); break;
	case 0x9F: c->cyc += 2; AH = (uint8_t)flags_word(c); break;
	case 0xA0: { uint16_t a = fetchw(i); c->cyc += 10; AL = rb(c, dseg, a); break; }
	case 0xA1: { uint16_t a = fetchw(i); c->cyc += 10; R16(AX) = rw(c, dseg, a); break; }
	case 0xA2: { uint16_t a = fetchw(i); c->cyc += 9; wb(c, dseg, a, AL); break; }
	case 0xA3: { uint16_t a = fetchw(i); c->cyc += 9; ww(c, dseg, a, R16(AX)); break; }
	case 0xA8: { uint32_t s = fetch(i); c->cyc += 4; logic(c, AL & s, 0); break; }
	case 0xA9: { uint32_t s = fetchw(i); c->cyc += 4; logic(c, R16(AX) & s, 1); break; }
	case 0xB0: case 0xB1: case 0xB2: case 0xB3: case 0xB4: case 0xB5: case 0xB6: case 0xB7:
		s8(c, op & 7, fetch(i));
		c->cyc += 4;
		break;
	case 0xB8: case 0xB9: case 0xBA: case 0xBB: case 0xBC: case 0xBD: case 0xBE: case 0xBF:
		R16(op & 7) = fetchw(i);
		c->cyc += 4;
		break;
	case 0xC0: case 0xC1: case 0xD0: case 0xD1: case 0xD2: case 0xD3: {
		const int w = op & 1;
		uint32_t v = getrm(i, w);
		unsigned cnt = op <= 0xC1 ? fetch(i) : op >= 0xD2 ? CL : 1;
		if (op == 0xD0 || op == 0xD1)
			clk(i, 2, 16);
		else
			clk(i, 7 + cnt, 19 + cnt);
		uint32_t r = shift(c, rf, v, cnt, w);
		if (cnt)
			putrm(i, r, w);
		break;
	}
	case 0xC2: case 0xC3: {
		uint16_t n = op == 0xC2 ? fetchw(i) : 0;
		c->cyc += op == 0xC2 ? 20 : 15;
		uint16_t t = pop(c);
		R16(SP) += n;
		JUMP(t);
		break;
	}
	case 0xC4: case 0xC5: {
		c->cyc += 18;
		uint16_t v = rw(c, i->es, i->eo), s = rw(c, i->es, (uint16_t)(i->eo + 2));
		R16(rf) = v;
		c->sr[op == 0xC4 ? ES : DS] = s;
		break;
	}
	case 0xC6: { uint8_t v = fetch(i); clk(i, 4, 11); putrm(i, v, 0); break; }
	case 0xC7: { uint16_t v = fetchw(i); clk(i, 4, 11); putrm(i, v, 1); break; }
	case 0xC8: {
		/* ENTER (PREPARE) */
		uint16_t n = fetchw(i);
		uint8_t lv = fetch(i) & 31;
		push(c, R16(BP));
		uint16_t frame = R16(SP);
		if (lv) {
			for (int k = 1; k < lv; k++) {
				R16(BP) -= 2;
				push(c, rw(c, c->sr[SS], R16(BP)));
			}
			push(c, frame);
		}
		R16(BP) = frame;
		R16(SP) -= n;
		c->cyc += lv == 0 ? 16 : lv == 1 ? 18 : 19 + 8u * (lv - 1);
		break;
	}
	case 0xC9: c->cyc += 6; R16(SP) = R16(BP); R16(BP) = pop(c); break;
	case 0xCA: case 0xCB: {
		uint16_t n = op == 0xCA ? fetchw(i) : 0;
		c->cyc += op == 0xCA ? 24 : 21;
		uint16_t t = pop(c), s = pop(c);
		R16(SP) += n;
		c->sr[CS] = s;
		JUMP(t);
		break;
	}
	case 0xCC: c->cyc += 50; enter_vector(c, 3, i->pos); JUMP(c->ip); break;
	case 0xCD: {
		uint8_t n = fetch(i);
		c->cyc += 50;
		enter_vector(c, n, i->pos);
		JUMP(c->ip);
		break;
	}
	case 0xCE:
		if (FL(F_OF)) {
			c->cyc += 52;
			enter_vector(c, 4, i->pos);
			JUMP(c->ip);
		} else
			c->cyc += 3;
		break;
	case 0xCF: {
		c->cyc += 27;
		uint16_t t = pop(c), s = pop(c);
		flags_load(c, pop(c));
		c->sr[CS] = s;
		JUMP(t);
		break;
	}
	/* CVTBD / CVTDB: the V30 ignores the operand byte and works in tens */
	case 0xD4: fetch(i); c->cyc += 15; AH = AL / 10; AL %= 10; szp8(c, AL); break;
	case 0xD5: fetch(i); c->cyc += 7; AL = (uint8_t)(AH * 10 + AL); AH = 0; szp8(c, AL); break;
	case 0xD6: c->cyc += 3; AL = FL(F_CF) ? 0xFF : 0; break;
	case 0xD7: c->cyc += 9; AL = rb(c, dseg, (uint16_t)(R16(BX) + AL)); break;
	case 0xD8: case 0xD9: case 0xDA: case 0xDB: case 0xDC: case 0xDD: case 0xDE: case 0xDF:
		/* FPO1: no coprocessor */
		c->cyc += 2;
		break;
	case 0xE0: case 0xE1: case 0xE2: {
		int8_t d = (int8_t)fetch(i);
		R16(CX)--;
		if (R16(CX) && (op == 0xE2 || (op == 0xE1 ? FL(F_ZF) : !FL(F_ZF)))) {
			c->cyc += op == 0xE2 ? 13 : 14;
			JUMP(i->pos + d);
		} else
			c->cyc += 5;
		break;
	}
	case 0xE3: {
		int8_t d = (int8_t)fetch(i);
		if (R16(CX) == 0) {
			c->cyc += 13;
			JUMP(i->pos + d);
		} else
			c->cyc += 5;
		break;
	}
	case 0xE4: case 0xE5: { uint8_t p = fetch(i); c->cyc += 9; putreg(c, AX, port_in(c, p, op & 1), op & 1); break; }
	case 0xE6: case 0xE7: { uint8_t p = fetch(i); c->cyc += 8; port_out(c, p, getreg(c, AX, op & 1), op & 1); break; }
	case 0xEC: case 0xED: c->cyc += 8; putreg(c, AX, port_in(c, R16(DX), op & 1), op & 1); break;
	case 0xEE: case 0xEF: c->cyc += 8; port_out(c, R16(DX), getreg(c, AX, op & 1), op & 1); break;
	case 0xE8: {
		int16_t d = (int16_t)fetchw(i);
		c->cyc += 16;
		push(c, i->pos);
		JUMP(i->pos + d);
		break;
	}
	case 0xE9: { int16_t d = (int16_t)fetchw(i); c->cyc += 13; JUMP(i->pos + d); break; }
	case 0xEA: {
		uint16_t o = fetchw(i), s = fetchw(i);
		c->cyc += 15;
		c->sr[CS] = s;
		JUMP(o);
		break;
	}
	case 0xEB: { int8_t d = (int8_t)fetch(i); c->cyc += 12; JUMP(i->pos + d); break; }
	case 0xF4: c->cyc += 2; c->halted = 1; break;
	case 0xF5: c->cyc += 2; c->f ^= F_CF; break;
	case 0xF6: case 0xF7: {
		const int w = op & 1;
		uint32_t v = getrm(i, w);
		switch (rf) {
		case 0: case 1: {
			uint32_t s = w ? fetchw(i) : fetch(i);
			clk(i, 4, 11);
			logic(c, v & s, w);
			break;
		}
		case 2: clk(i, 2, 16); putrm(i, ~v, w); break;
		case 3: {
			clk(i, 2, 16);
			uint32_t r = sub(c, 0, v, 0, w);
			putrm(i, r, w);
			break;
		}
		case 4: clk(i, w ? 29 : 21, w ? 35 : 27); mul(c, v, w, 0); break;
		case 5: clk(i, w ? 41 : 33, w ? 47 : 39); mul(c, v, w, 1); break;
		default:
			if (rf == 6)
				clk(i, w ? 25 : 19, w ? 31 : 25);
			else
				clk(i, w ? 38 : 29, w ? 44 : 35);
			if (!divide(c, v, w, rf == 7)) {
				c->cyc += 50;
				enter_vector(c, 0, i->pos);
				JUMP(c->ip);
			}
			break;
		}
		break;
	}
	case 0xF8: c->cyc += 2; c->f &= (uint16_t)~F_CF; break;
	case 0xF9: c->cyc += 2; c->f |= F_CF; break;
	case 0xFA: c->cyc += 2; c->f &= (uint16_t)~F_IF; break;
	case 0xFB: c->cyc += 2; c->f |= F_IF; c->no_irq = 1; break;
	case 0xFC: c->cyc += 2; c->f &= (uint16_t)~F_DF; break;
	case 0xFD: c->cyc += 2; c->f |= F_DF; break;
	case 0xFE: case 0xFF: {
		const int w = op & 1;
		if (rf < 2) {
			clk(i, 2, 16);
			putrm(i, incdec(c, getrm(i, w), rf, w), w);
			break;
		}
		if (!w) {
			c->bad(c->bus, c, op, i->m);
			c->cyc += 2;
			break;
		}
		uint32_t v = getrm(i, 1);
		switch (rf) {
		case 2: clk(i, 14, 23); push(c, i->pos); JUMP(v); break;
		case 3: {
			c->cyc += 31;
			uint16_t s = rw(c, i->es, (uint16_t)(i->eo + 2));
			push(c, c->sr[CS]);
			push(c, i->pos);
			c->sr[CS] = s;
			JUMP(v);
			break;
		}
		case 4: clk(i, 11, 20); JUMP(v); break;
		case 5:
			c->cyc += 27;
			c->sr[CS] = rw(c, i->es, (uint16_t)(i->eo + 2));
			JUMP(v);
			break;
		case 6: clk(i, 8, 18); push(c, (uint16_t)v); break;
		default: c->bad(c->bus, c, op, i->m); c->cyc += 2; break;
		}
		break;
	}
	default:
		/* 63 66 67 F1, the prefixes alone at the end: nothing on the V30 */
		c->bad(c->bus, c, op, 0);
		c->cyc += 2;
		break;
	}
	c->ip = xfer ? ip : i->pos;
	if (trap && !(xfer && ip == c->op_ip && c->sr[CS] == c->op_cs && i->rep)) {
		c->cyc += 50;
		enter_vector(c, 1, c->ip);
	}
#undef JUMP
}

void v30_reset(v30 *c)
{
	if (!s_parity[0])
		for (int v = 0; v < 256; v++)
			s_parity[v] = (uint8_t)((__builtin_popcount(v) & 1) ? 0 : F_PF);
	memset(&c->r, 0, sizeof c->r);
	c->sr[ES] = 0;
	c->sr[CS] = 0xFFFF;
	c->sr[SS] = 0;
	c->sr[DS] = 0;
	c->ip = 0;
	c->f = 0;
	c->halted = 0;
	c->no_irq = 0;
	c->cyc = 0;
}
