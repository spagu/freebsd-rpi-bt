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

/*
 * The tty line: open, configure (raw 8N1, CLOCAL, never CRTSCTS), change
 * speed, close.  The command cycle is in btuart.c.
 */

#include <fcntl.h>
#include <string.h>
#include <termios.h>
#include <unistd.h>

#include "btuart.h"
#include "btuartint.h"

#define IDLE_RESET_MS	200	/* a packet that stalls this long is dropped */

/* Apply raw 8N1, CLOCAL, no flow control and the speed to a termios. */
static int
setLine(int fd, uint32_t speed, int when)
{
	struct termios t;
	speed_t sc = btSpeedConst(speed);

	if (sc == 0)
		return (BT_ERR_ARG);
	if (tcgetattr(fd, &t) < 0)
		return (BT_ERR_IO);
	cfmakeraw(&t);
	t.c_cflag &= ~(tcflag_t)(CSIZE | PARENB | CSTOPB | CRTSCTS);
	t.c_cflag |= CS8 | CLOCAL | CREAD;
	t.c_cc[VMIN] = 0;
	t.c_cc[VTIME] = 0;
	if (cfsetspeed(&t, sc) < 0)
		return (BT_ERR_IO);
	if (tcsetattr(fd, when, &t) < 0)
		return (BT_ERR_IO);
	return (BT_OK);
}

int
btUartOpen(struct btUart *u, const char *path, uint32_t speed)
{
	int err;

	if (u == NULL || path == NULL)
		return (BT_ERR_ARG);
	memset(u, 0, sizeof(*u));
	u->fd = open(path, O_RDWR | O_NOCTTY | O_NONBLOCK);
	if (u->fd < 0)
		return (BT_ERR_IO);
	err = setLine(u->fd, speed, TCSANOW);
	if (err != BT_OK || tcflush(u->fd, TCIOFLUSH) < 0) {
		if (err == BT_OK)
			err = BT_ERR_IO;
		close(u->fd);
		u->fd = -1;
		return (err);
	}
	h4FrameInit(&u->frame, u->rxBuf, sizeof(u->rxBuf),
	    H4_ACCEPT(H4_IND_EVT), IDLE_RESET_MS);
	return (BT_OK);
}

int
btUartSetSpeed(struct btUart *u, uint32_t speed)
{
	int err;

	if (u == NULL || u->fd < 0)
		return (BT_ERR_ARG);
	err = setLine(u->fd, speed, TCSADRAIN);
	if (err != BT_OK)
		return (err);
	if (tcflush(u->fd, TCIFLUSH) < 0)
		return (BT_ERR_IO);
	h4FrameReset(&u->frame);
	return (BT_OK);
}

void
btUartClose(struct btUart *u)
{
	if (u == NULL || u->fd < 0)
		return;
	close(u->fd);
	u->fd = -1;
}

