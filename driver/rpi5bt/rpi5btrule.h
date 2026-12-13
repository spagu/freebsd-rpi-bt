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
 * side (rpi5bt.c, rpi5bt_uart.c) does the mapping, the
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

/*
 * pinctrl@7d504100 ("brcm,bcm2712-pinctrl") of the DTB: the pin
 * controller's window, read as words by hw.rpi5bt.pins (read only).
 */
#define	RPI5BT_PINCTRL_DTB	0x7d504100u
#define	RPI5BT_PINCTRL_SIZE	0x30u
#define	RPI5BT_PINCTRL_WORDS	(RPI5BT_PINCTRL_SIZE / 4)
#define	RPI5BT_PINS_ROW_WORDS	4	/* words per log line */

/*
 * Function select: 4 bits per pin, pin n in word n / 8 at bit 4 * (n % 8)
 * (0 is plain GPIO).  The radio's UART pins 24 to 27 (BT_RTS, BT_CTS,
 * BT_TXD, BT_RXD) are the low 16 bits of word 3 (byte offset 0x0c); the
 * UART0 function is 3 on pin 24 and 4 on pins 25 to 27.
 */
#define	RPI5BT_PINMUX_OFF	0x0cu
#define	RPI5BT_PINMUX_MASK	0xffffu
#define	RPI5BT_PINMUX_UART	0x4443u

/*
 * Pull select: 2 bits per pin (0 none, 1 down, 2 up), a stream that starts
 * at byte offset 0x1c of the window with the field of pin 0 at bit 18
 * (RPI5BT_PULL_FIRST_BIT): pin n sits at bit 18 + 2 * n of that stream.
 * That is the layout the board's twelve words fit: pins 24 to 29 read
 * down, pin 30 none and pins 31 to 35 up, as the firmware sets them
 * (docs/pi5.md, section 3).  The radio's inputs, pin 25 (BT_CTS) and
 * pin 27 (BT_RXD), are the fields at bits 4 and 8 of the word at 0x24;
 * the firmware leaves them down, the board's DTB asks for up.
 */
#define	RPI5BT_PULL_BASE	0x1cu
#define	RPI5BT_PULL_FIRST_BIT	18u
#define	RPI5BT_PULL_NONE	0u
#define	RPI5BT_PULL_DOWN	1u
#define	RPI5BT_PULL_UP		2u
#define	RPI5BT_PIN_CTS		25u
#define	RPI5BT_PIN_RXD		27u
#define	RPI5BT_PULL_OFF		0x24u
#define	RPI5BT_PULL_MASK	((3u << 4) | (3u << 8))
#define	RPI5BT_PULL_UPBITS	((RPI5BT_PULL_UP << 4) | (RPI5BT_PULL_UP << 8))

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

/* The text of the state sysctls. */
#define	RPI5BT_TEXT_LEN		128

/* hw.rpi5bt.uart. */
enum rpi5btMode {
	RPI5BT_MODE_OFF = 0,	/* nothing mapped, nothing read */
	RPI5BT_MODE_CHECK = 1,	/* guards, reads, log; nothing written */
	RPI5BT_MODE_USE = 2,	/* attach uart(4) */
	RPI5BT_MODE_BAD = -1	/* any other value: off, logged */
};

/* The first guard that failed, in the order of the checks. */
enum rpi5btGuard {
	RPI5BT_GUARD_OK = 0,
	RPI5BT_GUARD_PRODUCT,	/* SMBIOS product is not a Pi 5 Model B */
	RPI5BT_GUARD_FIRMWARE,	/* BIOS vendor/version not on the list */
	RPI5BT_GUARD_REVISION,	/* SMBIOS SKU is not a Pi 5 revision code */
	RPI5BT_GUARD_ACPI,	/* no acpi0: not a UEFI/ACPI boot */
	RPI5BT_GUARD_CHILD,	/* a child of nexus0 could not be added */
	RPI5BT_GUARD_RESERVE,	/* the range is not free */
	RPI5BT_GUARD_INTR,	/* uart: GSI could not be mapped */
	RPI5BT_GUARD_NUM
};

/* What a part did at this load. */
enum rpi5btState {
	RPI5BT_STATE_OFF = 0,	/* mode 0, or a bad value */
	RPI5BT_STATE_NOT_USED,	/* a guard failed */
	RPI5BT_STATE_CHECKED,	/* mode 1: words read and logged */
	RPI5BT_STATE_ATTACHED	/* mode 2: device attached */
};

/* hw.rpi5bt.afe, and what it did at attach. */
enum rpi5btAfe {
	RPI5BT_AFE_OFF = 0,	/* tunable 0: the plain ns8250 class */
	RPI5BT_AFE_ON = 1,	/* tunable 1; at attach: AFE set, read back */
	RPI5BT_AFE_NOT_TAKEN,	/* the read-back differed: AFE left off */
	RPI5BT_AFE_BAD		/* any other tunable value: off, logged */
};

