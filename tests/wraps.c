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

/* Link-time wrappers of the tty and memory calls, see wraps.h. */

#include <errno.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <termios.h>
#include <unistd.h>

#include "wraps.h"

struct faultPlan fault = { .fd = -1 };

ssize_t __real_read(int, void *, size_t);
ssize_t __real_write(int, const void *, size_t);
int __real_poll(struct pollfd *, nfds_t, int);
int __real_tcsetattr(int, int, const struct termios *);
int __real_tcflush(int, int);
int __real_cfsetspeed(struct termios *, speed_t);
FILE *__real_popen(const char *, const char *);
void *__real_malloc(size_t);
void *__real_realloc(void *, size_t);

void
faultReset(void)
{
	memset(&fault, 0, sizeof(fault));
	fault.fd = -1;
}

/* Does this call fail?  Counts the call; sets errno when it does. */
static int
hit(struct faultSpec *s)
{
	if (s->at == 0)
		return (0);
	s->calls++;
	if (s->calls == s->at || (s->sticky && s->calls > s->at)) {
		errno = s->err;
		return (1);
	}
	return (0);
}

ssize_t
__wrap_read(int fd, void *buf, size_t n)
{
	if (fd == fault.fd && hit(&fault.rd))
		return (-1);
	return (__real_read(fd, buf, n));
}

ssize_t
__wrap_write(int fd, const void *buf, size_t n)
{
	if (fd == fault.fd && hit(&fault.wr))
		return (-1);
	return (__real_write(fd, buf, n));
}

int
__wrap_poll(struct pollfd *p, nfds_t n, int ms)
{
	if (n > 0 && p[0].fd == fault.fd && hit(&fault.poll))
		return (-1);
	return (__real_poll(p, n, ms));
}

int
__wrap_tcsetattr(int fd, int act, const struct termios *t)
{
	if (hit(&fault.tcsetattr))
		return (-1);
	return (__real_tcsetattr(fd, act, t));
}

int
__wrap_tcflush(int fd, int q)
{
	if (hit(&fault.tcflush))
		return (-1);
	return (__real_tcflush(fd, q));
}

int
__wrap_cfsetspeed(struct termios *t, speed_t s)
{
	if (hit(&fault.cfsetspeed))
		return (-1);
	return (__real_cfsetspeed(t, s));
}

void *
__wrap_malloc(size_t n)
{
	if (fault.mallocSize != 0 && n == fault.mallocSize) {
		errno = ENOMEM;
		return (NULL);
	}
	return (__real_malloc(n));
}

void *
__wrap_realloc(void *p, size_t n)
{
	if (fault.reallocSize != 0 && n == fault.reallocSize) {
		errno = ENOMEM;
		return (NULL);
	}
	return (__real_realloc(p, n));
}

FILE *
__wrap_popen(const char *cmd, const char *mode)
{
	if (fault.popenFail) {
		errno = EMFILE;
		return (NULL);
	}
	return (__real_popen(cmd, mode));
}
