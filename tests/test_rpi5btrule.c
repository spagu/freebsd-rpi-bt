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
 * Host tests of driver/rpi5bt/rpi5btrule.c: addresses, GSI, MCR, divisor,
 * modes, guards, the GIO word rules and the state texts.
 */

#include <errno.h>

#include "rpi5btrule.h"
#include "testlib.h"

/* The board's values read back (docs/pi5.md section 6). */
#define	BOARD_SKU	"0000000000D04170"

/* Addresses, GSI and register offsets. */
static void
testAddresses(void)
{

	CHECK(rpi5btAcpiAddr(RPI5BT_UART_DTB) == 0x107d50c000ULL);
	CHECK(rpi5btAcpiAddr(RPI5BT_GIO_DTB) == 0x107d508500ULL);
	CHECK(rpi5btAcpiAddr(RPI5BT_PINCTRL_DTB) == 0x107d504100ULL);
	/* URT0: serial@7d001000 in the DTB, 0x107d001000 in the DSDT. */
	CHECK(rpi5btAcpiAddr(0x7d001000u) == 0x107d001000ULL);
	CHECK_EQ(rpi5btGsi(RPI5BT_UART_SPI), 308);
	/* Cross-checks read on the board: URT0 and SDC1. */
	CHECK_EQ(rpi5btGsi(121), 153);
	CHECK_EQ(rpi5btGsi(274), 306);
	CHECK_EQ(rpi5btUartRegOffset(RPI5BT_REG_MCR), 0x10);
	CHECK_EQ(rpi5btUartRegOffset(RPI5BT_REG_LCR), 0x0c);
	CHECK_EQ(rpi5btUartRegOffset(RPI5BT_REG_IER), 0x04);
	/* The highest 16550 register still fits the 0x20 window. */
	CHECK(rpi5btUartRegOffset(7) + 4 <= RPI5BT_UART_SIZE);
	CHECK_EQ(RPI5BT_PINCTRL_WORDS, 12);
}

/* MCR: bits 7 and 5 go, the rest stays. */
static void
testMcr(void)
{

	CHECK_EQ(rpi5btMcrSanitise(0x00), 0x00);
	CHECK_EQ(rpi5btMcrSanitise(0x20), 0x00);
	CHECK_EQ(rpi5btMcrSanitise(0x80), 0x00);
	CHECK_EQ(rpi5btMcrSanitise(0xff), 0x5f);
	CHECK_EQ(rpi5btMcrSanitise(0x23), 0x03);
	CHECK_EQ(rpi5btMcrSanitise(0x0b), 0x0b);
	CHECK_EQ(rpi5btMcrSanitise(0xffffffffu), 0xffffff5fu);
}

/* Auto flow control: the tunable, the bit in MCR, the read-back check. */
static void
testAfe(void)
{
	char buf[RPI5BT_TEXT_LEN];

	CHECK_EQ(rpi5btAfeParse(0), RPI5BT_AFE_OFF);
	CHECK_EQ(rpi5btAfeParse(1), RPI5BT_AFE_ON);
	CHECK_EQ(rpi5btAfeParse(2), RPI5BT_AFE_BAD);
	CHECK_EQ(rpi5btAfeParse(-1), RPI5BT_AFE_BAD);

	/* ns8250 leaves IE, RTS and DTR in MCR after probe and attach. */
	CHECK_EQ(rpi5btMcrAfe(0x0b, true), 0x2b);
	CHECK_EQ(rpi5btMcrAfe(0x2b, true), 0x2b);
	CHECK_EQ(rpi5btMcrAfe(0x2b, false), 0x0b);
	CHECK_EQ(rpi5btMcrAfe(0x0b, false), 0x0b);
	/* Prescale is kept; bits past the register's 8 are cut. */
	CHECK_EQ(rpi5btMcrAfe(0x80, true), 0xa0);
	CHECK_EQ(rpi5btMcrAfe(0xffffff00u, true), 0x20);
	CHECK_EQ(rpi5btMcrAfe(0xffu, false), 0xdf);

	CHECK(rpi5btMcrAfeOk(0x2b, 0x2b));
	/* Bits 6 and 7 and the upper bytes are not compared. */
	CHECK(rpi5btMcrAfeOk(0x2b, 0xffffffebu));
	/* A 16550 without AFE reads bit 5 as 0. */
	CHECK(!rpi5btMcrAfeOk(0x2b, 0x0b));
	/* AFE set but RTS lost: not what was written. */
	CHECK(!rpi5btMcrAfeOk(0x2b, 0x29));
	CHECK(!rpi5btMcrAfeOk(0x2b, 0x00));

	rpi5btAfeText(buf, sizeof(buf), RPI5BT_AFE_OFF, 0, 0);
	CHECK_STR(buf, "off");
	rpi5btAfeText(buf, sizeof(buf), RPI5BT_AFE_BAD, 0, 0);
	CHECK_STR(buf, "off: bad value");
	rpi5btAfeText(buf, sizeof(buf), RPI5BT_AFE_ON, 0x2b, 0x2b);
	CHECK_STR(buf, "on: mcr 0x2b");
	rpi5btAfeText(buf, sizeof(buf), RPI5BT_AFE_NOT_TAKEN, 0x2b, 0x0b);
	CHECK_STR(buf, "not taken: wrote 0x2b read 0x0b");
}

