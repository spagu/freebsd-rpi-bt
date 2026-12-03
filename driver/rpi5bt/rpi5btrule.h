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
 * rpi5bt: the decisions of the Pi 5 module that need no kernel, so that
 * the host tests can run them (tests/test_rpi5btrule.c).  The kernel
 * side (rpi5bt.c, rpi5bt_uart.c, rpi5bt_gio.c) does the mapping, the
 * reads and the writes.  Facts and their sources: docs/pi5.md.
 */

#ifndef _RPI5BTRULE_H_
#define	_RPI5BTRULE_H_

#ifdef _KERNEL
#include <sys/param.h>
#include <sys/systm.h>
#else
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#endif

/*
 * The board's DTB gives the blocks as /soc addresses; the ACPI tables
 * of the UEFI firmware place the same blocks 0x10_0000_0000 higher
 * (URT0 at 0x107d001000 is serial@7d001000 of the DTB).
 */
#define	RPI5BT_SOC_OFFSET	0x1000000000ULL

/* serial@7d50c000 ("uarta", brcm,bcm7271-uart) of the DTB. */
#define	RPI5BT_UART_DTB		0x7d50c000u
#define	RPI5BT_UART_SIZE	0x20u
#define	RPI5BT_UART_SPI		276u	/* interrupts <0 0x114 4> */
#define	RPI5BT_UART_REGSHIFT	2	/* reg-shift */
#define	RPI5BT_UART_IOWIDTH	4	/* reg-io-width */
#define	RPI5BT_UART_RCLK	96000000 /* clock-frequency */

/* ACPI GSI of a GIC SPI on this board (MADT: GICv2, SPI n is GSI n+32). */
#define	RPI5BT_GSI_SPI_BASE	32u

/* 16550 register numbers and MCR bits (FreeBSD dev/ic/ns16550.h). */
#define	RPI5BT_REG_IER		1
#define	RPI5BT_REG_LCR		3
#define	RPI5BT_REG_MCR		4
#define	RPI5BT_MCR_AFE		0x20	/* auto flow control [U] here */
#define	RPI5BT_MCR_PRESCALE	0x80
/* MCR bits a 16550 reads back as written: DTR, RTS, OUT1, OUT2, loop. */
#define	RPI5BT_MCR_READBACK	0x1f
/* Bits that make FreeBSD's ns8250_probe() answer ENXIO. */
#define	RPI5BT_MCR_REFUSED	(RPI5BT_MCR_AFE | RPI5BT_MCR_PRESCALE)

/*
 * gpio@7d508500 ("gio", brcm,brcmstb-gpio) of the DTB: reg size 0x40,
 * bank widths 32 and 4, so bank 0 (lines 0-31) is the first 0x20.  The
 * offsets of the data and direction words inside the bank are not in
 * any source the project may use: they are the hypothesis that check
 * mode tests (rpi5btGioLayoutOk) before write mode may use them.
 */
#define	RPI5BT_GIO_DTB		0x7d508500u
#define	RPI5BT_GIO_BANK_SIZE	0x20u
#define	RPI5BT_GIO_DATA		0x04u	/* bit n: level of line n [U] */
#define	RPI5BT_GIO_IODIR	0x08u	/* bit n: 1 input, 0 output [U] */
#define	RPI5BT_GIO_NPINS	32
#define	RPI5BT_PIN_PWR		20	/* PWR_GPIO, the power button */
#define	RPI5BT_PIN_WL_ON	28	/* WL_ON */
#define	RPI5BT_PIN_BT_ON	29	/* BT_ON, the only pin with caps */

/* pinctrl@7d504100 (brcm,bcm2712-pinctrl) of the DTB, read only. */
#define	RPI5BT_PINCTRL_DTB	0x7d504100u
#define	RPI5BT_PINCTRL_SIZE	0x30u
#define	RPI5BT_PINCTRL_WORDS	(RPI5BT_PINCTRL_SIZE / 4)

/* The gpio(4) flags the GIO part deals in (FreeBSD sys/gpio.h). */
#define	RPI5BT_GPIO_OUTPUT	0x00000002u

/* The text of the state sysctls. */
#define	RPI5BT_TEXT_LEN		128

/* hw.rpi5bt.uart and hw.rpi5bt.gio. */
enum rpi5btMode {
	RPI5BT_MODE_OFF = 0,	/* nothing mapped, nothing read */
	RPI5BT_MODE_CHECK = 1,	/* guards, reads, log; nothing written */
	RPI5BT_MODE_USE = 2,	/* tty (uart) or gpio(4) provider (gio) */
	RPI5BT_MODE_BAD = -1	/* any other value: off, logged */
};

