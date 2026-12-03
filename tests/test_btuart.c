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

/* Host tests of lib/btuart.c: the command cycle against the fake radio. */

#include <errno.h>
#include <signal.h>

#include "testrig.h"

/* Plain answers: return parameters, truncation, Command Status. */
static void
testBasic(void)
{
	struct rig g;
	struct fakeRule rl;
	uint8_t ret[16];
	size_t retLen = 99;

	rl = rule(BT_HCI_READ_BD_ADDR, 2);
	rl.status = 0x12;
	rigUp(&g, 1);
	frAddRule(&g.r, &rl);
	rl = rule(BT_BCM_SET_SLEEP, 0);
	rl.useCmdStatus = 1;
	rl.cmdStatus = 0x0c;
	frAddRule(&g.r, &rl);
	rl = rule(BT_BCM_WRITE_UART_CLOCK, 0);
	rl.useCmdStatus = 1;
	frAddRule(&g.r, &rl);
	CHECK_EQ(btUartCommand(&g.u, BT_HCI_RESET, NULL, 0, NULL, 0, &retLen,
	    1000), BT_OK);
	CHECK_EQ(retLen, 0);
	CHECK_EQ(btUartCommand(&g.u, BT_HCI_READ_LOCAL_VERSION, NULL, 0, ret,
	    sizeof(ret), &retLen, 1000), BT_OK);
	CHECK_EQ(retLen, 8);
	CHECK(ret[6] == 0x19 && ret[7] == 0x61);	/* subversion 0x6119 */
	/* Return cut to the room given; retLen NULL is allowed. */
	CHECK_EQ(btUartCommand(&g.u, BT_HCI_READ_LOCAL_VERSION, NULL, 0, ret,
	    3, &retLen, 1000), BT_OK);
	CHECK_EQ(retLen, 3);
	CHECK_EQ(btUartCommand(&g.u, BT_HCI_READ_LOCAL_VERSION, NULL, 0, ret,
	    3, NULL, 1000), BT_OK);
	/* No buffer: nothing copied, retLen 0. */
	CHECK_EQ(btUartCommand(&g.u, BT_HCI_READ_BD_ADDR, NULL, 0, NULL, 0,
	    &retLen, 1000), BT_OK);
	CHECK_EQ(retLen, 0);
	/* A non-zero status is reported with the status kept. */
	CHECK_EQ(btUartCommand(&g.u, BT_HCI_READ_BD_ADDR, NULL, 0, ret,
	    sizeof(ret), &retLen, 1000), BT_ERR_STATUS);
	CHECK_EQ(g.u.lastStatus, 0x12);
	CHECK_EQ(retLen, 0);
	CHECK_EQ(btUartCommand(&g.u, BT_BCM_SET_SLEEP, NULL, 0, NULL, 0, NULL,
	    1000), BT_ERR_STATUS);
	CHECK_EQ(g.u.lastStatus, 0x0c);
	CHECK_EQ(btUartCommand(&g.u, BT_BCM_WRITE_UART_CLOCK, NULL, 0, NULL, 0,
	    &retLen, 1000), BT_OK);
	CHECK_EQ(g.u.lastStatus, 0);
	/* The status is cleared by the next command. */
	CHECK_EQ(btUartCommand(&g.u, BT_HCI_RESET, NULL, 0, NULL, 0, NULL,
	    1000), BT_OK);
	CHECK_EQ(g.u.lastStatus, 0);
	CHECK_EQ(frCountOpcode(&g.r, BT_HCI_RESET), 2);
	rigDown(&g);
}

/* Bad arguments: nothing is sent. */
static void
testArgs(void)
{
	struct rig g;
	uint8_t big[300];
	size_t retLen = 99;

	memset(big, 0, sizeof(big));
	rigUp(&g, 1);
	CHECK_EQ(btUartCommand(NULL, BT_HCI_RESET, NULL, 0, NULL, 0, &retLen,
	    100), BT_ERR_ARG);
	CHECK_EQ(retLen, 0);
	CHECK_EQ(btUartCommand(&g.u, BT_HCI_RESET, NULL, 0, NULL, 0, &retLen,
	    -1), BT_ERR_ARG);
	CHECK_EQ(btUartCommand(&g.u, BT_BCM_WRITE_RAM, big, 256, NULL, 0, NULL,
	    100), BT_ERR_ARG);
	btUartClose(&g.u);
	CHECK_EQ(g.u.fd, -1);
	CHECK_EQ(btUartCommand(&g.u, BT_HCI_RESET, NULL, 0, NULL, 0, NULL, 100),
	    BT_ERR_ARG);
	CHECK_EQ(frLogCount(&g.r), 0);
	frClose(&g.r);
}