/* The divisors ns8250 picks on the 96 MHz clock, and its refusals. */
static void
testDivisor(void)
{

	CHECK_EQ(rpi5btDivisor(RPI5BT_UART_RCLK, 115200), 52);
	CHECK_EQ(rpi5btDivisor(RPI5BT_UART_RCLK, 3000000), 2);
	CHECK_EQ(rpi5btDivisor(RPI5BT_UART_RCLK, 1500000), 4);
	/* 921600: divisor 7 gives 857142, -7 %: refused. */
	CHECK_EQ(rpi5btDivisor(RPI5BT_UART_RCLK, 921600), 0);
	/* 4000000 would need 1.5: 2 gives 3000000, -25 %: refused. */
	CHECK_EQ(rpi5btDivisor(RPI5BT_UART_RCLK, 4000000), 0);
	/* 6000000 exactly: divisor 1. */
	CHECK_EQ(rpi5btDivisor(RPI5BT_UART_RCLK, 6000000), 1);
	/* Too fast for any divisor, too slow for 16 bits. */
	CHECK_EQ(rpi5btDivisor(RPI5BT_UART_RCLK, 20000000), 0);
	CHECK_EQ(rpi5btDivisor(RPI5BT_UART_RCLK, 50), 0);
	CHECK_EQ(rpi5btDivisor(0, 115200), 0);
	CHECK_EQ(rpi5btDivisor(RPI5BT_UART_RCLK, 0), 0);
	CHECK_EQ(rpi5btDivisor(-1, 115200), 0);
	/* Either side of the 3.0 % tolerance on 1843200 Hz, divisor 1. */
	CHECK_EQ(rpi5btDivisor(1843200, 112000), 1);
	CHECK_EQ(rpi5btDivisor(1843200, 111700), 0);
}

static void
testModes(void)
{

	CHECK_EQ(rpi5btModeParse(0), RPI5BT_MODE_OFF);
	CHECK_EQ(rpi5btModeParse(1), RPI5BT_MODE_CHECK);
	CHECK_EQ(rpi5btModeParse(2), RPI5BT_MODE_USE);
	CHECK_EQ(rpi5btModeParse(3), RPI5BT_MODE_BAD);
	CHECK_EQ(rpi5btModeParse(-1), RPI5BT_MODE_BAD);
}

