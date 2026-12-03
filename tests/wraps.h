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
 * Fault injection for the host tests of the tty layer.  The test build
 * links with -Wl,--wrap for the calls named here; with no fault armed every
 * wrapper passes straight to the real function.  Only the test build has
 * this, the library knows nothing of it.
 */

#ifndef WRAPS_H
#define WRAPS_H

#include <stddef.h>

/* Fail the at-th call after arming with errno err (at 0: never). */
struct faultSpec {
	int at;
	int err;
	int calls;
	int sticky;		/* fail every call from the at-th on */
};

struct faultPlan {
	int fd;			/* read, write and poll are hit only on this fd */
	struct faultSpec tcsetattr, tcflush, cfsetspeed, rd, wr, poll;
	size_t mallocSize;	/* malloc of exactly this size fails */
	size_t reallocSize;	/* realloc to exactly this size fails */
	int popenFail;		/* popen fails */
};

extern struct faultPlan fault;

/* Disarm everything. */
void faultReset(void);

#endif /* WRAPS_H */
