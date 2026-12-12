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

/* Host tests of the bring-up: sleep, speed, patch directory, trace. */

#include <fcntl.h>
#include <termios.h>

#include "btbringup.h"
#include "btuartint.h"
#include "hcd.h"
#include "testrig.h"

static const uint8_t sleepOff[12] = { 0x00, 0x02, 0x02, 0x01, 0x00, 0x01,
    0x01, 0x00, 0x00, 0x00, 0x00, 0x01 };

/* Sleep setting and speed change, in the order of docs/chip.md. */
static void
testOptions(const char *patch)
{
	static const uint8_t b921[] = { 0x00, 0x00, 0x00, 0x10, 0x0e, 0x00 };
	static const uint8_t b3m[] = { 0x00, 0x00, 0xc0, 0xc6, 0x2d, 0x00 };
	static const uint8_t b4m[] = { 0x00, 0x00, 0x00, 0x09, 0x3d, 0x00 };
	static const uint8_t clock48[] = { 0x01 };
	static const uint16_t sleepOps[] = { BASE_OPS, BT_BCM_SET_SLEEP };
	static const uint16_t speedOps[] = { BASE_OPS, BT_BCM_UPDATE_BAUD,
	    BT_HCI_READ_LOCAL_VERSION };
	static const uint16_t bothOps[] = { BASE_OPS, BT_BCM_SET_SLEEP,
	    BT_BCM_UPDATE_BAUD, BT_HCI_READ_LOCAL_VERSION };
	static const uint16_t clockOps[] = { BASE_OPS, BT_BCM_SET_SLEEP,
	    BT_BCM_WRITE_UART_CLOCK, BT_BCM_UPDATE_BAUD,
	    BT_HCI_READ_LOCAL_VERSION };
	struct btBringupOpts o;
	struct btBringupResult res;
	struct termios t;
	struct rig g;
	uint32_t speeds[] = { 0, 115200 };
	size_t i;

	memset(&o, 0, sizeof(o));
	o.patchPath = patch;
	o.setSleepOff = 1;
	rigUp(&g, 1);
	CHECK_EQ(btBringup(&g.u, &o, &res), BT_OK);
	expectOps(&g.r, sleepOps, sizeof(sleepOps) / sizeof(sleepOps[0]));
	expectParams(&g.r, 11, sleepOff, sizeof(sleepOff));
	rigDown(&g);
	/* No speed change for 0 and for the default speed. */
	o.setSleepOff = 0;
	for (i = 0; i < 2; i++) {
		o.speed = speeds[i];
		rigUp(&g, 1);
		CHECK_EQ(btBringup(&g.u, &o, &res), BT_OK);
		CHECK_EQ(frLogCount(&g.r), 11);
		rigDown(&g);
	}
	o.speed = 921600;
	rigUp(&g, 1);
	CHECK_EQ(btBringup(&g.u, &o, &res), BT_OK);
	expectOps(&g.r, speedOps, sizeof(speedOps) / sizeof(speedOps[0]));
	expectParams(&g.r, 11, b921, 6);
	CHECK_EQ(tcgetattr(g.u.fd, &t), 0);
#ifndef __FreeBSD__
	/* A FreeBSD pty keeps 115200 for every speed set (measured). */
	CHECK(cfgetospeed(&t) == btSpeedConst(921600));
#endif
	rigDown(&g);
	o.speed = 3000000;			/* not above the limit: no clock */
	o.setSleepOff = 1;
	rigUp(&g, 1);
	CHECK_EQ(btBringup(&g.u, &o, &res), BT_OK);
	expectOps(&g.r, bothOps, sizeof(bothOps) / sizeof(bothOps[0]));
	expectParams(&g.r, 12, b3m, 6);
	rigDown(&g);
	o.speed = 4000000;			/* above: Write UART Clock first */
	rigUp(&g, 1);
#ifdef __FreeBSD__
	CHECK_EQ(btBringup(&g.u, &o, &res), BT_OK);
	expectOps(&g.r, clockOps, sizeof(clockOps) / sizeof(clockOps[0]));
#else
	CHECK_EQ(btBringup(&g.u, &o, &res), BT_ERR_ARG);	/* no B4000000 here */
	CHECK_STR(res.stage, "speed-host");
	expectOps(&g.r, clockOps, sizeof(clockOps) / sizeof(clockOps[0]) - 1);
#endif
	expectParams(&g.r, 12, clock48, 1);
	expectParams(&g.r, 13, b4m, 6);
	rigDown(&g);
}

