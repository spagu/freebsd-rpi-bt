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

/* Host tests of lib/btplan.c: patch file choice and address decision. */

#include "btplan.h"
#include "testlib.h"

/* btPlanFile: explicit path, directory plus subversion, refusals. */
static void
testFile(void)
{
	char out[32];

	/* patchPath wins, even when a directory and a subversion are given. */
	CHECK_EQ(btPlanFile("/x/y.hcd", "/dir", 0x6119, out, sizeof(out)), 0);
	CHECK_STR(out, "/x/y.hcd");
	CHECK_EQ(btPlanFile("/x/y.hcd", NULL, 0xffff, out, sizeof(out)), 0);
	CHECK_STR(out, "/x/y.hcd");
	CHECK_EQ(btPlanFile("/x/y.hcd", NULL, 0, out, 9), 0);	/* fits exactly */
	CHECK_EQ(btPlanFile("/x/y.hcd", NULL, 0, out, 8), BT_PLAN_TOO_LONG);
	/* Empty path is the same as none. */
	CHECK_EQ(btPlanFile("", "/dir", 0x6119, out, sizeof(out)), 0);
	CHECK_STR(out, "/dir/BCM4345C0.hcd");
	CHECK_EQ(btPlanFile(NULL, "/dir", 0x410c, out, sizeof(out)), 0);
	CHECK_STR(out, "/dir/BCM43430B0.hcd");
	CHECK_EQ(btPlanFile(NULL, "/d", 0x2209, out, sizeof(out)), 0);
	CHECK_STR(out, "/d/BCM43430A1.hcd");
	/* No directory means the current one. */
	CHECK_EQ(btPlanFile(NULL, NULL, 0x6119, out, sizeof(out)), 0);
	CHECK_STR(out, "./BCM4345C0.hcd");
	CHECK_EQ(btPlanFile(NULL, "", 0x6119, out, sizeof(out)), 0);
	CHECK_STR(out, "./BCM4345C0.hcd");
	/* Unknown subversion. */
	CHECK_EQ(btPlanFile(NULL, "/dir", 0x1234, out, sizeof(out)),
	    BT_PLAN_NO_FILE);
	CHECK_EQ(btPlanFile("", "/dir", 0x1234, out, sizeof(out)),
	    BT_PLAN_NO_FILE);
	/* Too long at each of the three pieces: dir, slash, file name. */
	CHECK_EQ(btPlanFile(NULL, "/d", 0x6119, out, 2), BT_PLAN_TOO_LONG);
	CHECK_EQ(btPlanFile(NULL, "/d", 0x6119, out, 3), BT_PLAN_TOO_LONG);
	CHECK_EQ(btPlanFile(NULL, "/d", 0x6119, out, 4), BT_PLAN_TOO_LONG);
	CHECK_EQ(btPlanFile(NULL, "/d", 0x6119, out, 16), BT_PLAN_TOO_LONG);
	CHECK_EQ(btPlanFile(NULL, "/d", 0x6119, out, 17), 0);
	CHECK_STR(out, "/d/BCM4345C0.hcd");
}

/* btPlanAddress: every branch of the decision. */
static void
testAddress(void)
{
	struct btAddr want, cur, out, own, def;

	btAddrParse("b8:27:eb:12:34:56", &want);
	btAddrParse("b8:27:eb:aa:bb:cc", &own);
	btAddrParse("43:45:c0:00:1f:ac", &def);
	memset(&out, 0, sizeof(out));
	/* Asked for an address the radio does not have: write it. */
	CHECK_EQ(btPlanAddress(&want, NULL, &def, &out), 1);
	CHECK_MEM(out.b, want.b, 6);
	CHECK_EQ(btPlanAddress(&want, "0000000000123456", &own, &out), 1);
	/* Asked for the one it has: nothing to do. */
	cur = want;
	memset(&out, 0, sizeof(out));
	CHECK_EQ(btPlanAddress(&want, NULL, &cur, &out), 0);
	CHECK_EQ(out.b[0], 0);
	/* Nothing asked, no serial: leave alone, default or not. */
	CHECK_EQ(btPlanAddress(NULL, NULL, &def, &out), 0);
	CHECK_EQ(btPlanAddress(NULL, NULL, &own, &out), 0);
	/* Serial given but the radio has its own address: leave alone. */
	CHECK_EQ(btPlanAddress(NULL, "0000000000123456", &own, &out), 0);
	/* Serial given and a default address: derive. */
	CHECK_EQ(btPlanAddress(NULL, "0000000000123456", &def, &out), 1);
	btAddrParse("b8:27:eb:b8:9e:fc", &want);
	CHECK_MEM(out.b, want.b, 6);
	/* The radio shows the derived address already: not a default one. */
	cur = want;
	btAddrParse("00:00:00:00:00:00", &def);
	CHECK_EQ(btPlanAddress(NULL, "0000000000123456", &def, &out), 1);
	CHECK_EQ(btPlanAddress(NULL, "0000000000123456", &cur, &out), 0);
	/* Unusable serial matters only when it would be used. */
	CHECK_EQ(btPlanAddress(NULL, "nonsense", &def, &out), BT_PLAN_BAD_SERIAL);
	CHECK_EQ(btPlanAddress(NULL, "nonsense", &own, &out), 0);
	/* Another default-looking current address: still derived. */
	btAddrParse("43:43:00:00:00:00", &cur);
	CHECK_EQ(btAddrIsDefault(&cur), 1);
	CHECK_EQ(btPlanAddress(NULL, "0000000000123456", &cur, &out), 1);
}

int
main(void)
{
	testFile();
	testAddress();
	return (testDone("test_btplan"));
}
