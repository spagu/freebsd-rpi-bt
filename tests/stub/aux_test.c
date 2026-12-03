/*
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 The freebsd-rpi-bt authors
 *
 * Test program of driver/rpibtaux/rpibtaux.c against the rpibtaux shim
 * (auxk/auxshimapi.h: logic only, not kernel correctness).  Each case sets
 * up one board state, runs the module's load event and checks the log line,
 * the register file and that every mapping was released.  The quiet cases
 * call the hw.rpibtaux.quiet handler against fake uart(4) units and check
 * that every write is made under the topology, tty and spin locks and that
 * none is left held.
 */

#include <errno.h>

#include "../testlib.h"
#include "auxk/auxshimapi.h"

/* Load with mode (-1: no tunable); the event result. */
static int
load(int mode)
{

	auxShim.modeSet = mode >= 0;
	auxShim.mode = mode;
	return (auxShimEvent(0));
}

static int
logHas(const char *s)
{

	return (strstr(auxShim.log, s) != NULL);
}

/* Every mapping released, one line printed. */
static void
checkClean(void)
{

	CHECK_EQ(auxShim.maps, auxShim.unmaps);
	CHECK_EQ(auxShim.lines, 1);
}

/* Without the tunable: mode 0, registers read and printed, none written. */
static void
testReport(void)
{

	auxShimReset();
	CHECK_EQ(load(-1), 0);
	CHECK(logHas("rpibtaux: verdict=report mode=0 irq=0x0/0x0 "
	    "enables=0x1/0x1 ier=0x0 cntl=0x3/0x3 "
	    "stat=0x80301/0x80301 baud=0 rate=31250000\n"));
	CHECK_EQ(auxShim.writes, 0);
	CHECK_EQ(auxShim.maps, 2);
	checkClean();
}

/* Mode 1: receiver off, RX FIFO cleared, SPI bits and TX untouched. */
static void
testQuiet(void)
{

	auxShimReset();
	auxShim.aux[1] = 0x7;
	auxShim.mu[10] = 270;
	CHECK_EQ(load(1), 0);
	CHECK(logHas("verdict=quiet mode=1 "));
	CHECK(logHas("enables=0x7/0x7 "));
	CHECK(logHas("cntl=0x3/0x2 stat=0x80301/0x300 baud=270 rate=115313\n"));
	CHECK_EQ(auxShim.mu[8], 0x2);
	CHECK_EQ(auxShim.aux[1], 0x7);
	CHECK_EQ(auxShim.writes, 2);
	checkClean();

	/* Enable bit clear: the registers ignore writes, none is made. */
	auxShimReset();
	auxShim.aux[1] = 0x0;
	CHECK_EQ(load(1), 0);
	CHECK(logHas("verdict=quiet mode=1 irq=0x0/0x0 enables=0x0/0x0 "
	    "ier=0x0 cntl=0x0/0x0 stat=0x0/0x0"));
	CHECK_EQ(auxShim.writes, 0);
	checkClean();
}

/* Mode 2: the enable bit set first when clear, SPI bits kept. */
static void
testEnable(void)
{

	auxShimReset();
	auxShim.aux[1] = 0x6;
	CHECK_EQ(load(2), 0);
	CHECK(logHas("verdict=enable+quiet mode=2 "));
	CHECK(logHas("enables=0x6/0x7 ier=0x0 cntl=0x0/0x2 "));
	CHECK_EQ(auxShim.aux[1], 0x7);
	CHECK_EQ(auxShim.writes, 3);
	checkClean();

	/* Already enabled: no write to AUX_ENABLES. */
	auxShimReset();
	CHECK_EQ(load(2), 0);
	CHECK(logHas("enables=0x1/0x1 ier=0x0 cntl=0x3/0x2 "));
	CHECK_EQ(auxShim.writes, 2);
	checkClean();
}

/* Verdicts that touch nothing at all: no mapping, a short line. */
static void
testRefusals(void)
{
	static const char pi5[] = "raspberrypi,5-model-b\0brcm,bcm2712";

	auxShimReset();
	auxShim.cold = 0;
	CHECK_EQ(load(1), 0);
	CHECK(logHas("rpibtaux: verdict=late mode=1\n"));
	CHECK_EQ(auxShim.maps, 0);
	checkClean();

	auxShimReset();
	auxShim.rootCompat = pi5;
	auxShim.rootCompatLen = sizeof(pi5);
	CHECK_EQ(load(1), 0);
	CHECK(logHas("rpibtaux: verdict=board mode=1\n"));
	CHECK_EQ(auxShim.maps, 0);

	auxShimReset();
	auxShim.rootCompat = NULL;
	CHECK_EQ(load(1), 0);
	CHECK(logHas("verdict=board"));

	auxShimReset();
	auxShim.hasMu = 0;
	CHECK_EQ(load(1), 0);
	CHECK(logHas("rpibtaux: verdict=nonode mode=1\n"));

	auxShimReset();
	auxShim.hasAux = 0;
	CHECK_EQ(load(1), 0);
	CHECK(logHas("rpibtaux: verdict=noaux mode=1\n"));
	CHECK_EQ(auxShim.maps, 0);
	CHECK_EQ(auxShim.writes, 0);
}

