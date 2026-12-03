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
 * GSI, the UART's MCR and divisor, the GIO data word.  See rpi5btrule.h
 * and docs/pi5.md.
 */

#ifdef _KERNEL
#include <sys/errno.h>
#else
#include <errno.h>
#endif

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

/*
 * The direction word as the DTB's line names say it must be if the
 * layout hypothesis holds: PWR_GPIO (a gpio-keys input) an input,
 * WL_ON and BT_ON outputs.
 */
bool
rpi5btGioLayoutOk(uint32_t dir)
{

	return ((dir & (1u << RPI5BT_PIN_PWR)) != 0 &&
	    (dir & (1u << RPI5BT_PIN_WL_ON)) == 0 &&
	    (dir & (1u << RPI5BT_PIN_BT_ON)) == 0);
}

/* The data word with only the pin's bit changed. */
uint32_t
rpi5btGioWord(uint32_t data, int pin, bool high)
{
	uint32_t bit = 1u << pin;

	return (high ? (data | bit) : (data & ~bit));
}

/*
 * A store of rpi5btGioWord(before, pin, high) took effect and no other
 * output changed between the read before and the read-back.  Inputs
 * (dir bit 1) may change on their own and are not compared.
 */
bool
rpi5btGioWriteOk(uint32_t before, uint32_t after, uint32_t dir, int pin,
    bool high)
{
	uint32_t want = rpi5btGioWord(before, pin, high);
	uint32_t outputs = ~dir | (1u << pin);

	return (((want ^ after) & outputs) == 0);
}

/* Only BT_ON can be driven, and only as an output. */
uint32_t
rpi5btGioPinCaps(uint32_t pin)
{

	return (pin == RPI5BT_PIN_BT_ON ? RPI5BT_GPIO_OUTPUT : 0);
}

/*
 * gpio(4) pin_setflags: BT_ON is an output already (checked at attach)
 * and stays one, so "output" is accepted with nothing written; anything
 * else, or any other pin, is refused.
 */
int
rpi5btGioSetFlags(uint32_t pin, uint32_t flags)
{

	if (pin != RPI5BT_PIN_BT_ON || flags != RPI5BT_GPIO_OUTPUT)
		return (EINVAL);
	return (0);
}
