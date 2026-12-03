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
 * Host tests of lib/hcd.c: record walking, validation of good, truncated,
 * empty and malformed files, the subversion table, and the real patch files
 * against tools/firmware.list.
 */

#include <stdio.h>
#include <stdlib.h>

#include "bthci.h"
#include "hcd.h"
#include "sha256.h"
#include "testlib.h"

#ifndef REPO_ROOT
#define REPO_ROOT ".."
#endif

/* Append one record (no H4 indicator) to buf; returns the new length. */
static size_t
addRec(uint8_t *buf, size_t n, uint16_t op, size_t len, uint8_t fill)
{
	buf[n] = (uint8_t)(op & 0xff);
	buf[n + 1] = (uint8_t)(op >> 8);
	buf[n + 2] = (uint8_t)len;
	memset(buf + n + 3, fill, len);
	return (n + 3 + len);
}

/* Build writes Write RAM records, then a Launch RAM of launchLen bytes. */
static size_t
build(uint8_t *buf, int writes, size_t launchLen)
{
	size_t n = 0;
	int i;

	for (i = 0; i < writes; i++)
		n = addRec(buf, n, BT_BCM_WRITE_RAM, 10 + (size_t)i, (uint8_t)i);
	return (addRec(buf, n, BT_BCM_LAUNCH_RAM, launchLen, 0xff));
}

/* hcdNext: records, clean end, truncation. */
static void
testNext(void)
{
	uint8_t buf[64];
	struct hcdRecord rec;
	size_t n, off = 0;

	n = build(buf, 2, 4);
	CHECK_EQ(hcdNext(buf, n, &off, &rec), 1);
	CHECK_EQ(rec.opcode, BT_BCM_WRITE_RAM);
	CHECK_EQ(rec.len, 10);
	CHECK(rec.payload == buf + 3);
	CHECK_EQ(off, 13);
	CHECK_EQ(hcdNext(buf, n, &off, &rec), 1);
	CHECK_EQ(rec.len, 11);
	CHECK_EQ(hcdNext(buf, n, &off, &rec), 1);
	CHECK_EQ(rec.opcode, BT_BCM_LAUNCH_RAM);
	CHECK_EQ(off, n);
	CHECK_EQ(hcdNext(buf, n, &off, &rec), 0);
	off = n + 5;
	CHECK_EQ(hcdNext(buf, n, &off, &rec), 0);
	CHECK_EQ(off, n + 5);
	off = 0;
	CHECK_EQ(hcdNext(buf, 0, &off, &rec), 0);
	/* Fewer than three bytes left, or the payload runs past the end. */
	off = 0;
	CHECK_EQ(hcdNext(buf, 2, &off, &rec), -1);
	CHECK_EQ(off, 0);
	CHECK_EQ(hcdNext(buf, 3 + 9, &off, &rec), -1);
	CHECK_EQ(off, 0);
	CHECK_EQ(hcdNext(buf, 3 + 10, &off, &rec), 1);
	/* A record with no payload is a record. */
	buf[2] = 0;
	off = 0;
	CHECK_EQ(hcdNext(buf, 3, &off, &rec), 1);
	CHECK_EQ(rec.len, 0);
}