static void
testRevision(void)
{

	CHECK(rpi5btRevisionOk(BOARD_SKU));
	CHECK(rpi5btRevisionOk("d04170"));
	CHECK(rpi5btRevisionOk("C04170"));	/* 4 GB */
	CHECK(rpi5btRevisionOk("b04171"));
	CHECK(!rpi5btRevisionOk(NULL));
	CHECK(!rpi5btRevisionOk(""));
	CHECK(!rpi5btRevisionOk("c03115"));	/* Pi 4 Model B */
	CHECK(!rpi5btRevisionOk("902120"));	/* Zero 2 W */
	CHECK(!rpi5btRevisionOk("504170"));	/* old-style flag clear */
	CHECK(!rpi5btRevisionOk("d04180"));	/* CM5 */
	CHECK(!rpi5btRevisionOk("d0417g"));
	CHECK(!rpi5btRevisionOk("d04 70"));
	CHECK(!rpi5btRevisionOk("1000000000D04170"));	/* above 32 bits */
	CHECK(!rpi5btRevisionOk("00000000000D04170"));	/* 17 digits */
	CHECK(!rpi5btRevisionOk("XXXX"));
}

/* Facts of the board as read, each guard in turn. */
static void
testGuards(void)
{
	struct rpi5btFacts f, good = {
		"Raspberry Pi 5 Model B", "worproject", "v0.3", BOARD_SKU,
		true, true, false
	};

	f = good;
	CHECK_EQ(rpi5btGuardCheck(&f), RPI5BT_GUARD_OK);
	f.forGio = false;
	f.gpioAttached = true;		/* the UART does not care */
	CHECK_EQ(rpi5btGuardCheck(&f), RPI5BT_GUARD_OK);
	f.forGio = true;
	CHECK_EQ(rpi5btGuardCheck(&f), RPI5BT_GUARD_GPIO);
	f = good;
	f.product = NULL;
	CHECK_EQ(rpi5btGuardCheck(&f), RPI5BT_GUARD_PRODUCT);
	f.product = "Raspberry Pi 4 Model B";
	CHECK_EQ(rpi5btGuardCheck(&f), RPI5BT_GUARD_PRODUCT);
	f = good;
	f.biosVersion = "v0.4";
	CHECK_EQ(rpi5btGuardCheck(&f), RPI5BT_GUARD_FIRMWARE);
	f = good;
	f.biosVendor = NULL;
	CHECK_EQ(rpi5btGuardCheck(&f), RPI5BT_GUARD_FIRMWARE);
	f = good;
	f.sku = "c03115";
	CHECK_EQ(rpi5btGuardCheck(&f), RPI5BT_GUARD_REVISION);
	f = good;
	f.acpiAttached = false;
	CHECK_EQ(rpi5btGuardCheck(&f), RPI5BT_GUARD_ACPI);
	CHECK_STR(rpi5btGuardText(RPI5BT_GUARD_OK), "all guards hold");
	CHECK_STR(rpi5btGuardText(RPI5BT_GUARD_ACPI), "not booted with ACPI");
	CHECK_STR(rpi5btGuardText(RPI5BT_GUARD_LAYOUT),
	    "GIO direction word not as expected");
	CHECK_STR(rpi5btGuardText(RPI5BT_GUARD_NUM), "unknown guard");
	CHECK_STR(rpi5btGuardText((enum rpi5btGuard)-1), "unknown guard");
}

