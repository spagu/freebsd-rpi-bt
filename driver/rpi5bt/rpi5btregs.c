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
 * rpi5bt register rules without kernel dependencies: addresses, the
 * GSI, the UART's MCR and divisor.  See rpi5btrule.h
 * and docs/pi5.md.
 */

#include "rpi5btrule.h"

#define	DIV_TOLERANCE	30		/* ns8250: UART_DEV_TOLERANCE_PCT */

uint64_t
rpi5btAcpiAddr(uint32_t dtbAddr)
{

	return (RPI5BT_SOC_OFFSET + dtbAddr);
}

unsigned
rpi5btGsi(unsigned spi)
{

	return (spi + RPI5BT_GSI_SPI_BASE);
}

unsigned
rpi5btUartRegOffset(unsigned reg)
{

	return (reg << RPI5BT_UART_REGSHIFT);
}

/* MCR with the two bits that make ns8250_probe() refuse cleared. */
uint32_t
rpi5btMcrSanitise(uint32_t mcr)
{

	return (mcr & ~(uint32_t)RPI5BT_MCR_REFUSED);
}

/*
 * MCR with the auto flow control bit set or cleared and every other bit
 * kept, within the register's 8 bits.  uart(4)'s ns8250 code keeps MCR in
 * a cache and rewrites only DTR and RTS from it (uart_dev_ns8250.c:1088-
 * 1093), so a bit set in the cache stays across setsig.
 */
uint32_t
rpi5btMcrAfe(uint32_t mcr, bool on)
{

	mcr &= 0xffu & ~(uint32_t)RPI5BT_MCR_AFE;
	return (on ? (mcr | RPI5BT_MCR_AFE) : mcr);
}

/*
 * The store of wrote took: the bits a 16550 reads back are as written and
 * the AFE bit reads back set.  A block without AFE at bit 5 reads it as 0.
 */
bool
rpi5btMcrAfeOk(uint32_t wrote, uint32_t readBack)
{
	uint32_t mask = RPI5BT_MCR_READBACK | RPI5BT_MCR_AFE;

	return ((readBack & RPI5BT_MCR_AFE) != 0 &&
	    ((wrote ^ readBack) & mask) == 0);
}

/*
 * The divisor FreeBSD's ns8250_divisor() would pick for baud on rclk,
 * or 0 when it refuses the speed (error beyond 3.0 %).
 */
int
rpi5btDivisor(int rclk, int baud)
{
	int actual, divisor, error;

	if (rclk <= 0 || baud <= 0)
		return (0);
	divisor = (rclk / (baud << 3) + 1) >> 1;
	if (divisor == 0 || divisor >= 65536)
		return (0);
	actual = rclk / (divisor << 4);
	error = ((actual - baud) * 2000 / baud + 1) / 2;
	if (error < -DIV_TOLERANCE || error > DIV_TOLERANCE)
		return (0);
	return (divisor);
}

/* The UART0 function on pins 24 to 27, the other 16 bits of the word kept. */
uint32_t
rpi5btPinMuxUart(uint32_t word)
{

	return ((word & ~RPI5BT_PINMUX_MASK) | RPI5BT_PINMUX_UART);
}

/* The 16 bits of pins 24 to 27 from saved, the other 16 bits of word kept. */
uint32_t
rpi5btPinMuxRestore(uint32_t word, uint32_t saved)
{

	return ((word & ~RPI5BT_PINMUX_MASK) | (saved & RPI5BT_PINMUX_MASK));
}

/* The 4-bit function of pin in words (pin / 8 is the word). */
unsigned
rpi5btPinFunction(const uint32_t *words, unsigned pin)
{

	return ((words[pin / 8] >> (4 * (pin % 8))) & 0xfu);
}

/* The byte offset of the word that holds the pull field of pin. */
unsigned
rpi5btPullOffset(unsigned pin)
{
	unsigned bit = RPI5BT_PULL_FIRST_BIT + 2 * pin;

	return (RPI5BT_PULL_BASE + 4 * (bit / 32));
}

/* The bit of that word at which the 2-bit field of pin starts. */
unsigned
rpi5btPullShift(unsigned pin)
{

	return ((RPI5BT_PULL_FIRST_BIT + 2 * pin) % 32);
}

/* The 2-bit pull of pin in words (the window's words, from word 0). */
unsigned
rpi5btPullOf(const uint32_t *words, unsigned pin)
{

	return ((words[rpi5btPullOffset(pin) / 4] >>
	    rpi5btPullShift(pin)) & 0x3u);
}

/* Pins 25 and 27 pulled up, the other 28 bits of the word kept. */
uint32_t
rpi5btPullUp(uint32_t word)
{

	return ((word & ~RPI5BT_PULL_MASK) | RPI5BT_PULL_UPBITS);
}

/* The two fields of pins 25 and 27 from saved, the rest of word kept. */
uint32_t
rpi5btPullRestore(uint32_t word, uint32_t saved)
{

	return ((word & ~RPI5BT_PULL_MASK) | (saved & RPI5BT_PULL_MASK));
}