/* hcdValidate on good and bad files. */
static void
testValidate(void)
{
	uint8_t buf[512];
	struct hcdInfo info;
	size_t n;

	n = build(buf, 3, 4);
	info.records = 99;
	CHECK_EQ(hcdValidate(buf, n, &info), HCD_OK);
	CHECK_EQ(info.records, 4);
	CHECK_EQ(info.bytes, n);
	n = build(buf, 0, 4);		/* only Launch RAM */
	CHECK_EQ(hcdValidate(buf, n, &info), HCD_OK);
	CHECK_EQ(info.records, 1);
	/* Write RAM with exactly an address and no data is allowed. */
	n = addRec(buf, 0, BT_BCM_WRITE_RAM, 4, 1);
	n = addRec(buf, n, BT_BCM_LAUNCH_RAM, 4, 0xff);
	CHECK_EQ(hcdValidate(buf, n, &info), HCD_OK);
	/* Empty. */
	info.records = 5;
	info.bytes = 5;
	CHECK_EQ(hcdValidate(buf, 0, &info), HCD_ERR_EMPTY);
	CHECK_EQ(info.records, 0);
	CHECK_EQ(info.bytes, 0);
	/* Truncated: first record, a later record, a partial header. */
	n = build(buf, 3, 4);
	CHECK_EQ(hcdValidate(buf, 5, &info), HCD_ERR_TRUNCATED);
	CHECK_EQ(hcdValidate(buf, n - 1, &info), HCD_ERR_TRUNCATED);
	CHECK_EQ(hcdValidate(buf, n - 5, &info), HCD_ERR_TRUNCATED);
	CHECK_EQ(hcdValidate(buf, n + 2, &info), HCD_ERR_TRUNCATED);
	CHECK_EQ(hcdValidate(buf, 2, &info), HCD_ERR_TRUNCATED);
	/* No Launch RAM at the end. */
	n = addRec(buf, 0, BT_BCM_WRITE_RAM, 10, 1);
	CHECK_EQ(hcdValidate(buf, n, &info), HCD_ERR_NO_LAUNCH);
	n = addRec(buf, n, BT_BCM_DOWNLOAD_MINIDRIVER, 0, 0);
	CHECK_EQ(hcdValidate(buf, n, &info), HCD_ERR_NO_LAUNCH);
	/* A record before the last that is not Write RAM (even Launch RAM). */
	n = addRec(buf, 0, BT_BCM_WRITE_RAM, 10, 1);
	n = addRec(buf, n, BT_BCM_LAUNCH_RAM, 4, 0xff);
	n = addRec(buf, n, BT_BCM_LAUNCH_RAM, 4, 0xff);
	CHECK_EQ(hcdValidate(buf, n, &info), HCD_ERR_NOT_WRITE_RAM);
	n = addRec(buf, 0, BT_HCI_RESET, 0, 0);
	n = addRec(buf, n, BT_BCM_LAUNCH_RAM, 4, 0xff);
	CHECK_EQ(hcdValidate(buf, n, &info), HCD_ERR_NOT_WRITE_RAM);
	/* Bad lengths: Write RAM below an address, Launch RAM not 4. */
	n = addRec(buf, 0, BT_BCM_WRITE_RAM, 3, 1);
	n = addRec(buf, n, BT_BCM_LAUNCH_RAM, 4, 0xff);
	CHECK_EQ(hcdValidate(buf, n, &info), HCD_ERR_BAD_LENGTH);
	n = build(buf, 1, 3);
	CHECK_EQ(hcdValidate(buf, n, &info), HCD_ERR_BAD_LENGTH);
	n = build(buf, 1, 5);
	CHECK_EQ(hcdValidate(buf, n, &info), HCD_ERR_BAD_LENGTH);
	n = build(buf, 1, 0);
	CHECK_EQ(hcdValidate(buf, n, &info), HCD_ERR_BAD_LENGTH);
	/* Arguments. */
	CHECK_EQ(hcdValidate(NULL, 4, &info), HCD_ERR_ARG);
	CHECK_EQ(hcdValidate(buf, n, NULL), HCD_ERR_ARG);
}

