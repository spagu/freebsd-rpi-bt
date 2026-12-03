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

/* Host tests of the bring-up: unusable files, line switch, retry after timeout. */

#include <errno.h>

#include "btbringup.h"
#include "hcd.h"
#include "testrig.h"

/* Nothing is sent when the file cannot be used. */
static void
testFileStages(void)
{
	static const char *const names[] = { "e.hcd", "t.hcd", "n.hcd", "r.hcd" };
	uint8_t file[256];
	char dir[64], path[128], longPath[1100];
	struct btBringupOpts o;
	struct btBringupResult res;
	struct rig g;
	size_t n;

	tmpDir(dir);
	memset(&o, 0, sizeof(o));
	n = 0;
	tmpWrite(dir, names[0], file, 0, path);			/* empty */
	rigUp(&g, 1);
	o.patchPath = path;
	CHECK_EQ(btBringup(&g.u, &o, &res), BT_ERR_PROTO);
	CHECK_STR(res.stage, "patch-validate");
	CHECK_EQ(frLogCount(&g.r), 3);		/* reset, version, address */
	n = hcdBuild(file, 3);
	tmpWrite(dir, names[1], file, n - 2, path);		/* truncated */
	CHECK_EQ(btBringup(&g.u, &o, &res), BT_ERR_PROTO);
	CHECK_STR(res.stage, "patch-validate");
	CHECK_EQ(frCountOpcode(&g.r, BT_BCM_DOWNLOAD_MINIDRIVER), 0);
	n = hcdAdd(file, 0, BT_BCM_WRITE_RAM, 8, 1);
	tmpWrite(dir, names[2], file, n, path);			/* no launch */
	CHECK_EQ(btBringup(&g.u, &o, &res), BT_ERR_PROTO);
	CHECK_STR(res.stage, "patch-validate");
	/* Missing file, too long a name, unknown subversion, none given. */
	o.patchPath = "/nonexistent/p.hcd";
	CHECK_EQ(btBringup(&g.u, &o, &res), BT_ERR_IO);
	CHECK_STR(res.stage, "patch-file");
	memset(longPath, 'x', sizeof(longPath) - 1);
	longPath[sizeof(longPath) - 1] = '\0';
	o.patchPath = longPath;
	CHECK_EQ(btBringup(&g.u, &o, &res), BT_ERR_ARG);
	CHECK_STR(res.stage, "patch-file");
	o.patchPath = NULL;
	o.patchDir = dir;
	CHECK_EQ(btBringup(&g.u, &o, &res), BT_ERR_IO);	/* no BCM4345C0.hcd */
	CHECK_STR(res.stage, "patch-file");
	g.r.subversion = 0x1111;
	CHECK_EQ(btBringup(&g.u, &o, &res), BT_ERR_ARG);
	CHECK_STR(res.stage, "patch-file");
	CHECK_EQ(frCountOpcode(&g.r, BT_BCM_DOWNLOAD_MINIDRIVER), 0);
	rigDown(&g);
	tmpClean(dir, names, 3);
}

/* OS failures when the host line is switched. */
static void
testLineSwitch(void)
{
	uint8_t file[256];
	char dir[64], path[128];
	static const char *const names[] = { "p.hcd" };
	struct btBringupOpts o;
	struct btBringupResult res;
	struct rig g;
	size_t n;

	tmpDir(dir);
	n = hcdBuild(file, 2);
	tmpWrite(dir, names[0], file, n, path);
	memset(&o, 0, sizeof(o));
	o.patchPath = path;
	rigUp(&g, 1);
	fault.tcsetattr.at = 1;		/* back to 115200 after the launch */
	fault.tcsetattr.err = EIO;
	CHECK_EQ(btBringup(&g.u, &o, &res), BT_ERR_IO);
	CHECK_STR(res.stage, "host-speed");
	CHECK_EQ(res.recordsSent, 3);
	rigDown(&g);
	rigUp(&g, 1);
	fault.tcflush.at = 1;
	fault.tcflush.err = EIO;
	CHECK_EQ(btBringup(&g.u, &o, &res), BT_ERR_IO);
	CHECK_STR(res.stage, "host-speed");
	rigDown(&g);
	o.speed = 921600;
	rigUp(&g, 1);
	fault.tcsetattr.at = 2;		/* the switch to the final speed */
	fault.tcsetattr.err = EIO;
	CHECK_EQ(btBringup(&g.u, &o, &res), BT_ERR_IO);
	CHECK_STR(res.stage, "speed-host");
	CHECK_EQ(frCountOpcode(&g.r, BT_BCM_UPDATE_BAUD), 1);
	CHECK_EQ(frCountOpcode(&g.r, BT_HCI_READ_LOCAL_VERSION), 2);
	rigDown(&g);
	tmpClean(dir, names, 1);
}

/* A late answer of a timed out attempt is not the answer to the retry. */
static void
testRetryNotStale(void)
{
	static const uint8_t other[] = { 6, 9, 9, 6, 0x0f, 0, 0x0c, 0x41 };
	uint8_t file[256];
	char dir[64], path[128];
	static const char *const names[] = { "p.hcd" };
	struct btBringupOpts o;
	struct btBringupResult res;
	struct fakeRule rl;
	struct rig g;
	size_t n;

	tmpDir(dir);
	n = hcdBuild(file, 2);
	tmpWrite(dir, names[0], file, n, path);
	memset(&o, 0, sizeof(o));
	o.patchPath = path;
	rl = rule(BT_HCI_READ_LOCAL_VERSION, 1);
	rl.delayMs = 1500;		/* answers long after the 1 s timeout */
	rigUp(&g, 1);
	frAddRule(&g.r, &rl);
	rl = rule(BT_HCI_READ_LOCAL_VERSION, 2);
	rl.useRet = 1;
	rl.ret = other;
	rl.retLen = sizeof(other);
	frAddRule(&g.r, &rl);
	CHECK_EQ(btBringup(&g.u, &o, &res), BT_ERR_TIMEOUT);
	CHECK_STR(res.stage, "version");
	btSleepMs(900);			/* the stale answer arrives meanwhile */
	CHECK_EQ(btBringup(&g.u, &o, &res), BT_OK);
	CHECK_EQ(res.before.lmpSubversion, 0x410c);	/* the retry's own */
	CHECK_EQ(res.before.hciRevision, 0x0909);
	rigDown(&g);
	tmpClean(dir, names, 1);
}

int
main(void)
{
	testFileStages();
	testLineSwitch();
	testRetryNotStale();
	return (testDone("test_btbringup_file"));
}
