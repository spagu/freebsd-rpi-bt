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

/* Host tests of the bring-up: every failure stage and what it reports. */

#include <errno.h>

#include "btbringup.h"
#include "hcd.h"
#include "testrig.h"

#define SERIAL "0000000000123456"

/* One step that can fail: the rule that breaks it and what is expected. */
struct step {
	uint16_t op;		/* the command that gets no or a bad answer */
	unsigned nth;		/* which occurrence of that opcode */
	const char *stage;
	size_t failedRecord;	/* 1-based, 0 = not a record */
	size_t recordsSent;
	uint32_t speed;		/* final speed to ask for */
};

static const struct step steps[] = {
	{ BT_HCI_RESET, 1, "reset", 0, 0, 921600 },
	{ BT_HCI_READ_LOCAL_VERSION, 1, "version", 0, 0, 921600 },
	{ BT_HCI_READ_BD_ADDR, 1, "address-read", 0, 0, 921600 },
	{ BT_BCM_DOWNLOAD_MINIDRIVER, 1, "minidriver", 0, 0, 921600 },
	{ BT_BCM_WRITE_RAM, 1, "patch-record", 1, 0, 921600 },
	{ BT_BCM_WRITE_RAM, 3, "patch-record", 3, 2, 921600 },
	{ BT_BCM_LAUNCH_RAM, 1, "launch", 4, 3, 921600 },
	{ BT_HCI_RESET, 2, "reset-after", 0, 4, 921600 },
	{ BT_HCI_READ_LOCAL_VERSION, 2, "version-after", 0, 4, 921600 },
	{ BT_HCI_READ_BD_ADDR, 2, "address-read", 0, 4, 921600 },
	{ BT_BCM_WRITE_BD_ADDR, 1, "address-write", 0, 4, 921600 },
	{ BT_HCI_RESET, 3, "address-reset", 0, 4, 921600 },
	{ BT_HCI_READ_BD_ADDR, 3, "address-check", 0, 4, 921600 },
	{ BT_BCM_SET_SLEEP, 1, "sleep", 0, 4, 921600 },
	{ BT_BCM_WRITE_UART_CLOCK, 1, "speed-clock", 0, 4, 4000000 },
	{ BT_BCM_UPDATE_BAUD, 1, "speed-baud", 0, 4, 921600 },
	{ BT_HCI_READ_LOCAL_VERSION, 3, "speed-check", 0, 4, 921600 },
};

/* Run the bring-up with the step's answer broken; check the report. */
static void
runStep(const struct step *s, int silent)
{
	uint8_t file[256];
	char dir[64], path[128];
	static const char *const names[] = { "p.hcd" };
	struct btBringupOpts o;
	struct btBringupResult res;
	struct fakeRule rl;
	struct rig g;
	size_t n, last;
	int rc;

	tmpDir(dir);
	n = hcdBuild(file, 3);
	tmpWrite(dir, names[0], file, n, path);
	memset(&o, 0, sizeof(o));
	o.patchPath = path;
	o.serial = SERIAL;
	o.setSleepOff = 1;
	o.speed = s->speed;
	rl = rule(s->op, s->nth);
	rl.silent = silent;
	rl.status = silent ? 0 : 0x01;
	rigUp(&g, 1);
	frAddRule(&g.r, &rl);
	rc = btBringup(&g.u, &o, &res);
	CHECK_EQ(rc, silent ? BT_ERR_TIMEOUT : BT_ERR_STATUS);
	if (strcmp(res.stage, s->stage) != 0 || rc == BT_OK)
		printf("  step %s nth %u silent %d: stage %s\n", s->stage,
		    s->nth, silent, res.stage);
	CHECK_STR(res.stage, s->stage);
	CHECK_EQ(res.failedRecord, s->failedRecord);
	CHECK_EQ(res.recordsSent, s->recordsSent);
	if (!silent)
		CHECK_EQ(g.u.lastStatus, 0x01);
	/* Nothing is sent after the failed command. */
	last = frLogCount(&g.r);
	CHECK(last > 0);
	if (last > 0) {
		CHECK_EQ(frLogOpcode(frLogAt(&g.r, last - 1)), s->op);
		CHECK_EQ(frCountOpcode(&g.r, s->op), s->nth);
	}
	rigDown(&g);
	tmpClean(dir, names, 1);
}

/* Child entry: arg is the step index times two plus the silent flag. */
static void
stepChild(void *arg)
{
	size_t v = (size_t)arg;

	runStep(&steps[v / 2], (int)(v % 2));
}

