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

/* Host tests of the bring-up: the order of commands, waits, options. */

#include <fcntl.h>
#include <termios.h>

#include "btbringup.h"
#include "btuartint.h"
#include "hcd.h"
#include "testrig.h"

#define SERIAL "0000000000123456"	/* gives b8:27:eb:b8:9e:fc */

/* The plain run: order, bytes, waits, result. */
static void
testPlain(const char *patch, const uint8_t *file, size_t fileLen)
{
	static const uint16_t ops[] = { BASE_OPS };
	static const uint8_t launch[] = { 0xff, 0xff, 0xff, 0xff };
	struct btBringupOpts o;
	struct btBringupResult res;
	struct rig g;
	struct btAddr def;
	size_t off = 0, i;
	struct hcdRecord rec;

	memset(&o, 0, sizeof(o));
	o.patchPath = patch;
	rigUp(&g, 1);
	CHECK_EQ(btBringup(&g.u, &o, &res), BT_OK);
	CHECK_STR(res.stage, "done");
	CHECK_EQ(res.recordsSent, 4);
	CHECK_EQ(res.failedRecord, 0);
	CHECK_EQ(res.before.lmpSubversion, 0x6119);
	CHECK_EQ(res.before.hciRevision, 0x0001);
	CHECK_EQ(res.after.hciRevision, 0x2222);
	btAddrParse("43:45:c0:00:1f:ac", &def);
	CHECK_MEM(res.addr.b, def.b, 6);	/* no address given: left alone */
	expectOps(&g.r, ops, sizeof(ops) / sizeof(ops[0]));
	for (i = 4; i < 7; i++) {		/* the records, as in the file */
		CHECK_EQ(hcdNext(file, fileLen, &off, &rec), 1);
		expectParams(&g.r, i, rec.payload, rec.len);
	}
	expectParams(&g.r, 7, launch, 4);
	CHECK_EQ(frLogAt(&g.r, 0)->len, 4);
	CHECK_EQ(frLogAt(&g.r, 3)->pkt[1], 0x2e);	/* 01 2e fc 00 */
	CHECK_EQ(frLogAt(&g.r, 3)->pkt[2], 0xfc);
	/* The waits of docs/chip.md between the commands, as lower bounds. */
	CHECK(gap(&g.r, 0, 1) >= 100);		/* after HCI_Reset */
	CHECK(gap(&g.r, 3, 4) >= 50);		/* after Download Minidriver */
	CHECK(gap(&g.r, 7, 8) >= 250);		/* after Launch RAM */
	CHECK(gap(&g.r, 8, 9) >= 100);		/* after the second Reset */
	CHECK_EQ(g.u.trace, 0);
	rigDown(&g);
}

/* Address rules: asked, derived from the serial, already right, own. */
static void
testAddress(const char *patch)
{
	static const uint8_t derived[] = { 0xfc, 0x9e, 0xb8, 0xeb, 0x27, 0xb8 };
	static const uint8_t asked[] = { 0x56, 0x34, 0x12, 0xeb, 0x27, 0xb8 };
	static const uint16_t withWrite[] = { BASE_OPS, BT_BCM_WRITE_BD_ADDR,
	    BT_HCI_RESET, BT_HCI_READ_BD_ADDR };
	static const uint16_t plain[] = { BASE_OPS };
	struct btBringupOpts o;
	struct btBringupResult res;
	struct btAddr want;
	struct rig g;

	memset(&o, 0, sizeof(o));
	o.patchPath = patch;
	o.serial = SERIAL;
	rigUp(&g, 1);
	CHECK_EQ(btBringup(&g.u, &o, &res), BT_OK);
	expectOps(&g.r, withWrite, sizeof(withWrite) / sizeof(withWrite[0]));
	expectParams(&g.r, 11, derived, 6);
	CHECK_MEM(res.addr.b, derived, 6);
	CHECK_MEM(g.r.addr.b, derived, 6);
	CHECK(gap(&g.r, 12, 13) >= 100);	/* the reset after the write */
	rigDown(&g);
	/* An address asked for wins over the serial. */
	btAddrParse("b8:27:eb:12:34:56", &want);
	o.addr = &want;
	rigUp(&g, 1);
	CHECK_EQ(btBringup(&g.u, &o, &res), BT_OK);
	expectParams(&g.r, 11, asked, 6);
	CHECK_MEM(res.addr.b, asked, 6);
	rigDown(&g);
	/* The radio already has the address asked for: nothing is written. */
	rigUp(&g, 1);
	g.r.addr = want;
	CHECK_EQ(btBringup(&g.u, &o, &res), BT_OK);
	expectOps(&g.r, plain, sizeof(plain) / sizeof(plain[0]));
	rigDown(&g);
	/* The radio has an address of its own, only a serial given. */
	o.addr = NULL;
	rigUp(&g, 1);
	btAddrParse("b8:27:eb:aa:bb:cc", &g.r.addr);
	CHECK_EQ(btBringup(&g.u, &o, &res), BT_OK);
	expectOps(&g.r, plain, sizeof(plain) / sizeof(plain[0]));
	rigDown(&g);
}

int
main(void)
{
	static const char *const names[] = { "p.hcd" };
	uint8_t file[256];
	char dir[64], path[128];
	size_t n;

	tmpDir(dir);
	n = hcdBuild(file, 3);
	tmpWrite(dir, names[0], file, n, path);
	testPlain(path, file, n);
	testAddress(path);
	tmpClean(dir, names, 1);
	return (testDone("test_btbringup"));
}
