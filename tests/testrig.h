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
 * Shared set-up of the tty and bring-up tests: a fake radio with a host
 * line opened on it, a clock, temporary patch files.
 */

#ifndef TESTRIG_H
#define TESTRIG_H

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include "bthci.h"
#include "btuart.h"
#include "fakeradio.h"
#include "testlib.h"
#include "wraps.h"

struct rig {
	struct fakeRadio r;
	struct btUart u;
	int open;
};

/* Monotonic milliseconds. */
static inline uint64_t
rigNow(void)
{
	struct timespec ts;

	clock_gettime(CLOCK_MONOTONIC, &ts);
	return ((uint64_t)ts.tv_sec * 1000 + (uint64_t)ts.tv_nsec / 1000000);
}

/* A rule for this opcode and occurrence with every behaviour normal. */
static inline struct fakeRule
rule(uint16_t opcode, unsigned nth)
{
	struct fakeRule r;

	memset(&r, 0, sizeof(r));
	r.opcode = opcode;
	r.nth = nth;
	return (r);
}

/* Bring up radio and host line; the radio thread runs when start != 0. */
static inline void
rigUp(struct rig *g, int start)
{
	int rc;

	faultReset();
	memset(g, 0, sizeof(*g));
	CHECK_EQ(frOpen(&g->r), 0);
	rc = btUartOpen(&g->u, g->r.path, 115200);
	CHECK_EQ(rc, BT_OK);
	g->open = (rc == BT_OK);
	if (start)
		CHECK_EQ(frStart(&g->r), 0);
}

/* Tear down: the host line first, then the radio. */
static inline void
rigDown(struct rig *g)
{
	faultReset();
	btUartClose(&g->u);
	frClose(&g->r);
}

/* Append one patch record (no H4 indicator) to buf; returns the new length. */
static inline size_t
hcdAdd(uint8_t *buf, size_t n, uint16_t op, size_t len, uint8_t fill)
{
	buf[n] = (uint8_t)(op & 0xff);
	buf[n + 1] = (uint8_t)(op >> 8);
	buf[n + 2] = (uint8_t)len;
	memset(buf + n + 3, fill, len);
	return (n + 3 + len);
}

/* A patch of writes Write RAM records and a Launch RAM; returns its size. */
static inline size_t
hcdBuild(uint8_t *buf, int writes)
{
	size_t n = 0;
	int i;

	for (i = 0; i < writes; i++)
		n = hcdAdd(buf, n, BT_BCM_WRITE_RAM, 8 + (size_t)i, (uint8_t)i);
	return (hcdAdd(buf, n, BT_BCM_LAUNCH_RAM, 4, 0xff));
}

/* Make a private temporary directory in dir (at least 64 bytes). */
static inline void
tmpDir(char *dir)
{
	strcpy(dir, "/tmp/btt.XXXXXX");
	CHECK(mkdtemp(dir) != NULL);
}

/* Write a file into the temporary directory; path gets its name. */
static inline void
tmpWrite(const char *dir, const char *name, const uint8_t *data, size_t len,
    char *path)
{
	FILE *fp;

	snprintf(path, 128, "%s/%s", dir, name);
	fp = fopen(path, "wb");
	CHECK(fp != NULL);
	if (fp != NULL) {
		CHECK_EQ(fwrite(data, 1, len, fp), len);
		fclose(fp);
	}
}

/* Remove the files named and the directory. */
static inline void
tmpClean(const char *dir, const char *const *names, size_t n)
{
	char path[160];
	size_t i;

	for (i = 0; i < n; i++) {
		snprintf(path, sizeof(path), "%s/%s", dir, names[i]);
		unlink(path);
	}
	rmdir(dir);
}

/* Assert the radio saw exactly these opcodes, in this order. */
static inline void
expectOps(struct fakeRadio *r, const uint16_t *ops, size_t n)
{
	size_t i;

	CHECK_EQ(frLogCount(r), n);
	for (i = 0; i < n && i < frLogCount(r); i++)
		CHECK_EQ(frLogOpcode(frLogAt(r, i)), ops[i]);
}

/* Assert the parameters of the i-th logged command. */
static inline void
expectParams(struct fakeRadio *r, size_t i, const uint8_t *p, size_t n)
{
	const struct fakeLogEntry *e = frLogAt(r, i);

	CHECK(e != NULL);
	if (e == NULL)
		return;
	CHECK_EQ(e->len, 4 + n);
	CHECK_EQ(e->pkt[0], 0x01);
	CHECK_EQ(e->pkt[3], n);
	CHECK_MEM(e->pkt + 4, p, n);
}

/* Milliseconds between the arrival of commands i and j. */
static inline uint64_t
gap(struct fakeRadio *r, size_t i, size_t j)
{
	return (frLogAt(r, j)->ms - frLogAt(r, i)->ms);
}

/* The commands of a plain bring-up with a patch of three Write RAM records. */
#define BASE_OPS BT_HCI_RESET, BT_HCI_READ_LOCAL_VERSION, BT_HCI_READ_BD_ADDR, \
    BT_BCM_DOWNLOAD_MINIDRIVER, BT_BCM_WRITE_RAM, BT_BCM_WRITE_RAM, \
    BT_BCM_WRITE_RAM, BT_BCM_LAUNCH_RAM, BT_HCI_RESET, \
    BT_HCI_READ_LOCAL_VERSION, BT_HCI_READ_BD_ADDR

#endif /* TESTRIG_H */