/* The first guard that failed, in the order of the checks. */
enum rpi5btGuard {
	RPI5BT_GUARD_OK = 0,
	RPI5BT_GUARD_PRODUCT,	/* SMBIOS product is not a Pi 5 Model B */
	RPI5BT_GUARD_FIRMWARE,	/* BIOS vendor/version not on the list */
	RPI5BT_GUARD_REVISION,	/* SMBIOS SKU is not a Pi 5 revision code */
	RPI5BT_GUARD_ACPI,	/* no acpi0: not a UEFI/ACPI boot */
	RPI5BT_GUARD_GPIO,	/* gio: a gpio device is attached already */
	RPI5BT_GUARD_CHILD,	/* a child of nexus0 could not be added */
	RPI5BT_GUARD_RESERVE,	/* the range is not free */
	RPI5BT_GUARD_INTR,	/* uart: GSI could not be mapped */
	RPI5BT_GUARD_LAYOUT,	/* gio: direction word not as expected */
	RPI5BT_GUARD_NUM
};

/* What a part did at this load. */
enum rpi5btState {
	RPI5BT_STATE_OFF = 0,	/* mode 0, or a bad value */
	RPI5BT_STATE_NOT_USED,	/* a guard failed */
	RPI5BT_STATE_CHECKED,	/* mode 1: words read and logged */
	RPI5BT_STATE_ATTACHED,	/* mode 2: device attached */
	RPI5BT_STATE_FAILED	/* gio: a read-back showed another bit */
};

/* hw.rpi5bt.afe, and what it did at attach. */
enum rpi5btAfe {
	RPI5BT_AFE_OFF = 0,	/* tunable 0: the plain ns8250 class */
	RPI5BT_AFE_ON = 1,	/* tunable 1; at attach: AFE set, read back */
	RPI5BT_AFE_NOT_TAKEN,	/* the read-back differed: AFE left off */
	RPI5BT_AFE_BAD		/* any other tunable value: off, logged */
};

/* What the guards look at, gathered by rpi5bt.c. */
struct rpi5btFacts {
	const char	*product;	/* smbios.system.product */
	const char	*biosVendor;	/* smbios.bios.vendor */
	const char	*biosVersion;	/* smbios.bios.version */
	const char	*sku;		/* smbios.system.sku */
	bool		acpiAttached;	/* acpi0 exists and is attached */
	bool		forGio;		/* the GIO part asks */
	bool		gpioAttached;	/* some device of devclass gpio */
};

/* Addresses and interrupt. */
uint64_t	rpi5btAcpiAddr(uint32_t dtbAddr);
unsigned	rpi5btGsi(unsigned spi);

/* UART: register offset, MCR before probe, divisor as ns8250 picks it. */
unsigned	rpi5btUartRegOffset(unsigned reg);
uint32_t	rpi5btMcrSanitise(uint32_t mcr);
int		rpi5btDivisor(int rclk, int baud);

/* UART: auto flow control in MCR, on top of uart(4)'s cached MCR. */
enum rpi5btAfe	rpi5btAfeParse(int value);
uint32_t	rpi5btMcrAfe(uint32_t mcr, bool on);
bool		rpi5btMcrAfeOk(uint32_t wrote, uint32_t readBack);

/* Tunable values and guards. */
enum rpi5btMode	rpi5btModeParse(int value);
bool		rpi5btRevisionOk(const char *sku);
enum rpi5btGuard rpi5btGuardCheck(const struct rpi5btFacts *f);
const char	*rpi5btGuardText(enum rpi5btGuard guard);

/* GIO bank 0. */
bool		rpi5btGioLayoutOk(uint32_t dir);
uint32_t	rpi5btGioWord(uint32_t data, int pin, bool high);
bool		rpi5btGioWriteOk(uint32_t before, uint32_t after,
		    uint32_t dir, int pin, bool high);
uint32_t	rpi5btGioPinCaps(uint32_t pin);
int		rpi5btGioSetFlags(uint32_t pin, uint32_t flags);

/*
 * hw.rpi5bt.uart_state: "off", "not used: <guard>",
 * "checked: mcr 0x.. lcr 0x.. ier 0x..", "attached".
 * hw.rpi5bt.gio_state: "off", "not used: <guard>",
 * "checked: data 0x... dir 0x...", "attached: data 0x... dir 0x...",
 * "failed: before 0x... after 0x...".
 */
void	rpi5btUartText(char *buf, size_t len, enum rpi5btState state,
	    enum rpi5btGuard guard, uint32_t mcr, uint32_t lcr, uint32_t ier);
void	rpi5btGioText(char *buf, size_t len, enum rpi5btState state,
	    enum rpi5btGuard guard, uint32_t word1, uint32_t word2);

/*
 * hw.rpi5bt.afe_state: "off", "off: bad value", "on: mcr 0x..",
 * "not taken: wrote 0x.. read 0x..".
 */
void	rpi5btAfeText(char *buf, size_t len, enum rpi5btAfe afe,
	    uint32_t wrote, uint32_t readBack);

#endif /* _RPI5BTRULE_H_ */
