/*
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 The freebsd-rpi-bt authors
 *
 * Test-facing side of the rpibtaux shim (auxshim.h): a small device tree,
 * a loader environment and the AUX register file of one board.  THIS SHIM
 * PROVES LOGIC, NOT KERNEL CORRECTNESS: open firmware, bus_space and the
 * module system are modelled only as far as driver/rpibtaux/rpibtaux.c
 * touches them.  The register model follows the BCM2835 ARM Peripherals
 * manual, section 2: with the mini UART bit of AUX_ENABLES clear its
 * registers read 0 and ignore writes; a write of bit 1 to IIR empties the
 * receive FIFO.
 */

#ifndef AUXSHIMAPI_H
#define AUXSHIMAPI_H

#include <stdint.h>

/* Node numbers of the fake tree. */
enum { shimNodeRoot = 1, shimNodeChosen, shimNodeAux, shimNodeMu,
    shimNodePl011 };

struct auxShimState {
	/* Device tree. */
	const char *rootCompat;	/* NUL-separated, NULL = no property */
	int rootCompatLen;
	int hasAux, hasMu, muOkay, hasChosen;
	const char *chosenProp;	/* one /chosen property, or NULL */
	const char *chosenValue;
	int serial0;		/* node of the alias serial0, -1 = none */
	/* Loader environment. */
	int envUartConsole, envFdtConsole;
	int modeSet, mode;	/* hw.rpibtaux.mode */
	int cold;
	/* Mapping. */
	int failMapAux, failMapMu, maps, unmaps;
	/* Registers: AUX words 0-1, mini UART words 0-10 (from 0x40). */
	uint32_t aux[2], mu[11];
	int writes;
	char log[512];		/* the last line printed */
	int lines;
	/* uart(4) units for hw.rpibtaux.quiet. */
	int noDevclass;		/* devclass_find("uart") fails */
	int maxUnit;		/* devclass_get_maxunit() */
	int muUnit;		/* unit of class aux-uart, -1 = none */
	int absentUnit;		/* a unit number without a device, -1 = none */
	int detachedUnit;	/* a unit present but not attached, -1 = none */
	int muNoTty, muSysdev, muOpened, muLeaving;
	unsigned muTtyFlags;	/* t_flags of its tty */
	int sysctlError;	/* sysctl_handle_int() fails with this */
	int quietRead;		/* the value a read returned */
	/* Lock depths now; writes made without all three locks held. */
	int topoDepth, ttyDepth, spinDepth;
	int unlockedWrites;
};
extern struct auxShimState auxShim;

/* A Zero 2 W as booted with the overlay: tree, okay node, enabled UART. */
void auxShimReset(void);

/* The module's event handler, as DECLARE_MODULE registered it. */
int auxShimEvent(int what);

/* hw.rpibtaux.quiet: write value if write, else read; the handler's result. */
int auxShimQuiet(int write, int value);

#endif /* AUXSHIMAPI_H */
