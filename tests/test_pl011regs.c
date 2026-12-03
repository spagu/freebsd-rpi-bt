/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 The freebsd-rpi-bt authors
 *
 * Host tests of driver/pl011regs.c: baud from the divisor, findings from a
 * register snapshot, the text the diagnostic module prints.
 */

#include <stdio.h>
#include <string.h>

#include "pl011regs.h"
#include "testlib.h"

/* What FreeBSD's uart_pl011_param() leaves after an open at 115200. */
static struct pl011Regs
opened(void)
{
	struct pl011Regs r;

	memset(&r, 0, sizeof(r));
	r.cr = PL011_CR_RXE | PL011_CR_TXE | PL011_CR_UARTEN;
	r.lcrh = (3u << PL011_LCRH_WLEN_SHIFT) | PL011_LCRH_FEN;
	r.ibrd = 26;
	r.fbrd = 2;
	r.fr = PL011_FR_TXFE | PL011_FR_RXFE;
	r.ifls = 0x19;
	r.imsc = 0x70;
	r.rclk = 48000000;
	return (r);
}

static void
testBaud(void)
{
	struct pl011Regs r = opened();

	CHECK_EQ(pl011Baud(&r), 48000000ull * 4 / (26 * 64 + 2));
	r.ibrd = 1;
	r.fbrd = 0;
	CHECK_EQ(pl011Baud(&r), 3000000);
	/* Bits above the fields are reserved and ignored. */
	r.ibrd = 0xffff0001;
	r.fbrd = 0xffffffc0;
	CHECK_EQ(pl011Baud(&r), 3000000);
	r.ibrd = 0;
	r.fbrd = 0;
	CHECK_EQ(pl011Baud(&r), 0);
	r = opened();
	r.rclk = 0;
	CHECK_EQ(pl011Baud(&r), 0);
	/* No overflow at the largest clock and the smallest divisor. */
	r.rclk = 0xffffffffu;
	r.ibrd = 0;
	r.fbrd = 1;
	CHECK_EQ(pl011Baud(&r), 0xffffffffu);
}

static void
testFindings(void)
{
	struct pl011Regs r = opened();

	/* A port FreeBSD opened with a baud clock: RTS is the only remark. */
	CHECK_EQ(pl011Findings(&r), PL011_F_RTSOFF);
	r.cr |= PL011_CR_RTS;
	CHECK_EQ(pl011Findings(&r), 0);
	r.cr = PL011_CR_RTSEN;
	CHECK_EQ(pl011Findings(&r), PL011_F_DISABLED | PL011_F_NOTX |
	    PL011_F_NORX);

	/* The state of the overlay-less run: no clock, no divisor. */
	r = opened();
	r.rclk = 0;
	r.ibrd = 0;
	r.fbrd = 0;
	r.fr = PL011_FR_BUSY | PL011_FR_RXFE;
	CHECK_EQ(pl011Findings(&r), PL011_F_NORCLK | PL011_F_NODIV |
	    PL011_F_TXPEND | PL011_F_RTSOFF);

	r = opened();
	r.cr |= PL011_CR_LBE | PL011_CR_CTSEN | PL011_CR_RTSEN;
	r.lcrh |= PL011_LCRH_BRK;
	CHECK_EQ(pl011Findings(&r), PL011_F_LOOP | PL011_F_BREAK |
	    PL011_F_CTSHOLD);
	r.fr |= PL011_FR_CTS;
	CHECK_EQ(pl011Findings(&r), PL011_F_LOOP | PL011_F_BREAK);
}

static void
testNames(void)
{
	static const char *const want[PL011_F_COUNT] = {
		"norclk", "disabled", "notx", "norx", "nodiv", "loopback",
		"break", "ctshold", "txpend", "rtsoff"
	};
	int i;

	for (i = 0; i < PL011_F_COUNT; i++)
		CHECK_STR(pl011FindingName(i), want[i]);
	CHECK_STR(pl011FindingName(-1), "?");
	CHECK_STR(pl011FindingName(PL011_F_COUNT), "?");
}