/* Reason texts and the subversion table. */
static void
testTexts(void)
{
	int r;

	CHECK_STR(hcdReasonText(HCD_OK), "ok");
	for (r = HCD_ERR_BAD_LENGTH; r < 0; r++)
		CHECK(hcdReasonText(r)[0] != '\0');
	CHECK_STR(hcdReasonText(HCD_ERR_ARG), "bad argument");
	CHECK_STR(hcdReasonText(HCD_ERR_EMPTY), "patch file is empty");
	CHECK_STR(hcdReasonText(HCD_ERR_TRUNCATED), "patch file is truncated");
	CHECK(strstr(hcdReasonText(HCD_ERR_NOT_WRITE_RAM), "Write RAM") != NULL);
	CHECK(strstr(hcdReasonText(HCD_ERR_NO_LAUNCH), "Launch RAM") != NULL);
	CHECK(strstr(hcdReasonText(HCD_ERR_BAD_LENGTH), "length") != NULL);
	CHECK_STR(hcdReasonText(-99), "unknown reason");
	CHECK_STR(hcdFileForSubversion(0x410c), "BCM43430B0.hcd");
	CHECK_STR(hcdFileForSubversion(0x2209), "BCM43430A1.hcd");
	CHECK_STR(hcdFileForSubversion(0x6119), "BCM4345C0.hcd");
	CHECK(hcdFileForSubversion(0) == NULL);
	CHECK(hcdFileForSubversion(0x6118) == NULL);
	CHECK(hcdFileForSubversion(0xffff) == NULL);
}

/* The real files: size, record count, SHA-256 of tools/firmware.list. */
static void
testRealFiles(void)
{
	static const struct {
		const char *name;
		size_t records;
	} want[] = { { "BCM43430A1.hcd", 121 }, { "BCM43430B0.hcd", 174 },
	    { "BCM4345C0.hcd", 323 } };
	char line[512], path[600], sub[16], rel[256], sum[80], hex[65];
	unsigned long size;
	struct hcdInfo info;
	uint8_t *data;
	FILE *list, *fp;
	size_t i, got, seen = 0;
	const char *base;
	unsigned int sv;

	list = fopen(REPO_ROOT "/tools/firmware.list", "r");
	CHECK(list != NULL);
	while (list != NULL && fgets(line, sizeof(line), list) != NULL) {
		if (line[0] == '#' || line[0] == '\n' || line[0] == 'c')
			continue;
		CHECK_EQ(sscanf(line, "%15s %255s %lu %79s", sub, rel, &size,
		    sum), 4);
		sv = (unsigned int)strtoul(sub, NULL, 16);
		base = strrchr(rel, '/') + 1;
		/* The table of hcd.c is in step with the list. */
		CHECK_STR(hcdFileForSubversion((uint16_t)sv), base);
		snprintf(path, sizeof(path), "%s/firmware/%s", REPO_ROOT, rel);
		fp = fopen(path, "rb");
		CHECK(fp != NULL);
		if (fp == NULL)
			continue;
		data = malloc(size + 1);
		got = fread(data, 1, size + 1, fp);
		fclose(fp);
		CHECK_EQ(got, size);
		sha256Hex(data, got, hex);
		CHECK_STR(hex, sum);
		CHECK_EQ(hcdValidate(data, got, &info), HCD_OK);
		for (i = 0; i < 3; i++)
			if (strcmp(want[i].name, base) == 0) {
				CHECK_EQ(info.records, want[i].records);
				seen++;
			}
		free(data);
	}
	if (list != NULL)
		fclose(list);
	CHECK_EQ(seen, 3);
}

/* The SHA-256 helper itself, on lengths around the block borders. */
static void
testSha(void)
{
	uint8_t data[200];
	char hex[65];

	memset(data, 'a', sizeof(data));
	sha256Hex(data, 0, hex);
	CHECK_STR(hex, "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
	sha256Hex((const uint8_t *)"abc", 3, hex);
	CHECK_STR(hex, "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
	sha256Hex(data, 56, hex);	/* padding needs a second block */
	CHECK_STR(hex, "b35439a4ac6f0948b6d6f9e3c6af0f5f590ce20f1bde7090ef7970686ec6738a");
	sha256Hex(data, 64, hex);
	CHECK_STR(hex, "ffe054fe7ae0cb6dc65c3af9b61d5209f439851db43d0ba5997337df154668eb");
}

int
main(void)
{
	testNext();
	testValidate();
	testTexts();
	testRealFiles();
	testSha();
	return (testDone("test_hcd"));
}