/* Timeout and bad status at every step, the cases running side by side. */
static void
testSteps(void)
{
	size_t i;

	for (i = 0; i < 2 * (sizeof(steps) / sizeof(steps[0])); i++)
		testSpawn(stepChild, (void *)i);
	testWaitAll();
}

/* Command Status with an error, and answers too short to use. */
static void
testOddAnswers(void)
{
	static const uint8_t shortVersion[] = { 0, 6, 0, 0, 6, 0x0f, 0 };
	static const uint8_t shortAddr[] = { 1, 2, 3, 4, 5 };
	uint8_t file[256];
	char dir[64], path[128];
	static const char *const names[] = { "p.hcd" };
	struct btBringupOpts o;
	struct btBringupResult res;
	struct fakeRule rl;
	struct rig g;
	size_t n, i;
	static const struct {
		uint16_t op;
		unsigned nth;
		const char *stage;
		const uint8_t *ret;
		size_t retLen;
	} odd[] = {
		{ BT_HCI_READ_LOCAL_VERSION, 1, "version", shortVersion, 7 },
		{ BT_HCI_READ_LOCAL_VERSION, 2, "version-after", shortVersion, 7 },
		{ BT_HCI_READ_BD_ADDR, 1, "address-read", shortAddr, 5 },
		{ BT_HCI_READ_BD_ADDR, 2, "address-read", shortAddr, 5 },
		{ BT_HCI_READ_BD_ADDR, 3, "address-check", shortAddr, 5 },
	};

	tmpDir(dir);
	n = hcdBuild(file, 3);
	tmpWrite(dir, names[0], file, n, path);
	memset(&o, 0, sizeof(o));
	o.patchPath = path;
	o.serial = SERIAL;
	for (i = 0; i < sizeof(odd) / sizeof(odd[0]); i++) {
		rl = rule(odd[i].op, odd[i].nth);
		rl.useRet = 1;
		rl.ret = odd[i].ret;
		rl.retLen = odd[i].retLen;
		rigUp(&g, 1);
		frAddRule(&g.r, &rl);
		CHECK_EQ(btBringup(&g.u, &o, &res), BT_ERR_PROTO);
		CHECK_STR(res.stage, odd[i].stage);
		rigDown(&g);
	}
	/* Command Status with an error for a record. */
	rl = rule(BT_BCM_WRITE_RAM, 2);
	rl.useCmdStatus = 1;
	rl.cmdStatus = 0x0c;
	rigUp(&g, 1);
	frAddRule(&g.r, &rl);
	CHECK_EQ(btBringup(&g.u, &o, &res), BT_ERR_STATUS);
	CHECK_STR(res.stage, "patch-record");
	CHECK_EQ(res.failedRecord, 2);
	CHECK_EQ(g.u.lastStatus, 0x0c);
	rigDown(&g);
	tmpClean(dir, names, 1);
}

/* The written address is not what the radio reports afterwards. */
static void
testAddressMismatch(void)
{
	uint8_t file[256];
	char dir[64], path[128];
	static const char *const names[] = { "p.hcd" };
	struct btBringupOpts o;
	struct btBringupResult res;
	struct fakeRule rl;
	struct btAddr def;
	struct rig g;
	size_t n;

	tmpDir(dir);
	n = hcdBuild(file, 3);
	tmpWrite(dir, names[0], file, n, path);
	memset(&o, 0, sizeof(o));
	o.patchPath = path;
	o.serial = SERIAL;
	rl = rule(BT_BCM_WRITE_BD_ADDR, 0);
	rl.noEffect = 1;		/* acknowledged, but not kept */
	rigUp(&g, 1);
	frAddRule(&g.r, &rl);
	CHECK_EQ(btBringup(&g.u, &o, &res), BT_ERR_PROTO);
	CHECK_STR(res.stage, "address-check");
	btAddrParse("43:45:c0:00:1f:ac", &def);
	CHECK_MEM(res.addr.b, def.b, 6);	/* what the radio really shows */
	rigDown(&g);
	/* A serial that cannot give an address. */
	o.serial = "not-a-serial";
	rigUp(&g, 1);
	CHECK_EQ(btBringup(&g.u, &o, &res), BT_ERR_ARG);
	CHECK_STR(res.stage, "address-serial");
	rigDown(&g);
	tmpClean(dir, names, 1);
}

int
main(void)
{
	testSteps();
	testOddAnswers();
	testAddressMismatch();
	return (testDone("test_btbringup_fail"));
}