/* hw.rpi5bt.pull: the tunable, and what it did at this load. */
enum rpi5btPullOpt {
	RPI5BT_PULLOPT_OFF = 0,	/* tunable 0: the firmware's pull stays */
	RPI5BT_PULLOPT_ON = 1,	/* tunable 1: pull-up on pins 25 and 27 */
	RPI5BT_PULLOPT_BAD	/* any other value: off, logged */
};

enum rpi5btPullState {
	RPI5BT_PULLSTATE_OFF = 0,
	RPI5BT_PULLSTATE_BAD,		/* bad tunable value */
	RPI5BT_PULLSTATE_NEEDS_PINS,	/* on, but hw.rpi5bt.pins is not 2 */
	RPI5BT_PULLSTATE_BUSY,		/* the range is not free */
	RPI5BT_PULLSTATE_SET,		/* written, read back as written */
	RPI5BT_PULLSTATE_DIFFERS,	/* written, read back differs */
	RPI5BT_PULLSTATE_RESTORED	/* put back at unload */
};

/* What the guards look at, gathered by rpi5bt.c. */
struct rpi5btFacts {
	const char	*product;	/* smbios.system.product */
	const char	*biosVendor;	/* smbios.bios.vendor */
	const char	*biosVersion;	/* smbios.bios.version */
	const char	*sku;		/* smbios.system.sku */
	bool		acpiAttached;	/* acpi0 exists and is attached */
};

/* Addresses and interrupt. */
uint64_t	rpi5btAcpiAddr(uint32_t dtbAddr);
unsigned	rpi5btGsi(unsigned spi);

/* UART: register offset, MCR before probe, divisor as ns8250 picks it. */
unsigned	rpi5btUartRegOffset(unsigned reg);
uint32_t	rpi5btMcrSanitise(uint32_t mcr);
int		rpi5btDivisor(int rclk, int baud);

/*
 * Pin controller dump: the log line for the words first .. first + n - 1
 * of the window ("pinctrl +0x10: 00000000 ..."), n at most
 * RPI5BT_PINS_ROW_WORDS.  Returns the length, 0 when buf is too small
 * or the row is empty.
 */
size_t		rpi5btPinsRow(char *buf, size_t len, unsigned first,
		    const uint32_t *words, unsigned n);

/*
 * Function select of the radio's pins 24 to 27: word with their 16 bits
 * set to UART0, word with them put back to the saved value; every other
 * bit is kept.  The function of pin (0 to 47) in an array of words.
 */
uint32_t	rpi5btPinMuxUart(uint32_t word);
uint32_t	rpi5btPinMuxRestore(uint32_t word, uint32_t saved);
unsigned	rpi5btPinFunction(const uint32_t *words, unsigned pin);

/*
 * Pull of pins 25 and 27: the word at RPI5BT_PULL_OFF with their two
 * fields set to pull-up (no other bit changes), and with their two fields
 * put back to the saved word's.  The pull of pin (0 to 47) in an array of
 * words, where its field is (byte offset, bit), and the tunable.
 */
uint32_t	rpi5btPullUp(uint32_t word);
uint32_t	rpi5btPullRestore(uint32_t word, uint32_t saved);
unsigned	rpi5btPullOf(const uint32_t *words, unsigned pin);
unsigned	rpi5btPullOffset(unsigned pin);
unsigned	rpi5btPullShift(unsigned pin);
enum rpi5btPullOpt rpi5btPullParse(int value);

/* UART: auto flow control in MCR, on top of uart(4)'s cached MCR. */
enum rpi5btAfe	rpi5btAfeParse(int value);
uint32_t	rpi5btMcrAfe(uint32_t mcr, bool on);
bool		rpi5btMcrAfeOk(uint32_t wrote, uint32_t readBack);

/* Tunable values and guards. */
enum rpi5btMode	rpi5btModeParse(int value);
bool		rpi5btRevisionOk(const char *sku);
enum rpi5btGuard rpi5btGuardCheck(const struct rpi5btFacts *f);
const char	*rpi5btGuardText(enum rpi5btGuard guard);

/*
 * hw.rpi5bt.uart_state: "off", "not used: <guard>",
 * "checked: mcr 0x.. lcr 0x.. ier 0x..", "attached".
 */
void	rpi5btUartText(char *buf, size_t len, enum rpi5btState state,
	    enum rpi5btGuard guard, uint32_t mcr, uint32_t lcr, uint32_t ier);

/*
 * hw.rpi5bt.afe_state: "off", "off: bad value", "on: mcr 0x..",
 * "not taken: wrote 0x.. read 0x..".
 */
void	rpi5btAfeText(char *buf, size_t len, enum rpi5btAfe afe,
	    uint32_t wrote, uint32_t readBack);

/*
 * hw.rpi5bt.pull_state: "off", "off: bad value", "off: needs
 * hw.rpi5bt.pins=2", "not set: ...", "pull-up set on pins 25 and 27 (was
 * 0x...)", "pull-up written, read back differs (was 0x...)", "restored".
 * old is the word before the write; its two fields are shown.
 */
void	rpi5btPullText(char *buf, size_t len, enum rpi5btPullState state,
	    uint32_t old);

#endif /* _RPI5BTRULE_H_ */
