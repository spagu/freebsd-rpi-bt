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
 * modes, guards and the state texts.
 */

#include <string.h>

#include "rpi5btrule.h"
#include "testlib.h"

/* The board's values read back (docs/pi5.md section 6). */
#define	BOARD_SKU	"0000000000D04170"

/* Addresses, GSI and register offsets. */
static void
testAddresses(void)
{

	CHECK(rpi5btAcpiAddr(RPI5BT_UART_DTB) == 0x107d50c000ULL);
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
		true
	};

	f = good;
	CHECK_EQ(rpi5btGuardCheck(&f), RPI5BT_GUARD_OK);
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
	CHECK_STR(rpi5btGuardText(RPI5BT_GUARD_RESERVE),
	    "the register range is not free");
	CHECK_STR(rpi5btGuardText(RPI5BT_GUARD_NUM), "unknown guard");
	CHECK_STR(rpi5btGuardText((enum rpi5btGuard)-1), "unknown guard");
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
}

/* Function select of the radio's pins, from the board's own read. */
static void
testPinMux(void)
{
	/* The twelve words read on the board before and after the change. */
	static const uint32_t before[RPI5BT_PINCTRL_WORDS] = {
		0x00065670, 0x11000000, 0, 0x44000000, 0x00003434, 0,
		0, 0x15556999, 0x16555555, 0x16aa1555, 0x15555555, 0x00aaaa59
	};
	uint32_t after[RPI5BT_PINCTRL_WORDS];
	unsigned pin;

	/* SD pins 30 to 35 carry the SD2 function numbers, 24 to 29 GPIO. */
	for (pin = 24; pin < 30; pin++)
		CHECK_EQ(rpi5btPinFunction(before, pin), 0);
	CHECK_EQ(rpi5btPinFunction(before, 30), 4);
	CHECK_EQ(rpi5btPinFunction(before, 31), 4);
	CHECK_EQ(rpi5btPinFunction(before, 32), 4);
	CHECK_EQ(rpi5btPinFunction(before, 33), 3);
	CHECK_EQ(rpi5btPinFunction(before, 34), 4);
	CHECK_EQ(rpi5btPinFunction(before, 35), 3);
	CHECK_EQ(rpi5btPinFunction(before, 1), 7);
	CHECK_EQ(RPI5BT_PINMUX_OFF / 4, 24 / 8);

	memcpy(after, before, sizeof(after));
	after[RPI5BT_PINMUX_OFF / 4] =
	    rpi5btPinMuxUart(before[RPI5BT_PINMUX_OFF / 4]);
	CHECK_EQ(after[3], 0x44004443u);
	CHECK_EQ(rpi5btPinFunction(after, 24), 3);
	CHECK_EQ(rpi5btPinFunction(after, 25), 4);
	CHECK_EQ(rpi5btPinFunction(after, 26), 4);
	CHECK_EQ(rpi5btPinFunction(after, 27), 4);
	/* Pins 28 to 31 (WL_ON, BT_ON, SD clock and command) are kept. */
	CHECK_EQ(rpi5btPinFunction(after, 28), 0);
	CHECK_EQ(rpi5btPinFunction(after, 29), 0);
	CHECK_EQ(rpi5btPinFunction(after, 30), 4);
	CHECK_EQ(rpi5btPinFunction(after, 31), 4);
	/* Setting twice changes nothing; restoring gives the old word. */
	CHECK_EQ(rpi5btPinMuxUart(after[3]), after[3]);
	CHECK_EQ(rpi5btPinMuxRestore(after[3], before[3]), before[3]);
	CHECK_EQ(rpi5btPinMuxRestore(0xffffffffu, 0x1234abcdu), 0xffffabcdu);
	/* Only the low 16 bits of saved count. */
	CHECK_EQ(rpi5btPinMuxRestore(0x44004443u, 0xffff0000u), 0x44000000u);
}