static void
testFormat(void)
{
	struct pl011Regs r = opened();
	char buf[512];
	int n;

	n = pl011Format(&r, buf, sizeof(buf));
	CHECK_STR(buf,
	    "cr=0x0301 uarten=1 txe=1 rxe=1 lbe=0 rts=0 rtsen=0 ctsen=0\n"
	    "lcrh=0x70 wlen=8 fen=1 stp2=0 pen=0 brk=0\n"
	    "ibrd=26 fbrd=2 rclk=48000000 baud=115246\n"
	    "fr=0x90 cts=0 busy=0 rxfe=1 txff=0 rxff=0 txfe=1\n"
	    "ifls=0x19 imsc=0x070 ris=0x000\n"
	    "findings=rtsoff\n");
	CHECK_EQ(n, (int)strlen(buf));

	r.cr = PL011_CR_RTS | PL011_CR_UARTEN | PL011_CR_TXE | PL011_CR_RXE;
	r.lcrh = PL011_LCRH_STP2 | PL011_LCRH_PEN;
	r.fr = 0x7f;
	n = pl011Format(&r, buf, sizeof(buf));
	CHECK(strstr(buf, "rts=1 rtsen=0") != NULL);
	CHECK(strstr(buf, "wlen=5 fen=0 stp2=1 pen=1 brk=0") != NULL);
	CHECK(strstr(buf, "cts=1 busy=1 rxfe=1 txff=1 rxff=1 txfe=0") != NULL);
	CHECK(strstr(buf, "findings=txpend\n") != NULL);
	CHECK_EQ(n, (int)strlen(buf));

	r.cr = 0;
	r.rclk = 0;
	r.ibrd = 0;
	r.fr = PL011_FR_TXFE;
	pl011Format(&r, buf, sizeof(buf));
	CHECK(strstr(buf, "findings=norclk,disabled,notx,norx,nodiv,rtsoff\n")
	    != NULL);
	CHECK(strstr(buf, "baud=0\n") != NULL);

	r = opened();
	r.cr |= PL011_CR_RTS;
	pl011Format(&r, buf, sizeof(buf));
	CHECK(strstr(buf, "findings=none\n") != NULL);
}

static void
testFormatShort(void)
{
	struct pl011Regs r = opened();
	char buf[512];
	size_t full, cut;

	full = (size_t)pl011Format(&r, buf, sizeof(buf));
	/* Every size short of the text plus its NUL fails, terminated. */
	for (cut = 1; cut <= full; cut++) {
		memset(buf, 'x', sizeof(buf));
		CHECK_EQ(pl011Format(&r, buf, cut), -1);
		CHECK_EQ(strlen(buf), cut - 1);
	}
	CHECK_EQ(pl011Format(&r, buf, full + 1), (int)full);
	CHECK_EQ(pl011Format(&r, NULL, 0), -1);
	CHECK_EQ(pl011Format(&r, buf, 0), -1);
}

static void
testFormatFw(void)
{
	struct pl011Fw fw;
	char buf[256];
	int n;

	memset(&fw, 0, sizeof(fw));
	fw.power = 1;
	fw.clockState = 1;
	fw.rate = 48000000;
	n = pl011FormatFw(&fw, buf, sizeof(buf));
	CHECK_STR(buf,
	    "fw.power=0x1 on=1 missing=0\n"
	    "fw.clock=0x1 on=1 missing=0\n"
	    "fw.rate=48000000\n");
	CHECK_EQ(n, (int)strlen(buf));

	fw.power = 2;
	fw.clockState = 0;
	pl011FormatFw(&fw, buf, sizeof(buf));
	CHECK(strstr(buf, "fw.power=0x2 on=0 missing=1\n") != NULL);
	CHECK(strstr(buf, "fw.clock=0x0 on=0 missing=0\n") != NULL);

	fw.powerErr = 6;
	fw.clockErr = 5;
	fw.rateErr = 6;
	n = pl011FormatFw(&fw, buf, sizeof(buf));
	CHECK_STR(buf, "fw.power=error 6\nfw.clock=error 5\nfw.rate=error 6\n");
	CHECK_EQ(n, (int)strlen(buf));

	CHECK_EQ(pl011FormatFw(&fw, buf, 5), -1);
	CHECK_STR(buf, "fw.p");
	CHECK_EQ(pl011FormatFw(&fw, buf, 0), -1);
}

/* rpibtuart.c sizes its buffer at 512 on the promise of under 400 bytes. */
static void
testLongest(void)
{
	struct pl011Regs r;
	struct pl011Fw fw;
	char buf[1024];
	int n;

	memset(&r, 0xff, sizeof(r));
	r.fr = 0;			/* txpend */
	r.cr = 0xffffffffu & ~(PL011_CR_UARTEN | PL011_CR_TXE |
	    PL011_CR_RXE | PL011_CR_RTS | PL011_CR_RTSEN);
	r.ibrd = 0xffff0000u;		/* nodiv, fields wide elsewhere */
	n = pl011Format(&r, buf, sizeof(buf));
	CHECK(n > 0 && n < 400);
	r.rclk = 0;
	n = pl011Format(&r, buf, sizeof(buf));
	CHECK(n > 0 && n < 400);
	CHECK(strstr(buf, "findings=norclk,disabled,notx,norx,nodiv,loopback,"
	    "break,ctshold,txpend,rtsoff\n") != NULL);

	memset(&fw, 0, sizeof(fw));
	fw.powerErr = fw.clockErr = fw.rateErr = -2147483647 - 1;
	n = pl011FormatFw(&fw, buf, sizeof(buf));
	CHECK(n > 0 && n < 400);
	memset(&fw, 0, sizeof(fw));
	fw.power = fw.clockState = fw.rate = 0xffffffffu;
	n = pl011FormatFw(&fw, buf, sizeof(buf));
	CHECK(n > 0 && n < 400);
}

int
main(void)
{
	testLongest();
	testBaud();
	testFindings();
	testNames();
	testFormat();
	testFormatShort();
	testFormatFw();
	return (testDone("test_pl011regs"));
}
