/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 The freebsd-rpi-bt authors
 *
 * Host tests of driver/auxmu.c: board match, the rpibtaux verdicts, the
 * register values it writes, and the mini UART baud arithmetic against the
 * formula of the BCM2835 ARM Peripherals manual, section 2.2.1.
 */

#include <errno.h>
#include <stdio.h>
#include <string.h>

#include "auxmu.h"
#include "testlib.h"

static void
testBoard(void)
{
	static const char zero2w[] = "raspberrypi,model-zero-2-w\0brcm,bcm2837";
	static const char pi4[] = "raspberrypi,4-model-b\0brcm,bcm2711";
	static const char pi5[] = "raspberrypi,5-model-b\0brcm,bcm2712";
	static const char prefix[] = "brcm,bcm28370";

	CHECK_EQ(auxMuBoardMatch(zero2w, sizeof(zero2w)), 1);
	CHECK_EQ(auxMuBoardMatch(pi4, sizeof(pi4)), 1);
	CHECK_EQ(auxMuBoardMatch(pi5, sizeof(pi5)), 0);
	/* A longer string that starts with a known one is another SoC. */
	CHECK_EQ(auxMuBoardMatch(prefix, sizeof(prefix)), 0);
	/* Without the final NUL, and cut inside the second string. */
	CHECK_EQ(auxMuBoardMatch(zero2w, sizeof(zero2w) - 1), 1);
	CHECK_EQ(auxMuBoardMatch(zero2w, sizeof(zero2w) - 2), 0);
	CHECK_EQ(auxMuBoardMatch(zero2w, 0), 0);
}

static void
testDecide(void)
{
	struct auxMuFacts f;

	memset(&f, 0, sizeof(f));
	CHECK_EQ(auxMuDecide(&f), auxMuLate);
	f.cold = 1;
	CHECK_EQ(auxMuDecide(&f), auxMuNoBoard);
	f.boardOk = 1;
	CHECK_EQ(auxMuDecide(&f), auxMuNoNode);
	f.nodeFound = 1;
	CHECK_EQ(auxMuDecide(&f), auxMuNoAux);
	f.auxFound = 1;
	/* Mode 0 reads whatever the node's state. */
	CHECK_EQ(auxMuDecide(&f), auxMuReport);
	f.isConsole = 1;
	CHECK_EQ(auxMuDecide(&f), auxMuReport);
	f.mode = 3;
	CHECK_EQ(auxMuDecide(&f), auxMuBadMode);
	f.mode = -1;
	CHECK_EQ(auxMuDecide(&f), auxMuBadMode);
	f.mode = auxMuModeQuiet;
	CHECK_EQ(auxMuDecide(&f), auxMuNodeOff);
	f.nodeOkay = 1;
	CHECK_EQ(auxMuDecide(&f), auxMuConsole);
	f.isConsole = 0;
	CHECK_EQ(auxMuDecide(&f), auxMuQuiet);
	f.mode = auxMuModeEnable;
	CHECK_EQ(auxMuDecide(&f), auxMuEnableQuiet);
}

static void
testVerdicts(void)
{
	int v;

	for (v = auxMuLate; v <= auxMuEnableQuiet; v++) {
		CHECK_EQ(auxMuVerdictReads(v), v >= auxMuReport);
		CHECK_EQ(auxMuVerdictWrites(v),
		    v == auxMuQuiet || v == auxMuEnableQuiet);
		CHECK(strcmp(auxMuVerdictText(v), "?") != 0);
	}
	CHECK_STR(auxMuVerdictText(auxMuLate), "late");
	CHECK_STR(auxMuVerdictText(auxMuNoAux), "noaux");
	CHECK_STR(auxMuVerdictText(auxMuEnableQuiet), "enable+quiet");
	CHECK_STR(auxMuVerdictText((enum auxMuVerdict)99), "?");
}

static void
testRegisters(void)
{

	/* SPI bits kept, reserved bits cleared, mini UART bit set. */
	CHECK_EQ(auxMuEnablesWith(0x0), 0x1);
	CHECK_EQ(auxMuEnablesWith(0x6), 0x7);
	CHECK_EQ(auxMuEnablesWith(0xfffffff8u), 0x1);
	/* Receiver off, transmitter and flow bits kept, reserved cleared. */
	CHECK_EQ(auxMuCntlQuiet(0x3), 0x2);
	CHECK_EQ(auxMuCntlQuiet(0xff), 0xfe);
	CHECK_EQ(auxMuCntlQuiet(0xffffff01u), 0x0);
}