/* The GIO rules: layout, word, read-back, caps, flags. */
static void
testGio(void)
{
	uint32_t dir = 1u << RPI5BT_PIN_PWR;	/* 20 in, the rest out */
	uint32_t data = (1u << 28) | (1u << 29) | (1u << 20);

	CHECK(rpi5btGioLayoutOk(dir));
	CHECK(rpi5btGioLayoutOk(dir | 0x3u));
	CHECK(!rpi5btGioLayoutOk(0));
	CHECK(!rpi5btGioLayoutOk(dir | (1u << 28)));
	CHECK(!rpi5btGioLayoutOk(dir | (1u << 29)));
	CHECK(!rpi5btGioLayoutOk(0xffffffffu));

	CHECK_EQ(rpi5btGioWord(data, 29, false), (1u << 28) | (1u << 20));
	CHECK_EQ(rpi5btGioWord(data, 29, true), data);
	CHECK_EQ(rpi5btGioWord(0, 29, true), 1u << 29);

	/* A clean store and read-back. */
	CHECK(rpi5btGioWriteOk(data, data & ~(1u << 29), dir, 29, false));
	CHECK(rpi5btGioWriteOk(data & ~(1u << 29), data, dir, 29, true));
	/* The store did not take. */
	CHECK(!rpi5btGioWriteOk(data, data, dir, 29, false));
	/* WL_ON changed underneath: another writer. */
	CHECK(!rpi5btGioWriteOk(data, data & ~(3u << 28), dir, 29, false));
	/* The power button (an input) moved: not a conflict. */
	CHECK(rpi5btGioWriteOk(data, data & ~((1u << 29) | (1u << 20)), dir,
	    29, false));
	/* The pin itself is compared even if its dir bit says input. */
	CHECK(!rpi5btGioWriteOk(0, 0, 1u << 29, 29, true));

	CHECK_EQ(rpi5btGioPinCaps(29), RPI5BT_GPIO_OUTPUT);
	CHECK_EQ(rpi5btGioPinCaps(28), 0);
	CHECK_EQ(rpi5btGioPinCaps(0), 0);
	CHECK_EQ(rpi5btGioSetFlags(29, RPI5BT_GPIO_OUTPUT), 0);
	CHECK_EQ(rpi5btGioSetFlags(29, 0), EINVAL);
	CHECK_EQ(rpi5btGioSetFlags(29, 0x1), EINVAL);	/* input */
	CHECK_EQ(rpi5btGioSetFlags(29, RPI5BT_GPIO_OUTPUT | 0x800), EINVAL);
	CHECK_EQ(rpi5btGioSetFlags(28, RPI5BT_GPIO_OUTPUT), EINVAL);
}

static void
testTexts(void)
{
	char buf[RPI5BT_TEXT_LEN];

	rpi5btUartText(buf, sizeof(buf), RPI5BT_STATE_OFF, RPI5BT_GUARD_OK,
	    0, 0, 0);
	CHECK_STR(buf, "off");
	rpi5btUartText(buf, sizeof(buf), RPI5BT_STATE_NOT_USED,
	    RPI5BT_GUARD_RESERVE, 0, 0, 0);
	CHECK_STR(buf, "not used: the register range is not free");
	rpi5btUartText(buf, sizeof(buf), RPI5BT_STATE_CHECKED,
	    RPI5BT_GUARD_OK, 0x23, 0x03, 0x05);
	CHECK_STR(buf, "checked: mcr 0x23 lcr 0x03 ier 0x05");
	rpi5btUartText(buf, sizeof(buf), RPI5BT_STATE_ATTACHED,
	    RPI5BT_GUARD_OK, 0, 0, 0);
	CHECK_STR(buf, "attached");

	rpi5btGioText(buf, sizeof(buf), RPI5BT_STATE_OFF, RPI5BT_GUARD_OK,
	    0, 0);
	CHECK_STR(buf, "off");
	rpi5btGioText(buf, sizeof(buf), RPI5BT_STATE_NOT_USED,
	    RPI5BT_GUARD_GPIO, 0, 0);
	CHECK_STR(buf, "not used: a GPIO driver is attached");
	rpi5btGioText(buf, sizeof(buf), RPI5BT_STATE_CHECKED,
	    RPI5BT_GUARD_OK, 0x30100000u, 0x00100000u);
	CHECK_STR(buf, "checked: data 0x30100000 dir 0x00100000");
	rpi5btGioText(buf, sizeof(buf), RPI5BT_STATE_ATTACHED,
	    RPI5BT_GUARD_OK, 0x30100000u, 0x00100000u);
	CHECK_STR(buf, "attached: data 0x30100000 dir 0x00100000");
	rpi5btGioText(buf, sizeof(buf), RPI5BT_STATE_FAILED,
	    RPI5BT_GUARD_OK, 0x30100000u, 0x00100000u);
	CHECK_STR(buf, "failed: before 0x30100000 after 0x00100000");
}

int
main(void)
{
	testAddresses();
	testMcr();
	testAfe();
	testDivisor();
	testModes();
	testRevision();
	testGuards();
	testGio();
	testTexts();
	return (testDone("test_rpi5btrule"));
}
