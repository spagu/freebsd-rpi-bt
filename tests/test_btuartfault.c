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

/* Host tests of lib/btuart.c: a full tty queue and injected OS failures. */

#include <errno.h>
#include <signal.h>

#include "testrig.h"

/* A full tty queue: the write waits, times out, or fails in poll. */
static void
testWriteBlocked(void)
{
	struct rig g;
	uint8_t junk[4096];
	ssize_t n;
	uint64_t t0;
	int settled;

	memset(junk, 0, sizeof(junk));
	rigUp(&g, 0);			/* nobody reads the controller side */
	/* Fill until the kernel has moved everything and still takes no more. */
	for (settled = 0; settled < 3; ) {
		n = write(g.u.fd, junk, sizeof(junk));
		if (n > 0) {
			settled = 0;
			continue;
		}
		CHECK(errno == EAGAIN || errno == EWOULDBLOCK);
		btSleepMs(20);
		settled++;
	}
	t0 = rigNow();
	CHECK_EQ(btUartCommand(&g.u, BT_HCI_RESET, NULL, 0, NULL, 0, NULL,
	    3000), BT_ERR_TIMEOUT);
	CHECK(rigNow() - t0 >= 1000);
	CHECK(rigNow() - t0 < 2500);
	fault.fd = g.u.fd;
	fault.poll.at = 1;
	fault.poll.err = EINVAL;
	CHECK_EQ(btUartCommand(&g.u, BT_HCI_RESET, NULL, 0, NULL, 0, NULL,
	    3000), BT_ERR_IO);
	rigDown(&g);
}

/* OS failures on the line, injected: write, read and poll. */
static void
testFaults(void)
{
	struct rig g;
	uint8_t ret[16];
	size_t retLen;

	rigUp(&g, 1);
	fault.fd = g.u.fd;
	fault.wr.at = 1;		/* interrupted write: tried again */
	fault.wr.err = EINTR;
	CHECK_EQ(btUartCommand(&g.u, BT_HCI_RESET, NULL, 0, NULL, 0, NULL,
	    1000), BT_OK);
	fault.wr.at = 1;
	fault.wr.calls = 0;
	fault.wr.err = EIO;
	CHECK_EQ(btUartCommand(&g.u, BT_HCI_RESET, NULL, 0, NULL, 0, NULL,
	    1000), BT_ERR_IO);
	faultReset();
	fault.fd = g.u.fd;
	fault.poll.at = 1;		/* interrupted poll: waits again */
	fault.poll.err = EINTR;
	CHECK_EQ(btUartCommand(&g.u, BT_HCI_READ_BD_ADDR, NULL, 0, ret,
	    sizeof(ret), &retLen, 1000), BT_OK);
	faultReset();
	fault.fd = g.u.fd;
	fault.poll.at = 1;
	fault.poll.err = EINVAL;
	CHECK_EQ(btUartCommand(&g.u, BT_HCI_RESET, NULL, 0, NULL, 0, NULL,
	    1000), BT_ERR_IO);
	faultReset();
	fault.fd = g.u.fd;
	fault.rd.at = 1;		/* interrupted read: tried again */
	fault.rd.err = EINTR;
	CHECK_EQ(btUartCommand(&g.u, BT_HCI_RESET, NULL, 0, NULL, 0, NULL,
	    1000), BT_OK);
	faultReset();
	fault.fd = g.u.fd;
	fault.rd.at = 1;		/* readable but nothing there (EAGAIN) */
	fault.rd.err = EAGAIN;
	CHECK_EQ(btUartCommand(&g.u, BT_HCI_RESET, NULL, 0, NULL, 0, NULL,
	    1000), BT_OK);
	faultReset();
	fault.fd = g.u.fd;
	fault.rd.at = 1;
	fault.rd.err = EIO;
	CHECK_EQ(btUartCommand(&g.u, BT_HCI_RESET, NULL, 0, NULL, 0, NULL,
	    1000), BT_ERR_IO);
	rigDown(&g);
}

/* Draining stale input survives an interrupted read. */
static void
testDrainEintr(void)
{
	struct rig g;
	struct fakeRule rl;

	rigUp(&g, 1);
	rl = rule(BT_HCI_RESET, 1);
	rl.silent = 1;
	frAddRule(&g.r, &rl);
	CHECK_EQ(btUartCommand(&g.u, BT_HCI_RESET, NULL, 0, NULL, 0, NULL, 50),
	    BT_ERR_TIMEOUT);
	fault.fd = g.u.fd;
	fault.rd.at = 1;
	fault.rd.err = EINTR;
	CHECK_EQ(btUartCommand(&g.u, BT_HCI_RESET, NULL, 0, NULL, 0, NULL,
	    1000), BT_OK);
	CHECK_EQ(g.u.drainNext, 0);
	rigDown(&g);
}

int
main(void)
{
	signal(SIGPIPE, SIG_IGN);
	testWriteBlocked();
	testFaults();
	testDrainEintr();
	return (testDone("test_btuartfault"));
}