/*
 * Pull fields of the radio's input pins 25 (CTS) and 27 (RXD), from the same
 * twelve words: the board's own read, with the pull set by the firmware
 * (pins 24 to 29 down, 30 none, 31 to 35 up).
 */
static void
testPull(void)
{
	static const uint32_t before[RPI5BT_PINCTRL_WORDS] = {
		0x00065670, 0x11000000, 0, 0x44000000, 0x00003434, 0,
		0, 0x15556999, 0x16555555, 0x16aa1555, 0x15555555, 0x00aaaa59
	};
	uint32_t after[RPI5BT_PINCTRL_WORDS];
	char buf[RPI5BT_TEXT_LEN];
	unsigned pin;

	/* The tunable: 0 and 1, anything else is off and gets logged. */
	CHECK_EQ(rpi5btPullParse(0), RPI5BT_PULLOPT_OFF);
	CHECK_EQ(rpi5btPullParse(1), RPI5BT_PULLOPT_ON);
	CHECK_EQ(rpi5btPullParse(2), RPI5BT_PULLOPT_BAD);
	CHECK_EQ(rpi5btPullParse(-1), RPI5BT_PULLOPT_BAD);

	/* The layout, read on pins whose pull the firmware sets itself. */
	for (pin = 24; pin < 30; pin++)
		CHECK_EQ(rpi5btPullOf(before, pin), RPI5BT_PULL_DOWN);
	CHECK_EQ(rpi5btPullOf(before, 30), RPI5BT_PULL_NONE);
	for (pin = 31; pin < 36; pin++)
		CHECK_EQ(rpi5btPullOf(before, pin), RPI5BT_PULL_UP);
	CHECK_EQ(rpi5btPullOf(before, 37), RPI5BT_PULL_DOWN);
	CHECK_EQ(rpi5btPullOf(before, 38), RPI5BT_PULL_NONE);

	/* The constants agree with the layout. */
	CHECK_EQ(RPI5BT_PULL_OFF, rpi5btPullOffset(RPI5BT_PIN_CTS));
	CHECK_EQ(RPI5BT_PULL_OFF, rpi5btPullOffset(RPI5BT_PIN_RXD));
	CHECK_EQ(rpi5btPullOffset(0), 0x1cu);
	CHECK_EQ(rpi5btPullOffset(6), 0x1cu);
	CHECK_EQ(rpi5btPullOffset(7), 0x20u);
	CHECK_EQ(rpi5btPullOffset(30), 0x24u);
	CHECK_EQ(rpi5btPullOffset(47), 0x28u);
	CHECK_EQ(rpi5btPullShift(25), 4u);
	CHECK_EQ(rpi5btPullShift(27), 8u);
	CHECK_EQ(rpi5btPullShift(0), 18u);
	CHECK_EQ(RPI5BT_PULL_MASK, 0x330u);
	CHECK_EQ(RPI5BT_PULL_UPBITS, 0x220u);
	CHECK_EQ(RPI5BT_PULL_OFF / 4, 9u);

	/* Pull-up on 25 and 27 only: every other field of the word stays. */
	CHECK_EQ(before[9], 0x16aa1555u);
	CHECK_EQ(rpi5btPullUp(before[9]), 0x16aa1665u);
	memcpy(after, before, sizeof(after));
	after[RPI5BT_PULL_OFF / 4] = rpi5btPullUp(before[RPI5BT_PULL_OFF / 4]);
	CHECK_EQ(rpi5btPullOf(after, 25), RPI5BT_PULL_UP);
	CHECK_EQ(rpi5btPullOf(after, 27), RPI5BT_PULL_UP);
	CHECK_EQ(rpi5btPullOf(after, 24), RPI5BT_PULL_DOWN);
	CHECK_EQ(rpi5btPullOf(after, 26), RPI5BT_PULL_DOWN);
	CHECK_EQ(rpi5btPullOf(after, 28), RPI5BT_PULL_DOWN);
	CHECK_EQ(rpi5btPullOf(after, 30), RPI5BT_PULL_NONE);
	CHECK_EQ(rpi5btPullOf(after, 31), RPI5BT_PULL_UP);
	CHECK_EQ(rpi5btPullUp(after[9]), after[9]);
	/* A field that was none or up before ends up, too. */
	CHECK_EQ(rpi5btPullUp(0), 0x220u);
	CHECK_EQ(rpi5btPullUp(0xffffffffu), 0xffffffffu & ~0x110u);
	/* Restore gives the old word; only the two fields of saved count. */
	CHECK_EQ(rpi5btPullRestore(after[9], before[9]), before[9]);
	CHECK_EQ(rpi5btPullRestore(0xffffffffu, 0x00000110u), 0xfffffddfu);
	CHECK_EQ(rpi5btPullRestore(0x16aa1665u, 0xffffffffu), 0x16aa1775u);

	/* The state text. */
	rpi5btPullText(buf, sizeof(buf), RPI5BT_PULLSTATE_OFF, 0);
	CHECK_STR(buf, "off");
	rpi5btPullText(buf, sizeof(buf), RPI5BT_PULLSTATE_BAD, 0);
	CHECK_STR(buf, "off: bad value");
	rpi5btPullText(buf, sizeof(buf), RPI5BT_PULLSTATE_NEEDS_PINS, 0);
	CHECK_STR(buf, "off: needs hw.rpi5bt.pins=2");
	rpi5btPullText(buf, sizeof(buf), RPI5BT_PULLSTATE_BUSY, 0);
	CHECK_STR(buf, "not set: the register range is not free");
	rpi5btPullText(buf, sizeof(buf), RPI5BT_PULLSTATE_SET, 0x16aa1555u);
	CHECK_STR(buf, "pull-up set on pins 25 and 27 (was 0x110)");
	rpi5btPullText(buf, sizeof(buf), RPI5BT_PULLSTATE_DIFFERS, 0x16aa1555u);
	CHECK_STR(buf, "pull-up written, read back differs (was 0x110)");
	rpi5btPullText(buf, sizeof(buf), RPI5BT_PULLSTATE_RESTORED, 0);
	CHECK_STR(buf, "restored");
}

