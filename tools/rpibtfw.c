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
#include "btboard.h"
#include "btbringup.h"
#include "btuart.h"
#include "btwait.h"
#include "hcd.h"

#define DEFAULT_DIR	"/usr/local/share/rpibt/firmware"
#define LINE_SPEED	BT_START_SPEED

/* Print the usage line and exit. */
static void
usage(void)
{
	fprintf(stderr, "usage: rpibtfw -d tty [-f file | -D dir] [-a addr] "
	    "[-S serial|auto] [-s speed] [-r ms] [-m ms] [-l ms] [-z] [-n] "
	    "[-v] [-q]\n"
	    "       rpibtfw -c -d tty -s speed [-q]\n"
	    "       rpibtfw -n -f file [-q]\n");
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

/* Parse a wait argument (milliseconds, 0 to BT_WAIT_MAX_MS), exit on junk. */
static unsigned
parseWait(const char *text)
{
	unsigned ms;

	if (btParseWaitMs(text, &ms) != 0)
		errx(EX_USAGE, "bad wait '%s': 0 to %u ms", text,
		    (unsigned)BT_WAIT_MAX_MS);
	return (ms);
}

/* Milliseconds between two monotonic readings. */
static long
elapsedMs(const struct timespec *a, const struct timespec *b)
{
	return ((long)(b->tv_sec - a->tv_sec) * 1000 +
	    (b->tv_nsec - a->tv_nsec) / 1000000);
}

/*
 * The mini UART has no rclk: uart_mu divides a fixed 250 MHz (right only
 * with core_freq=250 in config.txt, docs/hardware.md).  Refuse a speed that
 * its divisor misses by more than AUXMU_ERROR_MAX thousandths.
 */
static int
checkMiniUart(const char *tty, uint32_t speed, int quiet)
{
	uint32_t err = btMiniUartError(speed);

	if (btMiniUartSpeedOk(speed))
		return (EX_OK);
	if (quiet)
		printf("result=refused\nreason=miniUartDivisor\nspeed=%u\n"
		    "errorPermille=%u\n", (unsigned)speed, (unsigned)err);
	warnx("%s: cannot set %u bit/s: the mini UART's divisor of 250 MHz "
	    "misses it by %u.%u%%; use 230400, 460800 or 921600", tty,
	    (unsigned)speed, (unsigned)(err / 10), (unsigned)(err % 10));
	return (EX_CONFIG);
}

/*
 * Can the line run at speed?  The PL011 changes its divisor only when the
 * kernel knows its baud clock (dev.uart.N.rclk, docs/uart-speed.md); with
 * rclk 0 the speed command would be sent and the host never follow.  Refuse
 * before anything touches the line.  A tty or clock that cannot be read is
 * no reason to refuse.  EX_OK, or EX_CONFIG after naming the cause.
 */
static int
checkSpeed(const char *tty, uint32_t speed, int quiet, unsigned long *rclk)
{
	*rclk = 1;
	if (speed <= LINE_SPEED)
		return (EX_OK);
	if (btUartIsMiniUart(tty))
		return (checkMiniUart(tty, speed, quiet));
	if (btUartRclk(tty, rclk) != 0)
		return (EX_OK);
	if (!btSpeedNeedsClock(speed, *rclk))
		return (EX_OK);
	if (quiet)
		printf("result=refused\nreason=noBaudClock\nspeed=%u\nrclk=0\n",
		    (unsigned)speed);
	warnx("%s: cannot set %u bit/s: dev.uart.%d.rclk is 0, the UART has "
	    "no baud clock (docs/uart-speed.md); use %u or give the UART a "
	    "clock-frequency", tty, (unsigned)speed, btTtyUnit(tty),
	    (unsigned)LINE_SPEED);
	return (EX_CONFIG);
}

/* -c: only ask whether the line can run at the speed; nothing is sent. */
static int
checkLine(const char *tty, uint32_t speed, int quiet)
{
	unsigned long rclk;
	int rc;

	if (tty == NULL || speed == 0)
		usage();
	rc = checkSpeed(tty, speed, quiet, &rclk);
	if (rc != EX_OK)
		return (rc);
	if (quiet)
		printf("result=ok\nspeed=%u\n", (unsigned)speed);
	else
		printf("%s: %u bit/s possible\n", tty, (unsigned)speed);
	return (EX_OK);
}

/* -n: read and validate the file, print its record count and size. */
static int
checkOnly(const char *path, int quiet)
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
	if (quiet)
		printf("result=ok\nfile=%s\nrecords=%zu\nbytes=%zu\n", path,
		    info.records, info.bytes);
	else
		printf("%s: %zu records, %zu bytes, valid\n", path,
		    info.records, info.bytes);
	return (EX_OK);
}

