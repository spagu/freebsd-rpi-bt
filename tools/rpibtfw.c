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


#include <err.h>
#include <getopt.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sysexits.h>
#include <time.h>
#include <unistd.h>

#include "btaddr.h"
#include "btbringup.h"
#include "btuart.h"
#include "hcd.h"

#define DEFAULT_DIR	"/usr/local/share/rpibt/firmware"
#define LINE_SPEED	115200

/* Print the usage line and exit. */
static void
usage(void)
{
	fprintf(stderr, "usage: rpibtfw -d tty [-f file | -D dir] [-a addr] "
	    "[-S serial] [-s speed] [-z] [-n] [-v]\n");
	exit(EX_USAGE);
}

/* Parse a speed argument (decimal bit/s), exit on junk. */
static uint32_t
parseSpeed(const char *text)
{
	char *end;
	unsigned long v;

	v = strtoul(text, &end, 10);
	if (*text == '\0' || *end != '\0' || v == 0 || v > 4000000UL)
		errx(EX_USAGE, "bad speed '%s'", text);
	return ((uint32_t)v);
}

/* Milliseconds between two monotonic readings. */
static long
elapsedMs(const struct timespec *a, const struct timespec *b)
{
	return ((long)(b->tv_sec - a->tv_sec) * 1000 +
	    (b->tv_nsec - a->tv_nsec) / 1000000);
}

/* -n: read and validate the file, print its record count and size. */
static int
checkOnly(const char *path)
{
	struct hcdInfo info;
	uint8_t *data;
	size_t size;
	int rc;

	if (path == NULL)
		errx(EX_USAGE, "-n needs -f file");
	if (btPatchRead(path, &data, &size) != BT_OK)
		err(EX_NOINPUT, "%s", path);
	rc = hcdValidate(data, size, &info);
	free(data);
	if (rc != HCD_OK)
		errx(EX_DATAERR, "%s: %s", path, hcdReasonText(rc));
	printf("%s: %zu records, %zu bytes, valid\n", path, info.records,
	    info.bytes);
	return (EX_OK);
}

/* Print what the bring-up found and did. */
static void
report(const struct btBringupResult *r, long ms)
{
	char text[18];

	btAddrFormat(&r->addr, text);
	printf("version before: lmp subversion 0x%04x, hci revision 0x%04x\n",
	    r->before.lmpSubversion, r->before.hciRevision);
	printf("version after:  lmp subversion 0x%04x, hci revision 0x%04x\n",
	    r->after.lmpSubversion, r->after.hciRevision);
	printf("records sent: %zu\n", r->recordsSent);
	printf("address: %s\n", text);
	printf("time: %ld ms\n", ms);
}

/* Name the failed stage (and record) on stderr, exit code from the error. */
static int
failure(const struct btUart *u, const struct btBringupResult *r, int rc)
{
	if (r->failedRecord != 0)
		warnx("stage %s failed at record %zu: %s", r->stage,
		    r->failedRecord, btErrText(rc));
	else
		warnx("stage %s failed: %s", r->stage, btErrText(rc));
	if (rc == BT_ERR_STATUS)
		warnx("controller status 0x%02x", u->lastStatus);
	if (rc == BT_ERR_ARG)
		return (EX_USAGE);
	return (rc == BT_ERR_IO ? EX_IOERR : EX_UNAVAILABLE);
}

int
main(int argc, char *argv[])
{
	struct btBringupOpts opts;
	struct btBringupResult res;
	struct btUart uart;
	struct btAddr addr;
	struct timespec t0, t1;
	const char *tty = NULL, *file = NULL, *dir = DEFAULT_DIR;
	int ch, rc, noSend = 0;

	memset(&opts, 0, sizeof(opts));
	while ((ch = getopt(argc, argv, "a:d:D:f:nS:s:vz")) != -1) {
		switch (ch) {
		case 'a':
			if (btAddrParse(optarg, &addr) != 0)
				errx(EX_USAGE, "bad address '%s'", optarg);
			opts.addr = &addr;
			break;
		case 'd':
			tty = optarg;
			break;
		case 'D':
			dir = optarg;
			break;
		case 'f':
			file = optarg;
			break;
		case 'n':
			noSend = 1;
			break;
		case 'S':
			opts.serial = optarg;
			break;
		case 's':
			opts.speed = parseSpeed(optarg);
			break;
		case 'v':
			opts.trace = 1;
			break;
		case 'z':
			opts.setSleepOff = 1;
			break;
		default:
			usage();
		}
	}
	if (argc != optind)
		usage();
	if (noSend)
		return (checkOnly(file));
	if (tty == NULL)
		usage();
	opts.patchPath = file;
	opts.patchDir = dir;

	rc = btUartOpen(&uart, tty, LINE_SPEED);
	if (rc != BT_OK)
		errx(EX_IOERR, "%s: %s", tty, btErrText(rc));
	(void)clock_gettime(CLOCK_MONOTONIC, &t0);
	rc = btBringup(&uart, &opts, &res);
	(void)clock_gettime(CLOCK_MONOTONIC, &t1);
	if (rc != BT_OK) {
		rc = failure(&uart, &res, rc);
		btUartClose(&uart);
		return (rc);
	}
	report(&res, elapsedMs(&t0, &t1));
	btUartClose(&uart);
	return (EX_OK);
}
