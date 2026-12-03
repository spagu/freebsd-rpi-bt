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

/* The fake controller of fakeradio.h. */

#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <stdlib.h>
#include <string.h>
#include <termios.h>
#include <time.h>
#include <unistd.h>

#include "bthci.h"
#include "fakeradio.h"

/* Milliseconds on the monotonic clock. */
static uint64_t
nowMs(void)
{
	struct timespec ts;

	clock_gettime(CLOCK_MONOTONIC, &ts);
	return ((uint64_t)ts.tv_sec * 1000 + (uint64_t)ts.tv_nsec / 1000000);
}

int
frOpen(struct fakeRadio *r)
{
	struct termios t;

	memset(r, 0, sizeof(*r));
	r->master = r->slave = -1;
	pthread_mutex_init(&r->lock, NULL);
	r->log = calloc(FR_MAXLOG, sizeof(*r->log));
	if (r->log == NULL)
		return (-1);
	r->master = posix_openpt(O_RDWR | O_NOCTTY);
	if (r->master < 0 || grantpt(r->master) < 0 ||
	    unlockpt(r->master) < 0)
		return (-1);
#ifdef __linux__
	if (ptsname_r(r->master, r->path, sizeof(r->path)) != 0)
		return (-1);
#else
	{
		const char *name = ptsname(r->master);

		if (name == NULL || strlen(name) >= sizeof(r->path))
			return (-1);
		strcpy(r->path, name);
	}
#endif
	r->slave = open(r->path, O_RDWR | O_NOCTTY);
	if (r->slave < 0 || tcgetattr(r->slave, &t) < 0)
		return (-1);
	cfmakeraw(&t);
	if (tcsetattr(r->slave, TCSANOW, &t) < 0)
		return (-1);
	btAddrParse("43:45:c0:00:1f:ac", &r->addr);
	r->subversion = 0x6119;
	r->revisionBefore = 0x0001;
	r->revisionAfter = 0x2222;
	return (0);
}

void
frAddRule(struct fakeRadio *r, const struct fakeRule *rule)
{
	if (r->nRules < FR_MAXRULES)
		r->rules[r->nRules++] = *rule;
}

/* How many logged commands have this opcode; the caller holds the lock. */
static size_t
countOpcode(const struct fakeRadio *r, uint16_t opcode)
{
	size_t i, n = 0;

	for (i = 0; i < r->nLog; i++)
		if (frLogOpcode(&r->log[i]) == opcode)
			n++;
	return (n);
}

/* The first rule that matches this command, or NULL. */
static const struct fakeRule *
findRule(struct fakeRadio *r, uint16_t op)
{
	unsigned nth = (unsigned)countOpcode(r, op);
	size_t i;

	for (i = 0; i < r->nRules; i++)
		if (r->rules[i].opcode == op &&
		    (r->rules[i].nth == 0 || r->rules[i].nth == nth))
			return (&r->rules[i]);
	return (NULL);
}

/* Handle one complete command: log it, then act per the rules. */
static void
handle(struct fakeRadio *r, const uint8_t *cmd, size_t len)
{
	const struct fakeRule *rule;
	uint16_t op = (uint16_t)(cmd[1] | (cmd[2] << 8));

	pthread_mutex_lock(&r->lock);
	if (r->nLog < FR_MAXLOG) {
		memcpy(r->log[r->nLog].pkt, cmd, len);
		r->log[r->nLog].len = len;
		r->log[r->nLog].ms = nowMs();
		r->nLog++;
	}
	rule = findRule(r, op);
	pthread_mutex_unlock(&r->lock);
	if (rule != NULL && rule->silent)
		return;
	if (rule != NULL && rule->hangup) {
		close(r->master);
		r->master = -1;
		return;
	}
	frAnswer(r, op, cmd + 4, len - 4, rule);
}

/* The thread: read bytes, cut commands, handle them. */
static void *
radioThread(void *arg)
{
	struct fakeRadio *r = arg;
	uint8_t buf[2 * FR_MAXPKT], chunk[256];
	size_t have = 0, total;
	struct pollfd pfd;
	ssize_t n;

	while (!r->stop && r->master >= 0) {
		pfd.fd = r->master;
		pfd.events = POLLIN;
		if (poll(&pfd, 1, 10) <= 0)
			continue;
		n = read(r->master, chunk, sizeof(chunk));
		if (n <= 0) {
			frNap(2);
			continue;
		}
		memcpy(buf + have, chunk, (size_t)n);
		have += (size_t)n;
		for (;;) {
			if (have > 0 && buf[0] != 0x01) {
				r->junkBytes++;
				memmove(buf, buf + 1, --have);
				continue;
			}
			if (have < 4)
				break;
			total = 4 + (size_t)buf[3];
			if (have < total)
				break;
			handle(r, buf, total);
			have -= total;
			memmove(buf, buf + total, have);
		}
	}
	return (NULL);
}

int
frStart(struct fakeRadio *r)
{
	if (pthread_create(&r->thread, NULL, radioThread, r) != 0)
		return (-1);
	r->started = 1;
	return (0);
}

void
frClose(struct fakeRadio *r)
{
	r->stop = 1;
	if (r->started)
		pthread_join(r->thread, NULL);
	r->started = 0;
	if (r->master >= 0)
		close(r->master);
	if (r->slave >= 0)
		close(r->slave);
	r->master = r->slave = -1;
	free(r->log);
	r->log = NULL;
}

size_t
frLogCount(struct fakeRadio *r)
{
	size_t n;

	pthread_mutex_lock(&r->lock);
	n = r->nLog;
	pthread_mutex_unlock(&r->lock);
	return (n);
}

const struct fakeLogEntry *
frLogAt(struct fakeRadio *r, size_t i)
{
	return (i < r->nLog ? &r->log[i] : NULL);
}

uint16_t
frLogOpcode(const struct fakeLogEntry *e)
{
	return ((uint16_t)(e->pkt[1] | (e->pkt[2] << 8)));
}

size_t
frCountOpcode(struct fakeRadio *r, uint16_t opcode)
{
	size_t n;

	pthread_mutex_lock(&r->lock);
	n = countOpcode(r, opcode);
	pthread_mutex_unlock(&r->lock);
	return (n);
}
