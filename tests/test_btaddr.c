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

/* Host tests of lib/btaddr.c: parse, format, default addresses, serial rule. */

#include "btaddr.h"
#include "testlib.h"

/* Parse and format round trips, wire order, refusals. */
static void
testParseFormat(void)
{
	static const char *bad[] = {
		"", "b8:27:eb:12:34:5", "b8:27:eb:12:34:56:", "b8:27:eb:12:34:566",
		"b8-27-eb-12-34-56", "b8:27:eb:12:34:5g", "g8:27:eb:12:34:56",
		"b8:27:eb:12:3g:56", "b8:27:eb:1x:34:56", "b8:27:eb:12:34 56",
		"b8:27:eb:12:34:5 ", "b827eb123456xxxxx",
	};
	struct btAddr a, keep;
	char text[18];
	size_t i;

	memset(&a, 0x55, sizeof(a));
	CHECK_EQ(btAddrParse("b8:27:eb:12:34:56", &a), 0);
	/* b[0] is the least significant byte, as on the wire. */
	CHECK(a.b[0] == 0x56 && a.b[1] == 0x34 && a.b[2] == 0x12 &&
	    a.b[3] == 0xeb && a.b[4] == 0x27 && a.b[5] == 0xb8);
	btAddrFormat(&a, text);
	CHECK_STR(text, "b8:27:eb:12:34:56");
	CHECK_EQ(btAddrParse("AB:CD:EF:01:23:45", &a), 0);
	btAddrFormat(&a, text);
	CHECK_STR(text, "ab:cd:ef:01:23:45");
	CHECK_EQ(btAddrParse("00:00:00:00:00:00", &a), 0);
	btAddrFormat(&a, text);
	CHECK_STR(text, "00:00:00:00:00:00");
	memset(&keep, 0x55, sizeof(keep));
	a = keep;
	for (i = 0; i < sizeof(bad) / sizeof(bad[0]); i++) {
		CHECK_EQ(btAddrParse(bad[i], &a), -1);
		CHECK_MEM(a.b, keep.b, 6);	/* untouched on failure */
	}
	CHECK_EQ(btAddrParse(NULL, &a), -1);
	CHECK_EQ(btAddrParse("b8:27:eb:12:34:56", NULL), -1);
}

/* Each default ("unset") address, and ones that are not. */
static void
testDefault(void)
{
	static const char *yes[] = {
		"43:43:a1:12:1f:ac", "43:43:b0:37:1f:ac", "43:45:c0:00:1f:ac",
		"43:45:c5:00:1f:ac", "43:43:00:00:00:00", "43:45:ff:ff:ff:ff",
		"aa:aa:aa:aa:aa:aa", "00:00:00:00:00:00",
	};
	static const char *no[] = {
		"b8:27:eb:12:34:56", "43:44:a1:12:1f:ac", "44:43:a1:12:1f:ac",
		"42:43:a1:12:1f:ac", "aa:aa:aa:aa:aa:ab", "ab:aa:aa:aa:aa:aa",
		"00:00:00:00:00:01", "01:00:00:00:00:00", "43:46:00:00:00:00",
	};
	struct btAddr a;
	size_t i;

	for (i = 0; i < sizeof(yes) / sizeof(yes[0]); i++) {
		CHECK_EQ(btAddrParse(yes[i], &a), 0);
		CHECK_EQ(btAddrIsDefault(&a), 1);
	}
	for (i = 0; i < sizeof(no) / sizeof(no[0]); i++) {
		CHECK_EQ(btAddrParse(no[i], &a), 0);
		CHECK_EQ(btAddrIsDefault(&a), 0);
	}
}

/* The serial rule: tail bytes XOR 0xaa behind b8:27:eb. */
static void
testSerial(void)
{
	static const char *unusable[] = {
		"", "0000000012345", "00000000123456", "000000001234567",
		"00000000001234569", "00000000123456xg", "g000000012345678",
		"0000000000123456x", "0000000000123456 x", "0000000000123456\n\nx",
		"zzzzzzzzzzzzzzzz",
	};
	struct btAddr a, keep;
	char text[18];
	size_t i;

	/* Digits 9..16 are 00123456: digits 3 to 8 of those, 12 34 56. */
	CHECK_EQ(btAddrFromSerial("0000000000123456", &a), 0);
	btAddrFormat(&a, text);
	CHECK_STR(text, "b8:27:eb:b8:9e:fc");	/* the example of chip.md */
	/* Wire order: Write_BD_ADDR parameters 56^aa 34^aa 12^aa eb 27 b8. */
	CHECK(a.b[0] == 0xfc && a.b[1] == 0x9e && a.b[2] == 0xb8 &&
	    a.b[3] == 0xeb && a.b[4] == 0x27 && a.b[5] == 0xb8);
	/* The first eight digits and the last two are ignored. */
	CHECK_EQ(btAddrFromSerial("ffffffff00123499", &a), 0);
	btAddrFormat(&a, text);
	CHECK_STR(text, "b8:27:eb:b8:9e:33");
	CHECK_EQ(btAddrFromSerial("100000001a2b3c4d", &a), 0);
	btAddrFormat(&a, text);
	CHECK_STR(text, "b8:27:eb:81:96:e7");
	/* Upper-case digits, trailing whitespace as ofwdump prints it. */
	CHECK_EQ(btAddrFromSerial("0000000012AbCdEf \t\r\n", &a), 0);
	btAddrFormat(&a, text);
	CHECK_STR(text, "b8:27:eb:01:67:45");
	memset(&keep, 0x55, sizeof(keep));
	a = keep;
	for (i = 0; i < sizeof(unusable) / sizeof(unusable[0]); i++) {
		CHECK_EQ(btAddrFromSerial(unusable[i], &a), -1);
		CHECK_MEM(a.b, keep.b, 6);
	}
	CHECK_EQ(btAddrFromSerial(NULL, &a), -1);
	CHECK_EQ(btAddrFromSerial("0000000000123456", NULL), -1);
}

int
main(void)
{
	testParseFormat();
	testDefault();
	testSerial();
	return (testDone("test_btaddr"));
}
