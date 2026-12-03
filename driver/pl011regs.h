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
 * PL011 register snapshot decoder.  Pure code: no allocation, no globals,
 * no I/O.  Used by the diagnostic module rpibtuart (rpibtuart.c) and by the
 * host tests.  Register offsets and bits: BCM2835 ARM Peripherals,
 * section 13 (UART), register tables FR, IBRD, FBRD, LCRH, CR.
 */

#ifndef _PL011REGS_H_
#define _PL011REGS_H_

#ifdef _KERNEL
#include <sys/param.h>
#include <sys/systm.h>
#else
#include <stddef.h>
#include <stdint.h>
#endif

/* Byte offsets in the register window. */
#define PL011_FR	0x18
#define PL011_IBRD	0x24
#define PL011_FBRD	0x28
#define PL011_LCRH	0x2c
#define PL011_CR	0x30
#define PL011_IFLS	0x34
#define PL011_IMSC	0x38
#define PL011_RIS	0x3c

/* FR */
#define PL011_FR_CTS	(1u << 0)	/* nUARTCTS is low */
#define PL011_FR_BUSY	(1u << 3)
#define PL011_FR_RXFE	(1u << 4)
#define PL011_FR_TXFF	(1u << 5)
#define PL011_FR_RXFF	(1u << 6)
#define PL011_FR_TXFE	(1u << 7)

/* LCRH */
#define PL011_LCRH_BRK	(1u << 0)
#define PL011_LCRH_PEN	(1u << 1)
#define PL011_LCRH_STP2	(1u << 3)
#define PL011_LCRH_FEN	(1u << 4)
#define PL011_LCRH_WLEN_SHIFT 5

/* CR */
#define PL011_CR_UARTEN	(1u << 0)
#define PL011_CR_LBE	(1u << 7)
#define PL011_CR_TXE	(1u << 8)
#define PL011_CR_RXE	(1u << 9)
#define PL011_CR_RTS	(1u << 11)	/* nUARTRTS driven low */
#define PL011_CR_RTSEN	(1u << 14)
#define PL011_CR_CTSEN	(1u << 15)

#define PL011_IBRD_MASK	0xffffu
#define PL011_FBRD_MASK	0x3fu

/* Findings, one bit each; pl011FindingName() gives the word. */
#define PL011_F_NORCLK	(1u << 0)	/* driver has no baud clock */
#define PL011_F_DISABLED (1u << 1)	/* UARTEN clear */
#define PL011_F_NOTX	(1u << 2)	/* TXE clear */
#define PL011_F_NORX	(1u << 3)	/* RXE clear */
#define PL011_F_NODIV	(1u << 4)	/* IBRD 0: no baud rate */
#define PL011_F_LOOP	(1u << 5)	/* loopback: TXD not on the pin */
#define PL011_F_BREAK	(1u << 6)	/* TXD held low */
#define PL011_F_CTSHOLD	(1u << 7)	/* CTSEn set, nUARTCTS high */
#define PL011_F_TXPEND	(1u << 8)	/* TX FIFO not empty */
#define PL011_F_RTSOFF	(1u << 9)	/* nUARTRTS high, RTSEn clear */
#define PL011_F_COUNT	10

/* One snapshot of the registers, plus the driver's baud clock. */
struct pl011Regs {
	uint32_t cr, lcrh, ibrd, fbrd, fr, ifls, imsc, ris;
	uint32_t rclk;
};

/* The firmware's view of the UART: mailbox answers, err 0 = answered. */
struct pl011Fw {
	int powerErr, clockErr, rateErr;
	uint32_t power, clockState, rate;
};

uint32_t pl011Baud(const struct pl011Regs *r);
uint32_t pl011Findings(const struct pl011Regs *r);
const char *pl011FindingName(int bit);
int pl011Format(const struct pl011Regs *r, char *buf, size_t size);
int pl011FormatFw(const struct pl011Fw *fw, char *buf, size_t size);

#endif /* _PL011REGS_H_ */
