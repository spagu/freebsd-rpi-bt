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


/* Host tests of lib/btwait.c: the wait defaults and the parser of -r, -m, -l, -w. */

#include "btwait.h"
#include "testlib.h"

/* Accepted values: the whole range, decimal, nothing else. */
static void
testAccepted(void)
{
	unsigned ms = 77;

	CHECK_EQ(btParseWaitMs("0", &ms), 0);
	CHECK_EQ(ms, 0);
	CHECK_EQ(btParseWaitMs("100", &ms), 0);
	CHECK_EQ(ms, 100);
	CHECK_EQ(btParseWaitMs("007", &ms), 0);
	CHECK_EQ(ms, 7);
	CHECK_EQ(btParseWaitMs("10000", &ms), 0);
	CHECK_EQ(ms, BT_WAIT_MAX_MS);
}

/* Refused values leave the result alone. */
static void
testRefused(void)
{
	static const char *const bad[] = {
		"", "-1", "-0", "+5", " 5", "5 ", "5ms", "0x10", "1.5", "abc",
		"10001", "4294967296", "99999999999999999999999",
	};
	unsigned ms = 77;
	size_t i;

	for (i = 0; i < sizeof(bad) / sizeof(bad[0]); i++) {
		CHECK_EQ(btParseWaitMs(bad[i], &ms), -1);
		CHECK_EQ(ms, 77);
	}
	CHECK_EQ(btParseWaitMs(NULL, &ms), -1);
	CHECK_EQ(btParseWaitMs("5", NULL), -1);
}

/* The defaults are what the tools always used. */
static void
testDefaults(void)
{
	CHECK_EQ(BT_WAIT_RESET_MS, 100);
	CHECK_EQ(BT_WAIT_MINIDRIVER_MS, 50);
	CHECK_EQ(BT_WAIT_LAUNCH_MS, 250);
	CHECK_EQ(BT_WAIT_POWER_MS, 150);
}

int
main(void)
{
	testAccepted();
	testRefused();
	testDefaults();
	return (testDone("test_btwait"));
}
