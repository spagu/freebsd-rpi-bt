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
 * Thin tty I/O for HCI over UART: send one command, wait for its answer.
 * The line itself is set up in btuartline.c.  Decisions (packet layout,
 * framing) live in bthci.c and driver/h4frame.c.  Plain POSIX, so it also
 * builds on the host of the tests.
 *
 * The descriptor stays non-blocking: every wait is a poll(2) bounded by a
 * monotonic deadline, so no call can hang on a silent radio.
 */

#include <errno.h>
#include <poll.h>
#include <string.h>
#include <unistd.h>

#include "bthci.h"
#include "btuart.h"
#include "btuartint.h"

#define WRITE_WAIT_MS	1000	/* longest wait for the tty to take bytes */
#define DRAIN_MAX_READS	4096	/* bound on the stale-input drain */

/* Context handed to the framer's sink while one command is awaited. */
struct cmdWait {
	struct btUart *u;
	uint16_t opcode;
};

/* Poll one event on fd for at most waitMs; >0 ready, 0 timeout, <0 error. */
static int
waitFd(int fd, short events, int waitMs)
{
	struct pollfd pfd;
	int r;

	pfd.fd = fd;
	pfd.events = events;
	pfd.revents = 0;
	r = poll(&pfd, 1, waitMs);
	if (r < 0)
		return (errno == EINTR ? 0 : -1);
	return (r);
}

/* Write all bytes, handling partial writes, EINTR and EAGAIN. */
static int
writeAll(int fd, const uint8_t *p, size_t len)
{
	ssize_t n;
	uint64_t deadline = btNowMs() + WRITE_WAIT_MS;

	while (len > 0) {
		n = write(fd, p, len);
		if (n > 0) {
			p += n;
			len -= (size_t)n;
			deadline = btNowMs() + WRITE_WAIT_MS;
			continue;
		}
		if (n < 0 && errno == EINTR)
			continue;
		if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) {
			if (btNowMs() >= deadline)
				return (BT_ERR_TIMEOUT);
			if (waitFd(fd, POLLOUT, 50) < 0)
				return (BT_ERR_IO);
			continue;
		}
		return (BT_ERR_IO);
	}
	return (BT_OK);
}

/* Framer sink: keep the first Command Complete/Status of the awaited opcode. */
static void
onPacket(void *arg, const uint8_t *pkt, size_t len)
{
	struct cmdWait *w = arg;
	struct btHciEvent ev;
	struct btHciCmdResult res;

	btTraceHex(w->u, '<', pkt, len);
	if (w->u->haveEvt || btHciEventDecode(pkt, len, &ev) != 0 ||
	    btHciCmdResultDecode(&ev, &res) != 0 || res.opcode != w->opcode)
		return;
	memcpy(w->u->evt, pkt, len);
	w->u->evtLen = len;
	w->u->haveEvt = 1;
}

/* Read and feed until the awaited answer arrived or the deadline passed. */
static int
awaitAnswer(struct btUart *u, uint16_t opcode, uint64_t deadline)
{
	struct cmdWait w = { u, opcode };
	uint8_t chunk[256];
	uint64_t now;
	ssize_t n;
	int r;

	while (!u->haveEvt) {
		now = btNowMs();
		if (now >= deadline)
			return (BT_ERR_TIMEOUT);
		r = waitFd(u->fd, POLLIN, (int)(deadline - now));
		if (r < 0)
			return (BT_ERR_IO);
		if (r == 0)
			continue;
		n = read(u->fd, chunk, sizeof(chunk));
		if (n < 0 && (errno == EINTR || errno == EAGAIN ||
		    errno == EWOULDBLOCK))
			continue;
		if (n <= 0)
			return (BT_ERR_IO);
		h4FrameFeed(&u->frame, chunk, (size_t)n, btNowMs(), onPacket,
		    &w);
	}
	return (BT_OK);
}

/* Send one command and wait for its answer, see btUartCommand. */
static int
runCommand(struct btUart *u, uint16_t opcode, const uint8_t *params,
    size_t paramLen, uint8_t *ret, size_t retSize, size_t *retLen,
    int timeoutMs)
{
	uint8_t cmd[BT_HCI_CMD_MAX];
	struct btHciEvent ev;
	struct btHciCmdResult res;
	uint64_t deadline;
	size_t n, copy;
	int err;

	if (retLen != NULL)
		*retLen = 0;
	if (u == NULL || u->fd < 0 || timeoutMs < 0)
		return (BT_ERR_ARG);
	n = btHciCmdEncode(cmd, sizeof(cmd), opcode, params, paramLen);
	if (n == 0)
		return (BT_ERR_ARG);
	u->haveEvt = 0;
	u->evtLen = 0;
	u->lastStatus = 0;
	deadline = btNowMs() + (uint64_t)timeoutMs;
	btTraceHex(u, '>', cmd, n);
	err = writeAll(u->fd, cmd, n);
	if (err != BT_OK)
		return (err);
	err = awaitAnswer(u, opcode, deadline);
	if (err != BT_OK)
		return (err);
	/* onPacket kept only an answer that decodes, so these cannot fail. */
	(void)btHciEventDecode(u->evt, u->evtLen, &ev);
	(void)btHciCmdResultDecode(&ev, &res);
	u->lastStatus = res.status;
	if (res.status != 0)
		return (BT_ERR_STATUS);
	copy = res.retLen < retSize ? res.retLen : retSize;
	if (ret != NULL && copy > 0)
		memcpy(ret, res.ret, copy);
	if (retLen != NULL)
		*retLen = (ret != NULL) ? copy : 0;
	return (BT_OK);
}

/*
 * Throw away whatever is waiting on the line (non-blocking reads until it
 * is empty) and restart the framer, so that a late answer to an earlier
 * attempt cannot be taken for the answer to the next command.
 */
static void
drainInput(struct btUart *u)
{
	uint8_t chunk[256];
	ssize_t n;
	int i;

	for (i = 0; i < DRAIN_MAX_READS; i++) {
		n = read(u->fd, chunk, sizeof(chunk));
		if (n > 0 || (n < 0 && errno == EINTR))
			continue;
		break;
	}
	h4FrameReset(&u->frame);
}

int
btUartCommand(struct btUart *u, uint16_t opcode, const uint8_t *params,
    size_t paramLen, uint8_t *ret, size_t retSize, size_t *retLen,
    int timeoutMs)
{
	int rc;

	if (u != NULL && u->fd >= 0 && u->drainNext) {
		drainInput(u);
		u->drainNext = 0;
	}
	rc = runCommand(u, opcode, params, paramLen, ret, retSize, retLen,
	    timeoutMs);
	if (u != NULL)
		u->drainNext = (rc == BT_ERR_TIMEOUT || rc == BT_ERR_PROTO);
	return (rc);
}