/* The pin controller dump: window, rows, short buffers. */
static void
testPins(void)
{
	static const uint32_t w[4] = { 0x1, 0xdeadbeef, 0, 0xffffffffu };
	char buf[64];

	CHECK(rpi5btAcpiAddr(RPI5BT_PINCTRL_DTB) == 0x107d504100ULL);
	CHECK_EQ(RPI5BT_PINCTRL_WORDS, 12);
	CHECK_EQ(RPI5BT_PINCTRL_WORDS % RPI5BT_PINS_ROW_WORDS, 0);
	CHECK_EQ(rpi5btPinsRow(buf, sizeof(buf), 0, w, 4), 50);
	CHECK_STR(buf, "pinctrl +0x00: 00000001 deadbeef 00000000 ffffffff");
	CHECK_EQ(rpi5btPinsRow(buf, sizeof(buf), 8, w, 1), 23);
	CHECK_STR(buf, "pinctrl +0x20: 00000001");
	/* Empty, too long a row, no room for the header or a word. */
	CHECK_EQ(rpi5btPinsRow(buf, sizeof(buf), 0, w, 0), 0);
	CHECK_EQ(rpi5btPinsRow(buf, sizeof(buf), 0, w, 5), 0);
	CHECK_EQ(rpi5btPinsRow(buf, 0, 0, w, 1), 0);
	CHECK_EQ(rpi5btPinsRow(buf, 10, 0, w, 1), 0);
	CHECK_EQ(rpi5btPinsRow(buf, 20, 0, w, 1), 0);
	CHECK_EQ(rpi5btPinsRow(buf, 23, 0, w, 1), 0);
	CHECK_EQ(rpi5btPinsRow(buf, 24, 0, w, 1), 23);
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
	testTexts();
	testPins();
	testPinMux();
	testPull();
	return (testDone("test_rpi5btrule"));
}
