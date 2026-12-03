/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 The freebsd-rpi-bt authors
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions
 * are met:
 * 1. Redistributions of source code must retain the above copyright
 *    notice, this list of conditions and the following disclaimer.
 * 2. Redistributions in binary form must reproduce the above copyright
 *    notice, this list of conditions and the following disclaimer in the
 *    documentation and/or other materials provided with the distribution.
 *
 * THIS SOFTWARE IS PROVIDED BY THE AUTHORS AND CONTRIBUTORS ``AS IS'' AND
 * ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
 * IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE
 * ARE DISCLAIMED.  IN NO EVENT SHALL THE AUTHORS OR CONTRIBUTORS BE LIABLE
 * FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL
 * DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS
 * OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION)
 * HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT
 * LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY
 * OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF
 * SUCH DAMAGE.
 */

/*
 * PL011 register snapshot decoder: what a set of register values means for
 * transmission.  The rules follow the register descriptions of the BCM2835
 * ARM Peripherals manual, section 13; see pl011regs.h.
 */

#ifdef _KERNEL
#include <sys/param.h>
#include <sys/systm.h>
#include <machine/stdarg.h>
#else
#include <stdarg.h>
#include <stdio.h>
#endif

#include "pl011regs.h"

static const char *const findingNames[PL011_F_COUNT] = {
	"norclk", "disabled", "notx", "norx", "nodiv", "loopback", "break",
	"ctshold", "txpend", "rtsoff"
};

/* Output buffer that remembers whether anything did not fit. */
struct pl011Out {
	char *buf;
	size_t size, len;
	int full;
};

static void
outAdd(struct pl011Out *o, const char *fmt, ...)
{
	va_list ap;
	int n;

	if (o->full)
		return;
	va_start(ap, fmt);
	n = vsnprintf(o->buf + o->len, o->size - o->len, fmt, ap);
	va_end(ap);
	if (n < 0 || (size_t)n >= o->size - o->len) {
		o->full = 1;
		return;
	}
	o->len += (size_t)n;
}

/* Start o on buf; 0 when there is room for at least the NUL. */
static int
outInit(struct pl011Out *o, char *buf, size_t size)
{
	o->buf = buf;
	o->size = size;
	o->len = 0;
	o->full = 0;
	if (buf == NULL || size == 0)
		return (-1);
	buf[0] = '\0';
	return (0);
}

static int
outEnd(const struct pl011Out *o)
{
	return (o->full ? -1 : (int)o->len);
}

static unsigned
bit(uint32_t v, uint32_t mask)
{
	return ((v & mask) != 0);
}

/* Line speed the divisor gives on rclk; 0 when either is unknown. */
uint32_t
pl011Baud(const struct pl011Regs *r)
{
	uint64_t div, baud;

	div = ((uint64_t)(r->ibrd & PL011_IBRD_MASK) << 6) |
	    (r->fbrd & PL011_FBRD_MASK);
	if (r->rclk == 0 || div == 0)
		return (0);
	baud = (uint64_t)r->rclk * 4 / div;
	return (baud > 0xffffffffu ? 0xffffffffu : (uint32_t)baud);
}

/* Every reason in the snapshot why bytes may not leave or arrive. */
uint32_t
pl011Findings(const struct pl011Regs *r)
{
	uint32_t f;

	f = 0;
	if (r->rclk == 0)
		f |= PL011_F_NORCLK;
	if (!bit(r->cr, PL011_CR_UARTEN))
		f |= PL011_F_DISABLED;
	if (!bit(r->cr, PL011_CR_TXE))
		f |= PL011_F_NOTX;
	if (!bit(r->cr, PL011_CR_RXE))
		f |= PL011_F_NORX;
	if ((r->ibrd & PL011_IBRD_MASK) == 0)
		f |= PL011_F_NODIV;
	if (bit(r->cr, PL011_CR_LBE))
		f |= PL011_F_LOOP;
	if (bit(r->lcrh, PL011_LCRH_BRK))
		f |= PL011_F_BREAK;
	if (bit(r->cr, PL011_CR_CTSEN) && !bit(r->fr, PL011_FR_CTS))
		f |= PL011_F_CTSHOLD;
	if (!bit(r->fr, PL011_FR_TXFE))
		f |= PL011_F_TXPEND;
	if (!bit(r->cr, PL011_CR_RTSEN) && !bit(r->cr, PL011_CR_RTS))
		f |= PL011_F_RTSOFF;
	return (f);
}