/* Verdicts that read but never write. */
static void
testReadOnly(void)
{

	auxShimReset();
	CHECK_EQ(load(7), 0);
	CHECK(logHas("verdict=badmode mode=7 "));
	CHECK_EQ(auxShim.writes, 0);
	checkClean();

	auxShimReset();
	auxShim.muOkay = 0;
	CHECK_EQ(load(1), 0);
	CHECK(logHas("verdict=disabled mode=1 "));
	CHECK_EQ(auxShim.writes, 0);
	checkClean();

	auxShimReset();
	auxShim.serial0 = shimNodeMu;
	CHECK_EQ(load(1), 0);
	CHECK(logHas("verdict=console "));
	CHECK_EQ(auxShim.writes, 0);
	CHECK_EQ(auxShim.mu[8], 0x3);
}

/* The console as uart(4) finds it: environment, /chosen, serial0. */
static void
testConsole(void)
{

	auxShimReset();
	auxShim.envUartConsole = 1;
	CHECK_EQ(load(1), 0);
	CHECK(logHas("verdict=console "));

	auxShimReset();
	auxShim.envFdtConsole = 1;
	CHECK_EQ(load(1), 0);
	CHECK(logHas("verdict=console "));

	auxShimReset();
	auxShim.chosenProp = "stdout-path";
	auxShim.chosenValue = "/soc/serial@7e215040:115200n8";
	CHECK_EQ(load(1), 0);
	CHECK(logHas("verdict=console "));

	/* /chosen names the PL011: the mini UART is free, serial0 unread. */
	auxShimReset();
	auxShim.chosenProp = "stdin";
	auxShim.chosenValue = "/soc/serial@7e201000";
	auxShim.serial0 = shimNodeMu;
	CHECK_EQ(load(1), 0);
	CHECK(logHas("verdict=quiet "));

	/* A property that names no node: assume the console. */
	auxShimReset();
	auxShim.chosenProp = "stdout";
	auxShim.chosenValue = "/nowhere";
	CHECK_EQ(load(1), 0);
	CHECK(logHas("verdict=console "));

	/* No /chosen at all: serial0 alone decides. */
	auxShimReset();
	auxShim.hasChosen = 0;
	CHECK_EQ(load(1), 0);
	CHECK(logHas("verdict=quiet "));
	auxShimReset();
	auxShim.hasChosen = 0;
	auxShim.serial0 = shimNodeMu;
	CHECK_EQ(load(1), 0);
	CHECK(logHas("verdict=console "));
}

/* A node that cannot be mapped: nothing touched, the other one released. */
static void
testMapFailure(void)
{

	auxShimReset();
	auxShim.failMapAux = 1;
	CHECK_EQ(load(1), 0);
	CHECK(logHas("rpibtaux: verdict=nomap mode=1\n"));
	CHECK_EQ(auxShim.maps, 0);
	CHECK_EQ(auxShim.writes, 0);
	checkClean();

	auxShimReset();
	auxShim.failMapMu = 1;
	CHECK_EQ(load(1), 0);
	CHECK(logHas("rpibtaux: verdict=nomap mode=1\n"));
	CHECK_EQ(auxShim.maps, 1);
	CHECK_EQ(auxShim.writes, 0);
	checkClean();
}

/* Unload holds nothing and changes nothing; other events are refused. */
static void
testOtherEvents(void)
{

	auxShimReset();
	CHECK_EQ(auxShimEvent(1), 0);
	CHECK_EQ(auxShimEvent(2), EOPNOTSUPP);
	CHECK_EQ(auxShim.lines, 0);
	CHECK_EQ(auxShim.maps, 0);
	CHECK_EQ(auxShim.writes, 0);
}

/* A board after boot: kernel running, mini UART receiving, tty closed. */
static void
quietReset(void)
{

	auxShimReset();
	auxShim.cold = 0;
}