static void
testBaud(void)
{

	/* Section 2.2.1: register 0 at 250 MHz is 31.25 Mbaud. */
	CHECK_EQ(auxMuRate(AUXMU_CLOCK, 0), 31250000);
	CHECK_EQ(auxMuRate(AUXMU_CLOCK, 270), 115313);
	/* Lowest rate: 476 baud; bits above 15 are not part of the register. */
	CHECK_EQ(auxMuRate(AUXMU_CLOCK, 0xffff), 476);
	CHECK_EQ(auxMuRate(AUXMU_CLOCK, 0x10000), 31250000);
	/* uart_mu: 250 MHz / (8 * speed), truncated, no - 1. */
	CHECK_EQ(auxMuDivisor(AUXMU_CLOCK, 115200), 271);
	CHECK_EQ(auxMuDivisor(AUXMU_CLOCK, 460800), 67);
	CHECK_EQ(auxMuDivisor(AUXMU_CLOCK, 3000000), 10);
	CHECK_EQ(auxMuDivisor(AUXMU_CLOCK, 0), 0);
	CHECK_EQ(auxMuDivisor(AUXMU_CLOCK, 300), 104166 & 0xffff);
	/* Errors in thousandths, rounded up. */
	CHECK_EQ(auxMuErrorPermille(AUXMU_CLOCK, 115200), 3);
	CHECK_EQ(auxMuErrorPermille(AUXMU_CLOCK, 460800), 3);
	CHECK_EQ(auxMuErrorPermille(AUXMU_CLOCK, 921600), 3);
	CHECK_EQ(auxMuErrorPermille(AUXMU_CLOCK, 1500000), 8);
	CHECK_EQ(auxMuErrorPermille(AUXMU_CLOCK, 1000000), 24);
	CHECK_EQ(auxMuErrorPermille(AUXMU_CLOCK, 3000000), 54);
	CHECK_EQ(auxMuErrorPermille(AUXMU_CLOCK, 0), 1000);
	/* Faster than the clock allows: register 0, rate below the speed. */
	CHECK_EQ(auxMuErrorPermille(AUXMU_CLOCK, 40000000), 219);
	/* Below 477 baud the divisor wraps at 16 bits: far too fast. */
	CHECK_EQ(auxMuErrorPermille(AUXMU_CLOCK, 300), 1694);
}

/* The quiet request: value first, then unit, system device, tty state. */
static void
testQuietDecide(void)
{
	struct auxMuQuietFacts f;

	memset(&f, 0, sizeof(f));
	CHECK_EQ(auxMuQuietDecide(&f), auxMuQuietNone);
	f.value = 2;
	CHECK_EQ(auxMuQuietDecide(&f), auxMuQuietBadValue);
	f.value = -1;
	CHECK_EQ(auxMuQuietDecide(&f), auxMuQuietBadValue);
	f.value = 1;
	CHECK_EQ(auxMuQuietDecide(&f), auxMuQuietNoUnit);
	f.unitFound = 1;
	f.sysdev = 1;
	f.ttyBusy = 1;
	CHECK_EQ(auxMuQuietDecide(&f), auxMuQuietSysdev);
	f.sysdev = 0;
	CHECK_EQ(auxMuQuietDecide(&f), auxMuQuietBusy);
	f.ttyBusy = 0;
	CHECK_EQ(auxMuQuietDecide(&f), auxMuQuietGo);
	/* 0 never looks further, whatever the unit. */
	f.value = 0;
	f.ttyBusy = 1;
	CHECK_EQ(auxMuQuietDecide(&f), auxMuQuietNone);
}

static void
testQuietErrno(void)
{

	CHECK_EQ(auxMuQuietErrno(auxMuQuietNone), 0);
	CHECK_EQ(auxMuQuietErrno(auxMuQuietGo), 0);
	CHECK_EQ(auxMuQuietErrno(auxMuQuietBadValue), EINVAL);
	CHECK_EQ(auxMuQuietErrno(auxMuQuietNoUnit), ENXIO);
	CHECK_EQ(auxMuQuietErrno(auxMuQuietSysdev), EBUSY);
	CHECK_EQ(auxMuQuietErrno(auxMuQuietBusy), EBUSY);
	CHECK_EQ(auxMuQuietErrno((enum auxMuQuietVerdict)99), EINVAL);
}

int
main(void)
{

	testBoard();
	testDecide();
	testVerdicts();
	testRegisters();
	testBaud();
	testQuietDecide();
	testQuietErrno();
	return (testDone("test_auxmu"));
}