/* Print what the bring-up found and did; -q: one key=value per line. */
static void
report(const struct btBringupResult *r, long ms, int quiet)
{
	char text[18];

	btAddrFormat(&r->addr, text);
	if (quiet) {
		printf("result=ok\n");
		printf("lmpSubversionBefore=0x%04x\n", r->before.lmpSubversion);
		printf("hciRevisionBefore=0x%04x\n", r->before.hciRevision);
		printf("lmpSubversionAfter=0x%04x\n", r->after.lmpSubversion);
		printf("hciRevisionAfter=0x%04x\n", r->after.hciRevision);
		printf("recordsSent=%zu\naddress=%s\ntimeMs=%ld\n",
		    r->recordsSent, text, ms);
		return;
	}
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
failure(const struct btUart *u, const struct btBringupResult *r, int rc,
    int quiet)
{
	if (quiet)
		printf("result=failed\nstage=%s\nrecord=%zu\nerror=%s\n",
		    r->stage, r->failedRecord, btErrText(rc));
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
	struct btBringupWaits waits;
	struct btBringupResult res;
	struct btUart uart;
	struct btAddr addr;
	struct timespec t0, t1;
	const char *tty = NULL, *file = NULL, *dir = DEFAULT_DIR;
	char serial[BT_SERIAL_MAX];
	unsigned long rclk;
	int ch, rc, noSend = 0, lineOnly = 0, quiet = 0;

	memset(&opts, 0, sizeof(opts));
	btBringupWaitsDefault(&waits);
	opts.waits = &waits;
	while ((ch = getopt(argc, argv, "a:cd:D:f:l:m:nqr:S:s:vz")) != -1) {
		switch (ch) {
		case 'a':
			if (btAddrParse(optarg, &addr) != 0)
				errx(EX_USAGE, "bad address '%s'", optarg);
			opts.addr = &addr;
			break;
		case 'c':
			lineOnly = 1;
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
		case 'l':
			waits.launchMs = parseWait(optarg);
			break;
		case 'm':
			waits.minidriverMs = parseWait(optarg);
			break;
		case 'n':
			noSend = 1;
			break;
		case 'q':
			quiet = 1;
			break;
		case 'r':
			waits.resetMs = parseWait(optarg);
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
		return (checkOnly(file, quiet));
	if (lineOnly)
		return (checkLine(tty, opts.speed, quiet));
	if (tty == NULL)
		usage();
	rc = checkSpeed(tty, opts.speed, quiet, &rclk);
	if (rc != EX_OK)
		return (rc);
	/* -S auto: the board serial from the node tree, if it has one. */
	if (opts.serial != NULL && strcmp(opts.serial, "auto") == 0)
		opts.serial = btOfwSerial(serial, sizeof(serial)) == 0 ?
		    serial : NULL;
	opts.patchPath = file;
	opts.patchDir = dir;

	rc = btUartOpen(&uart, tty, LINE_SPEED);
	if (rc != BT_OK)
		errx(EX_IOERR, "%s: %s", tty, btErrText(rc));
	(void)clock_gettime(CLOCK_MONOTONIC, &t0);
	rc = btBringup(&uart, &opts, &res);
	(void)clock_gettime(CLOCK_MONOTONIC, &t1);
	if (rc != BT_OK) {
		rc = failure(&uart, &res, rc, quiet);
		btUartClose(&uart);
		return (rc);
	}
	report(&res, elapsedMs(&t0, &t1), quiet);
	btUartClose(&uart);
	return (EX_OK);
}