/* The patch comes from patchDir by the subversion of the radio. */
static void
testPatchDir(void)
{
	static const char *const names[] = { "BCM4345C0.hcd", "BCM43430B0.hcd" };
	uint8_t file[256];
	char dir[64], path[128];
	struct btBringupOpts o;
	struct btBringupResult res;
	struct rig g;
	size_t n;

	tmpDir(dir);
	n = hcdBuild(file, 3);
	tmpWrite(dir, names[0], file, n, path);
	n = hcdBuild(file, 5);
	tmpWrite(dir, names[1], file, n, path);
	memset(&o, 0, sizeof(o));
	o.patchDir = dir;
	rigUp(&g, 1);
	CHECK_EQ(btBringup(&g.u, &o, &res), BT_OK);
	CHECK_EQ(res.recordsSent, 4);
	rigDown(&g);
	rigUp(&g, 1);
	g.r.subversion = 0x410c;
	CHECK_EQ(btBringup(&g.u, &o, &res), BT_OK);
	CHECK_EQ(res.recordsSent, 6);
	CHECK_EQ(res.before.lmpSubversion, 0x410c);
	rigDown(&g);
	tmpClean(dir, names, 2);
}

/* The trace option reaches the line; bad arguments are refused. */
static void
testTraceAndArgs(const char *patch)
{
	struct btBringupOpts o;
	struct btBringupResult res;
	struct rig g;
	int saved, nul;

	memset(&o, 0, sizeof(o));
	o.patchPath = patch;
	o.trace = 1;
	rigUp(&g, 1);
	saved = dup(2);
	nul = open("/dev/null", O_WRONLY);
	dup2(nul, 2);
	CHECK_EQ(btBringup(&g.u, &o, &res), BT_OK);
	dup2(saved, 2);
	close(saved);
	close(nul);
	CHECK_EQ(g.u.trace, 1);
	CHECK_EQ(btBringup(NULL, &o, &res), BT_ERR_ARG);
	CHECK_EQ(btBringup(&g.u, NULL, &res), BT_ERR_ARG);
	CHECK_EQ(btBringup(&g.u, &o, NULL), BT_ERR_ARG);
	rigDown(&g);
}

/* The waits: asked for through opts->waits, the defaults when it is NULL. */
static void
testWaits(const char *patch)
{
	struct btBringupOpts o;
	struct btBringupResult res;
	struct btBringupWaits w;
	struct rig g;

	memset(&o, 0, sizeof(o));
	o.patchPath = patch;
	w.resetMs = 0;
	w.minidriverMs = 0;
	w.launchMs = 0;
	o.waits = &w;
	rigUp(&g, 1);
	CHECK_EQ(btBringup(&g.u, &o, &res), BT_OK);
	CHECK(gap(&g.r, 0, 1) < 50);
	CHECK(gap(&g.r, 3, 4) < 25);
	CHECK(gap(&g.r, 7, 8) < 100);
	CHECK(gap(&g.r, 8, 9) < 50);
	rigDown(&g);

	w.resetMs = 140;
	w.minidriverMs = 90;
	w.launchMs = 300;
	rigUp(&g, 1);
	CHECK_EQ(btBringup(&g.u, &o, &res), BT_OK);
	CHECK(gap(&g.r, 0, 1) >= 140);		/* after the first Reset */
	CHECK(gap(&g.r, 3, 4) >= 90);
	CHECK(gap(&g.r, 7, 8) >= 300);
	CHECK(gap(&g.r, 8, 9) >= 140);		/* after the second Reset */
	rigDown(&g);

	/* The defaults are the documented figures. */
	btBringupWaitsDefault(&w);
	CHECK_EQ(w.resetMs, 100);
	CHECK_EQ(w.minidriverMs, 50);
	CHECK_EQ(w.launchMs, 250);
	rigUp(&g, 1);
	CHECK_EQ(btBringup(&g.u, &o, &res), BT_OK);
	CHECK(gap(&g.r, 0, 1) >= 100);
	CHECK(gap(&g.r, 3, 4) >= 50);
	CHECK(gap(&g.r, 7, 8) >= 250);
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
	testOptions(path);
	testTraceAndArgs(path);
	testWaits(path);
	testPatchDir();
	tmpClean(dir, names, 1);
	return (testDone("test_btbringup_opts"));
}
