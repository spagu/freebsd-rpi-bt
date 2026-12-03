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

/* Host tests of lib/btuartline.c: open, line settings, speed, close. */

#include <errno.h>
#include <fcntl.h>
#include <termios.h>

#include "btuartint.h"
#include "testrig.h"

/* The line is raw 8N1, CLOCAL, never CRTSCTS, at the speed asked for. */
static void
testOpen(void)
{
	struct fakeRadio r;
	struct btUart u;
	struct termios t;

	CHECK_EQ(frOpen(&r), 0);
	/* Start from a line that has flow control on: open must clear it. */
	CHECK_EQ(tcgetattr(r.slave, &t), 0);
	t.c_cflag |= CRTSCTS | PARENB | CSTOPB;
	CHECK_EQ(tcsetattr(r.slave, TCSANOW, &t), 0);
	CHECK_EQ(btUartOpen(&u, r.path, 115200), BT_OK);
	CHECK(u.fd >= 0);
	CHECK_EQ(tcgetattr(u.fd, &t), 0);
	CHECK((t.c_cflag & CRTSCTS) == 0);
	CHECK((t.c_cflag & PARENB) == 0);
	CHECK((t.c_cflag & CSTOPB) == 0);
	CHECK((t.c_cflag & CSIZE) == CS8);
	CHECK((t.c_cflag & CLOCAL) != 0);
	CHECK((t.c_cflag & CREAD) != 0);
	CHECK((t.c_lflag & (ECHO | ICANON | ISIG)) == 0);
	CHECK_EQ(t.c_cc[VMIN], 0);
	CHECK_EQ(t.c_cc[VTIME], 0);
	CHECK(cfgetospeed(&t) == btSpeedConst(115200));
	CHECK((fcntl(u.fd, F_GETFL) & O_NONBLOCK) != 0);
	CHECK(u.frame.acceptMask == H4_ACCEPT(H4_IND_EVT));
	btUartClose(&u);
	CHECK_EQ(btUartOpen(&u, r.path, 3000000), BT_OK);
	CHECK_EQ(tcgetattr(u.fd, &t), 0);
#ifndef __FreeBSD__
	/* A FreeBSD pty keeps 115200 for every speed set (measured); the
	 * set itself succeeded above. */
	CHECK(cfgetispeed(&t) == btSpeedConst(3000000));
#endif
	btUartClose(&u);
	frClose(&r);
}

/* Open refuses bad input and leaves nothing open. */
static void
testOpenFails(void)
{
	struct fakeRadio r;
	struct btUart u;

	CHECK_EQ(btUartOpen(NULL, "/dev/null", 115200), BT_ERR_ARG);
	CHECK_EQ(btUartOpen(&u, NULL, 115200), BT_ERR_ARG);
	CHECK_EQ(btUartOpen(&u, "/nonexistent/tty", 115200), BT_ERR_IO);
	CHECK_EQ(u.fd, -1);
	CHECK_EQ(btUartOpen(&u, "/dev/null", 115200), BT_ERR_IO);	/* no tty */
	CHECK_EQ(u.fd, -1);
	CHECK_EQ(frOpen(&r), 0);
#ifndef __FreeBSD__
	CHECK_EQ(btUartOpen(&u, r.path, 12345), BT_ERR_ARG);
	CHECK_EQ(u.fd, -1);
#endif
	faultReset();
	fault.cfsetspeed.at = 1;
	fault.cfsetspeed.err = EINVAL;
	CHECK_EQ(btUartOpen(&u, r.path, 115200), BT_ERR_IO);
	CHECK_EQ(u.fd, -1);
	faultReset();
	fault.tcsetattr.at = 1;
	fault.tcsetattr.err = EIO;
	CHECK_EQ(btUartOpen(&u, r.path, 115200), BT_ERR_IO);
	CHECK_EQ(u.fd, -1);
	faultReset();
	fault.tcflush.at = 1;
	fault.tcflush.err = EIO;
	CHECK_EQ(btUartOpen(&u, r.path, 115200), BT_ERR_IO);
	CHECK_EQ(u.fd, -1);
	faultReset();
	frClose(&r);
}

/* Speed change: the line follows, stale input is dropped, errors reported. */
static void
testSetSpeed(void)
{
	static const uint8_t stale[] = { 0x07, 0x07, 0x07, 0x04, 0x0e };
	struct rig g;
	struct termios t;

	rigUp(&g, 1);
	CHECK_EQ(btUartSetSpeed(&g.u, 921600), BT_OK);
	CHECK_EQ(tcgetattr(g.u.fd, &t), 0);
#ifndef __FreeBSD__
	CHECK(cfgetospeed(&t) == btSpeedConst(921600));	/* pty: see testOpen */
#endif
	CHECK((t.c_cflag & CRTSCTS) == 0);
	/* Bytes of the old speed are flushed and the framer starts afresh. */
	frSend(&g.r, stale, sizeof(stale));
	btSleepMs(50);
	CHECK_EQ(btUartSetSpeed(&g.u, 115200), BT_OK);
	CHECK_EQ(btUartCommand(&g.u, BT_HCI_RESET, NULL, 0, NULL, 0, NULL,
	    1000), BT_OK);
	CHECK_EQ(g.u.frame.stats.badIndicator, 0);
	CHECK_EQ(btUartSetSpeed(NULL, 115200), BT_ERR_ARG);
#ifndef __FreeBSD__
	CHECK_EQ(btUartSetSpeed(&g.u, 12345), BT_ERR_ARG);
#endif
	fault.tcsetattr.at = 1;
	fault.tcsetattr.err = EIO;
	CHECK_EQ(btUartSetSpeed(&g.u, 921600), BT_ERR_IO);
	faultReset();
	fault.tcflush.at = 1;
	fault.tcflush.err = EIO;
	CHECK_EQ(btUartSetSpeed(&g.u, 921600), BT_ERR_IO);
	faultReset();
	btUartClose(&g.u);
	CHECK_EQ(btUartSetSpeed(&g.u, 115200), BT_ERR_ARG);
	frClose(&g.r);
}

/* Close is safe on NULL, on a closed line, and twice. */
static void
testClose(void)
{
	struct rig g;

	btUartClose(NULL);
	rigUp(&g, 0);
	btUartClose(&g.u);
	CHECK_EQ(g.u.fd, -1);
	btUartClose(&g.u);
	CHECK_EQ(g.u.fd, -1);
	frClose(&g.r);
}

int
main(void)
{
	testOpen();
	testOpenFails();
	testSetSpeed();
	testClose();
	return (testDone("test_btuartline"));
}