const char *
pl011FindingName(int bitNo)
{
	if (bitNo < 0 || bitNo >= PL011_F_COUNT)
		return ("?");
	return (findingNames[bitNo]);
}

/*
 * The snapshot as key=value lines, last line "findings=" with the names of
 * pl011Findings() or "none".  Returns the length, or -1 if buf is too small
 * (buf then holds what fitted, NUL-terminated).
 */
int
pl011Format(const struct pl011Regs *r, char *buf, size_t size)
{
	struct pl011Out o;
	uint32_t f;
	int i, first;

	if (outInit(&o, buf, size) != 0)
		return (-1);
	outAdd(&o, "cr=0x%04x uarten=%u txe=%u rxe=%u lbe=%u rts=%u "
	    "rtsen=%u ctsen=%u\n", (unsigned)r->cr,
	    bit(r->cr, PL011_CR_UARTEN), bit(r->cr, PL011_CR_TXE),
	    bit(r->cr, PL011_CR_RXE), bit(r->cr, PL011_CR_LBE),
	    bit(r->cr, PL011_CR_RTS), bit(r->cr, PL011_CR_RTSEN),
	    bit(r->cr, PL011_CR_CTSEN));
	outAdd(&o, "lcrh=0x%02x wlen=%u fen=%u stp2=%u pen=%u brk=%u\n",
	    (unsigned)r->lcrh, 5 + ((r->lcrh >> PL011_LCRH_WLEN_SHIFT) & 3),
	    bit(r->lcrh, PL011_LCRH_FEN), bit(r->lcrh, PL011_LCRH_STP2),
	    bit(r->lcrh, PL011_LCRH_PEN), bit(r->lcrh, PL011_LCRH_BRK));
	outAdd(&o, "ibrd=%u fbrd=%u rclk=%u baud=%u\n",
	    (unsigned)(r->ibrd & PL011_IBRD_MASK),
	    (unsigned)(r->fbrd & PL011_FBRD_MASK), (unsigned)r->rclk,
	    (unsigned)pl011Baud(r));
	outAdd(&o, "fr=0x%02x cts=%u busy=%u rxfe=%u txff=%u rxff=%u "
	    "txfe=%u\n", (unsigned)r->fr, bit(r->fr, PL011_FR_CTS),
	    bit(r->fr, PL011_FR_BUSY), bit(r->fr, PL011_FR_RXFE),
	    bit(r->fr, PL011_FR_TXFF), bit(r->fr, PL011_FR_RXFF),
	    bit(r->fr, PL011_FR_TXFE));
	outAdd(&o, "ifls=0x%02x imsc=0x%03x ris=0x%03x\n", (unsigned)r->ifls,
	    (unsigned)r->imsc, (unsigned)r->ris);
	outAdd(&o, "findings=");
	f = pl011Findings(r);
	first = 1;
	for (i = 0; i < PL011_F_COUNT; i++) {
		if ((f & (1u << i)) == 0)
			continue;
		outAdd(&o, "%s%s", first ? "" : ",", findingNames[i]);
		first = 0;
	}
	outAdd(&o, "%s\n", first ? "none" : "");
	return (outEnd(&o));
}

/* One "fw.<name>=" line: the value, or the error of the mailbox call. */
static void
fwLine(struct pl011Out *o, const char *name, int err, uint32_t state)
{
	if (err != 0)
		outAdd(o, "fw.%s=error %d\n", name, err);
	else
		outAdd(o, "fw.%s=0x%x on=%u missing=%u\n", name,
		    (unsigned)state, bit(state, 1u << 0), bit(state, 1u << 1));
}

/*
 * The firmware's power state and clock of the UART as three lines.  State
 * bits (firmware mailbox property interface): 0 on, 1 does not exist.
 */
int
pl011FormatFw(const struct pl011Fw *fw, char *buf, size_t size)
{
	struct pl011Out o;

	if (outInit(&o, buf, size) != 0)
		return (-1);
	fwLine(&o, "power", fw->powerErr, fw->power);
	fwLine(&o, "clock", fw->clockErr, fw->clockState);
	if (fw->rateErr != 0)
		outAdd(&o, "fw.rate=error %d\n", fw->rateErr);
	else
		outAdd(&o, "fw.rate=%u\n", (unsigned)fw->rate);
	return (outEnd(&o));
}
