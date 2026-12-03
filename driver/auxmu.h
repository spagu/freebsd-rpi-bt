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
 * The mini UART of the BCM2835 family (BCM2837 on the Zero 2 W, BCM2711 on
 * the Pi 4): AUX register layout, baud arithmetic and the decisions of the
 * rpibtaux module.  Pure code: no allocation, no globals, no I/O.  Used by
 * the kernel module (driver/rpibtaux/rpibtaux.c) and by userland
 * (lib/btboard.c).
 *
 * Register offsets and bits: BCM2835 ARM Peripherals, section 2.1 (AUX
 * block, base 0x7e215000) and 2.2.2 (mini UART); the BCM2711 ARM
 * Peripherals manual, section 2.1, has the same map.
 */

#ifndef _AUXMU_H_
#define _AUXMU_H_

#ifdef _KERNEL
#include <sys/param.h>
#include <sys/systm.h>
#else
#include <stddef.h>
#include <stdint.h>
#endif

/*
 * Offsets in the two nodes of the device tree: the AUX block
 * (brcm,bcm2835-aux, bus address 0x7e215000) and the mini UART
 * (brcm,bcm2835-aux-uart, 0x7e215040).
 */
#define AUXMU_IRQ		0x00	/* AUX: bit 0 mini UART IRQ pending */
#define AUXMU_ENABLES		0x04	/* AUX: bit 0 mini UART, 1/2 SPI1/2 */
#define AUXMU_IER		0x04	/* mini UART from here on */
#define AUXMU_IIR		0x08	/* write: bit 1 clears the RX FIFO */
#define AUXMU_CNTL		0x20	/* bit 0 receiver, bit 1 transmitter */
#define AUXMU_STAT		0x24
#define AUXMU_BAUD		0x28

#define AUXMU_ENABLE_MU		0x1u
#define AUXMU_ENABLES_MASK	0x7u	/* bits 31:3 reserved, write zero */
#define AUXMU_CNTL_RX		0x1u
#define AUXMU_CNTL_MASK		0xffu	/* bits 31:8 reserved, write zero */
#define AUXMU_IIR_CLEAR_RX	0x2u
#define AUXMU_BAUD_MASK		0xffffu

/* uart_mu divides this fixed clock (sys/dev/uart/uart_dev_mu.c:161). */
#define AUXMU_CLOCK		250000000u

/*
 * Largest baud error, in thousandths, at which a speed counts as usable:
 * 20 = 2%.  Both ends of the line together must stay within the few
 * percent an 8N1 frame tolerates; half of that is left to the radio.
 */
#define AUXMU_ERROR_MAX		20u

/* Values of the hw.rpibtaux.mode tunable. */
enum auxMuMode {
	auxMuModeReport = 0,	/* read and print the registers only */
	auxMuModeQuiet = 1,	/* + receiver off and RX FIFO cleared */
	auxMuModeEnable = 2	/* + set the enable bit first if clear */
};

/* What the module does at load, and why. */
enum auxMuVerdict {
	auxMuLate,		/* loaded after boot: nothing touched */
	auxMuNoBoard,		/* not a BCM2837 or BCM2711 board */
	auxMuNoNode,		/* no brcm,bcm2835-aux-uart node */
	auxMuNoAux,		/* no brcm,bcm2835-aux node */
	auxMuReport,		/* registers read, nothing written */
	auxMuBadMode,		/* unknown mode: read only */
	auxMuNodeOff,		/* node not "okay": read only */
	auxMuConsole,		/* the mini UART is the console: read only */
	auxMuQuiet,		/* receiver off, RX FIFO cleared */
	auxMuEnableQuiet	/* enable bit set if needed, then quiet */
};

/* What a write of the hw.rpibtaux.quiet sysctl does, and why. */
enum auxMuQuietVerdict {
	auxMuQuietNone,		/* 0 written: nothing to do */
	auxMuQuietBadValue,	/* neither 0 nor 1: EINVAL */
	auxMuQuietNoUnit,	/* no attached uart_mu unit: ENXIO */
	auxMuQuietSysdev,	/* the unit is the console or a debug port */
	auxMuQuietBusy,		/* its tty is open, opening, closing or gone */
	auxMuQuietGo		/* receiver off, RX FIFO cleared */
};

/* Facts of one quiet request, gathered under the tty lock. */
struct auxMuQuietFacts {
	int value;		/* the value written */
	int unitFound;		/* an attached uart(4) unit of class aux-uart */
	int sysdev;		/* it is a system device (console, debug port) */
	int ttyBusy;		/* its tty is not closed and settled */
};

/* Facts the module gathers before it touches anything. */
struct auxMuFacts {
	int mode;		/* hw.rpibtaux.mode */
	int cold;		/* the kernel is still configuring devices */
	int boardOk;		/* auxMuBoardMatch() of the root node */
	int nodeFound;		/* a mini UART node exists */
	int auxFound;		/* the AUX block's node exists */
	int nodeOkay;		/* its status is "okay" (uart_mu attaches) */
	int isConsole;		/* it is the console device */
};

/* 1 if compat, len bytes of NUL-separated strings, names a known SoC. */
int auxMuBoardMatch(const char *compat, size_t len);

/* The verdict for f; see enum auxMuVerdict. */
enum auxMuVerdict auxMuDecide(const struct auxMuFacts *f);

/* 1 if the verdict lets the module map and read the registers. */
int auxMuVerdictReads(enum auxMuVerdict v);

/* 1 if it lets the module write them. */
int auxMuVerdictWrites(enum auxMuVerdict v);

/* One word for the log line. */
const char *auxMuVerdictText(enum auxMuVerdict v);

/* The verdict of a quiet request; see enum auxMuQuietVerdict. */
enum auxMuQuietVerdict auxMuQuietDecide(const struct auxMuQuietFacts *f);

/* The sysctl's return value for a verdict: 0, EINVAL, ENXIO or EBUSY. */
int auxMuQuietErrno(enum auxMuQuietVerdict v);

/* AUX_ENABLES with the mini UART bit set, SPI bits kept, reserved zero. */
uint32_t auxMuEnablesWith(uint32_t enables);

/* AUX_MU_CNTL with the receiver off, everything else kept. */
uint32_t auxMuCntlQuiet(uint32_t cntl);

/* Line speed of baud register reg at clock: clock / (8 * (reg + 1)). */
uint32_t auxMuRate(uint32_t clock, uint32_t reg);

/* The register value uart_mu writes for speed (uart_dev_mu.c:193). */
uint32_t auxMuDivisor(uint32_t clock, uint32_t speed);

/* |real - speed| / speed in thousandths, rounded up; 1000 for speed 0. */
uint32_t auxMuErrorPermille(uint32_t clock, uint32_t speed);

#endif /* _AUXMU_H_ */