/* Silence times out within bounds; a wrong or damaged answer is no answer. */
static void
testTimeouts(void)
{
	static const uint8_t shortCc[] = { 0x04, 0x0e, 0x03, 0x01, 0x03, 0x0c };
	struct rig g;
	struct fakeRule rl;
	uint64_t t0;

	rigUp(&g, 1);
	rl = rule(BT_HCI_RESET, 1);
	rl.silent = 1;
	frAddRule(&g.r, &rl);
	rl = rule(BT_HCI_READ_BD_ADDR, 1);
	rl.answerOpcode = 0x1234;	/* an answer to a command nobody sent */
	frAddRule(&g.r, &rl);
	rl = rule(BT_HCI_READ_LOCAL_NAME, 1);
	rl.raw = shortCc;		/* Command Complete too short to decode */
	rl.rawLen = sizeof(shortCc);
	frAddRule(&g.r, &rl);
	t0 = rigNow();
	CHECK_EQ(btUartCommand(&g.u, BT_HCI_RESET, NULL, 0, NULL, 0, NULL, 150),
	    BT_ERR_TIMEOUT);
	CHECK(rigNow() - t0 >= 150);
	CHECK(rigNow() - t0 < 600);
	CHECK_EQ(btUartCommand(&g.u, BT_HCI_READ_BD_ADDR, NULL, 0, NULL, 0,
	    NULL, 100), BT_ERR_TIMEOUT);
	CHECK_EQ(btUartCommand(&g.u, BT_HCI_READ_LOCAL_NAME, NULL, 0, NULL, 0,
	    NULL, 100), BT_ERR_TIMEOUT);
	/* A zero timeout is a timeout right away, and the radio is fine. */
	CHECK_EQ(btUartCommand(&g.u, BT_HCI_RESET, NULL, 0, NULL, 0, NULL, 0),
	    BT_ERR_TIMEOUT);
	CHECK_EQ(btUartCommand(&g.u, BT_HCI_RESET, NULL, 0, NULL, 0, NULL,
	    1000), BT_OK);
	rigDown(&g);
}

/* Unrelated events, garbage, slow pieces and ACL data before the answer. */
static void
testNoise(void)
{
	static const uint8_t acl[] = { 0x02, 0x01, 0x00, 0x03, 0x00, 1, 2, 3 };
	struct rig g;
	struct fakeRule rl;
	uint8_t ret[16];
	size_t retLen;

	rigUp(&g, 1);
	rl = rule(BT_HCI_READ_LOCAL_VERSION, 0);
	rl.noise = 1;
	rl.garbage = 5;
	rl.splitSize = 1;
	rl.splitGapMs = 2;
	frAddRule(&g.r, &rl);
	CHECK_EQ(btUartCommand(&g.u, BT_HCI_READ_LOCAL_VERSION, NULL, 0, ret,
	    sizeof(ret), &retLen, 2000), BT_OK);
	CHECK_EQ(retLen, 8);
	CHECK_EQ(g.u.frame.stats.badIndicator, 5);
	/* Data packets are not accepted by the line and skipped in sync. */
	frSend(&g.r, acl, sizeof(acl));
	CHECK_EQ(btUartCommand(&g.u, BT_HCI_READ_BD_ADDR, NULL, 0, ret,
	    sizeof(ret), &retLen, 1000), BT_OK);
	CHECK_EQ(retLen, 6);
	CHECK_EQ(g.u.frame.stats.skipped, 1);
	rigDown(&g);
}

/* A packet that stalls longer than the idle limit is dropped. */
static void
testStall(void)
{
	struct rig g;
	struct fakeRule rl;

	rigUp(&g, 1);
	rl = rule(BT_HCI_RESET, 1);
	rl.splitSize = 3;
	rl.splitGapMs = 260;
	frAddRule(&g.r, &rl);
	CHECK_EQ(btUartCommand(&g.u, BT_HCI_RESET, NULL, 0, NULL, 0, NULL, 900),
	    BT_ERR_TIMEOUT);
	CHECK(g.u.frame.stats.idleResets >= 1);
	CHECK_EQ(btUartCommand(&g.u, BT_HCI_RESET, NULL, 0, NULL, 0, NULL,
	    1000), BT_OK);
	rigDown(&g);
}

/* A late answer to a timed out command is not the answer to the retry. */
static void
testStale(void)
{
	static const uint8_t other[] = { 6, 9, 9, 6, 0x0f, 0, 0x34, 0x12 };
	struct rig g;
	struct fakeRule rl;
	uint8_t ret[16];
	size_t retLen = 0;

	rigUp(&g, 1);
	rl = rule(BT_HCI_READ_LOCAL_VERSION, 1);
	rl.delayMs = 300;		/* answers after the 100 ms timeout */
	frAddRule(&g.r, &rl);
	rl = rule(BT_HCI_READ_LOCAL_VERSION, 2);
	rl.useRet = 1;
	rl.ret = other;
	rl.retLen = sizeof(other);
	frAddRule(&g.r, &rl);
	CHECK_EQ(btUartCommand(&g.u, BT_HCI_READ_LOCAL_VERSION, NULL, 0, ret,
	    sizeof(ret), &retLen, 100), BT_ERR_TIMEOUT);
	CHECK_EQ(g.u.drainNext, 1);
	btSleepMs(450);			/* the stale answer is now waiting */
	CHECK_EQ(btUartCommand(&g.u, BT_HCI_READ_LOCAL_VERSION, NULL, 0, ret,
	    sizeof(ret), &retLen, 1000), BT_OK);
	CHECK_EQ(g.u.drainNext, 0);
	CHECK_EQ(retLen, sizeof(other));
	CHECK_MEM(ret, other, sizeof(other));	/* the answer to the retry */
	rigDown(&g);
}

/* The controller side goes away: reads and writes report an I/O error. */
static void
testHangup(void)
{
	struct rig g;
	struct fakeRule rl;

	rigUp(&g, 1);
	rl = rule(BT_HCI_RESET, 1);
	rl.hangup = 1;
	frAddRule(&g.r, &rl);
	CHECK_EQ(btUartCommand(&g.u, BT_HCI_RESET, NULL, 0, NULL, 0, NULL,
	    1000), BT_ERR_IO);
	CHECK_EQ(btUartCommand(&g.u, BT_HCI_RESET, NULL, 0, NULL, 0, NULL,
	    1000), BT_ERR_IO);
	rigDown(&g);
}

int
main(void)
{
	signal(SIGPIPE, SIG_IGN);
	testBasic();
	testArgs();
	testTimeouts();
	testNoise();
	testStall();
	testStale();
	testHangup();
	return (testDone("test_btuart"));
}
