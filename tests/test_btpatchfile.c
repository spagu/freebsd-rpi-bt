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

/* Host tests of lib/btpatchfile.c: reading a patch file into memory. */

#include <errno.h>

#include "btbringup.h"
#include "testrig.h"

#define MIB (1024 * 1024)

/* Write size bytes of a counting pattern; path gets the name. */
static void
makeFile(const char *dir, size_t size, char *path)
{
	uint8_t *buf = malloc(size + 1);
	size_t i;

	for (i = 0; i < size; i++)
		buf[i] = (uint8_t)(i * 7 + (i >> 8));
	tmpWrite(dir, "f.hcd", buf, size, path);
	free(buf);
}

/* Read a file of this size and compare it with the pattern. */
static void
expectRead(const char *dir, size_t size)
{
	char path[128];
	uint8_t *data = (uint8_t *)1;
	size_t got = 99, i, bad = 0;

	makeFile(dir, size, path);
	CHECK_EQ(btPatchRead(path, &data, &got), BT_OK);
	CHECK_EQ(got, size);
	CHECK(data != NULL);
	for (i = 0; data != NULL && i < size; i++)
		if (data[i] != (uint8_t)(i * 7 + (i >> 8)))
			bad++;
	CHECK_EQ(bad, 0);
	free(data);
}

/* Sizes around the growth steps of the buffer, and the 1 MiB limit. */
static void
testSizes(const char *dir)
{
	static const size_t sizes[] = { 0, 1, 70, 65535, 65536, 65537, 131072,
	    200000, MIB - 1 };
	char path[128];
	uint8_t *data;
	size_t i, got;

	for (i = 0; i < sizeof(sizes) / sizeof(sizes[0]); i++)
		expectRead(dir, sizes[i]);
	/* 1 MiB and more are refused: the buffer is full at the limit. */
	makeFile(dir, MIB, path);
	errno = 0;
	CHECK_EQ(btPatchRead(path, &data, &got), BT_ERR_IO);
	CHECK_EQ(errno, EFBIG);
	CHECK(data == NULL);
	CHECK_EQ(got, 0);
	makeFile(dir, MIB + 5, path);
	CHECK_EQ(btPatchRead(path, &data, &got), BT_ERR_IO);
	CHECK_EQ(errno, EFBIG);
}

/* Files that cannot be read. */
static void
testUnreadable(const char *dir)
{
	uint8_t *data = (uint8_t *)1;
	size_t got = 99;

	CHECK_EQ(btPatchRead("/nonexistent/x.hcd", &data, &got), BT_ERR_IO);
	CHECK(data == NULL);
	CHECK_EQ(got, 0);
	/* A directory opens but cannot be read: a read error, not an end. */
	errno = 0;
	CHECK_EQ(btPatchRead(dir, &data, &got), BT_ERR_IO);
	CHECK_EQ(errno, EIO);
	CHECK(data == NULL);
}

/* Memory failures: the first buffer and a growth step. */
static void
testNoMemory(const char *dir)
{
	char path[128];
	uint8_t *data = (uint8_t *)1;
	size_t got = 99;

	makeFile(dir, 70000, path);
	fault.mallocSize = 65536;
	errno = 0;
	CHECK_EQ(btPatchRead(path, &data, &got), BT_ERR_IO);
	CHECK_EQ(errno, ENOMEM);
	CHECK(data == NULL);
	faultReset();
	fault.reallocSize = 131072;
	errno = 0;
	CHECK_EQ(btPatchRead(path, &data, &got), BT_ERR_IO);
	CHECK_EQ(errno, ENOMEM);
	CHECK(data == NULL);
	CHECK_EQ(got, 0);
	faultReset();
}

int
main(void)
{
	static const char *const names[] = { "f.hcd" };
	char dir[64];

	faultReset();
	tmpDir(dir);
	testSizes(dir);
	testUnreadable(dir);
	testNoMemory(dir);
	tmpClean(dir, names, 1);
	return (testDone("test_btpatchfile"));
}