/* No lock left held, every mini UART write under all three. */
static void
checkLocks(void)
{

	CHECK_EQ(auxShim.topoDepth, 0);
	CHECK_EQ(auxShim.ttyDepth, 0);
	CHECK_EQ(auxShim.spinDepth, 0);
	CHECK_EQ(auxShim.unlockedWrites, 0);
}

/* hw.rpibtaux.quiet: a read gives 0 and touches nothing. */
static void
testQuietRead(void)
{

	quietReset();
	CHECK_EQ(auxShimQuiet(0, 0), 0);
	CHECK_EQ(auxShim.quietRead, 0);
	CHECK_EQ(auxShim.writes, 0);
	CHECK_EQ(auxShim.lines, 0);

	/* The sysctl layer's own error is returned as it is. */
	quietReset();
	auxShim.sysctlError = EFAULT;
	CHECK_EQ(auxShimQuiet(1, 1), EFAULT);
	CHECK_EQ(auxShim.writes, 0);
	checkLocks();
}

/* 1 on a closed tty: receiver off, RX FIFO cleared, one line. */
static void
testQuietGo(void)
{

	quietReset();
	CHECK_EQ(auxShimQuiet(1, 1), 0);
	CHECK_EQ(auxShim.mu[8], 0x2);
	CHECK_EQ(auxShim.mu[9], 0x300);
	CHECK_EQ(auxShim.writes, 2);
	CHECK(logHas("rpibtaux: quiet cntl=0x3/0x2\n"));
	CHECK_EQ(auxShim.lines, 1);
	CHECK_EQ(auxShim.maps, 0);
	checkLocks();

	/* The mini UART after the PL011 and a gap in the unit numbers. */
	quietReset();
	auxShim.maxUnit = 4;
	auxShim.absentUnit = 1;
	auxShim.detachedUnit = 2;
	auxShim.muUnit = 3;
	CHECK_EQ(auxShimQuiet(1, 1), 0);
	CHECK_EQ(auxShim.mu[8], 0x2);
	checkLocks();
}

/* Refusals: nothing written, the error of auxMuQuietErrno(). */
static void
testQuietRefused(void)
{

	quietReset();
	CHECK_EQ(auxShimQuiet(1, 0), 0);
	CHECK_EQ(auxShimQuiet(1, 2), EINVAL);
	CHECK_EQ(auxShim.writes, 0);
	CHECK_EQ(auxShim.lines, 0);
	checkLocks();

	quietReset();
	auxShim.noDevclass = 1;
	CHECK_EQ(auxShimQuiet(1, 1), ENXIO);

	quietReset();
	auxShim.muUnit = -1;
	CHECK_EQ(auxShimQuiet(1, 1), ENXIO);

	quietReset();
	auxShim.detachedUnit = 1;
	CHECK_EQ(auxShimQuiet(1, 1), ENXIO);

	quietReset();
	auxShim.muNoTty = 1;
	CHECK_EQ(auxShimQuiet(1, 1), ENXIO);
	CHECK_EQ(auxShim.writes, 0);
	checkLocks();

	quietReset();
	auxShim.muSysdev = 1;
	CHECK_EQ(auxShimQuiet(1, 1), EBUSY);

	quietReset();
	auxShim.muOpened = 1;
	CHECK_EQ(auxShimQuiet(1, 1), EBUSY);

	quietReset();
	auxShim.muLeaving = 1;
	CHECK_EQ(auxShimQuiet(1, 1), EBUSY);

	quietReset();
	auxShim.muTtyFlags = 0x10;		/* TF_OPENED_OUT: cuau open */
	CHECK_EQ(auxShimQuiet(1, 1), EBUSY);

	quietReset();
	auxShim.muTtyFlags = 0x80;		/* TF_OPENCLOSE */
	CHECK_EQ(auxShimQuiet(1, 1), EBUSY);

	quietReset();
	auxShim.muTtyFlags = 0x04;		/* TF_GONE */
	CHECK_EQ(auxShimQuiet(1, 1), EBUSY);
	CHECK_EQ(auxShim.writes, 0);
	CHECK_EQ(auxShim.mu[8], 0x3);
	CHECK_EQ(auxShim.lines, 0);
	checkLocks();
}

int
main(void)
{

	testReport();		/* first: the tunable not yet fetched */
	testQuiet();
	testEnable();
	testRefusals();
	testReadOnly();
	testConsole();
	testMapFailure();
	testOtherEvents();
	testQuietRead();
	testQuietGo();
	testQuietRefused();
	return (testDone("rpibtaux"));
}
