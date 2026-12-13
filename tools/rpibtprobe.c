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
 * rpibtprobe: ask the radio four standard questions over a tty and print
 * the decoded answers: HCI_Reset, Read_Local_Version, Read_BD_ADDR,
 * Read_Local_Name. Exit 0 only if all four were answered.
 */

#include <sys/types.h>

#include <ctype.h>
#include <err.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <sysexits.h>
#include <unistd.h>

#include "btaddr.h"
#include "bthci.h"
#include "btuart.h"
#include "hcd.h"
#include "btwait.h"

#define DEFAULT_SPEED	115200
#define ANSWER_MS	2000
#define NAME_LEN	248
/*
 * HCI_Reset is sent twice at most: right after power-up the Pi 4's radio
 * (CYW43455 on the mini UART) at times sends no answer to the first
 * command and answers every later one (docs/testing.md, fw-test.sh).
 */
#define RESET_TRIES	2

static void usage(void) __attribute__((noreturn));

/* -q: key=value lines (camelCase keys, one per line) instead of prose. */
static int quiet;

/* Print the option summary and leave with EX_USAGE. */
static void
usage(void)
{
	fprintf(stderr, "usage: rpibtprobe -d tty [-s speed] [-r ms] [-v] [-q]\n");
	exit(EX_USAGE);
}

/* Map a library error to a sysexits code. */
static int
exitCode(int err)
{
	switch (err) {
	case BT_ERR_IO: return (EX_IOERR);
	case BT_ERR_TIMEOUT: return (EX_UNAVAILABLE);
	case BT_ERR_ARG: return (EX_USAGE);
	default: return (EX_PROTOCOL);
	}
}

/* Report a failed step on stderr, naming the step; returns the exit code. */
static int
failStep(const struct btUart *u, const char *step, const char *key, int err)
{
	if (quiet)
		printf("%s=failed\n", key);
	if (err == BT_ERR_STATUS)
		warnx("%s: controller status 0x%02x", step, u->lastStatus);
	else
		warnx("%s: %s", step, btErrText(err));
	return (exitCode(err));
}

/* Parse a decimal speed; exits with usage on garbage. */
static uint32_t
parseSpeed(const char *s)
{
	char *end;
	unsigned long v;

	v = strtoul(s, &end, 10);
	if (*s == '\0' || *end != '\0' || v == 0 || v > 4000000UL)
		errx(EX_USAGE, "bad speed: %s", s);
	return ((uint32_t)v);
}

/* Parse a wait in milliseconds; exits with usage on garbage. */
static unsigned
parseWait(const char *s)
{
	unsigned ms;

	if (btParseWaitMs(s, &ms) != 0)
		errx(EX_USAGE, "bad wait '%s': 0 to %u ms", s,
		    (unsigned)BT_WAIT_MAX_MS);
	return (ms);
}

/*
 * HCI_Reset, again once if no answer came, then waitMs (docs/chip.md 3).
 * The number of tries is printed as resetTries with -q.
 */
static int
probeReset(struct btUart *u, unsigned waitMs)
{
	int err, tries = 0;

	do {
		tries++;
		err = btUartCommand(u, BT_HCI_RESET, NULL, 0, NULL, 0, NULL,
		    ANSWER_MS);
	} while (err == BT_ERR_TIMEOUT && tries < RESET_TRIES);
	if (quiet)
		printf("resetTries=%d\n", tries);
	if (err != BT_OK)
		return (failStep(u, "HCI_Reset", "reset", err));
	btSleepMs(waitMs);
	if (quiet)
		printf("reset=ok\n");
	else
		printf("reset:      ok%s\n", tries > 1 ? ", answered on the "
		    "second try" : "");
	return (0);
}

/* Read_Local_Version and the patch file its subversion maps to. */
static int
probeVersion(struct btUart *u)
{
	uint8_t ret[16];
	size_t n;
	struct btHciVersion v;
	const char *file;
	int err;

	err = btUartCommand(u, BT_HCI_READ_LOCAL_VERSION, NULL, 0, ret,
	    sizeof(ret), &n, ANSWER_MS);
	if (err != BT_OK)
		return (failStep(u, "Read_Local_Version", "version", err));
	if (btHciVersionDecode(ret, n, &v) != 0)
		return (failStep(u, "Read_Local_Version", "version",
		    BT_ERR_PROTO));
	file = hcdFileForSubversion(v.lmpSubversion);
	if (quiet) {
		printf("hciVersion=%u\nhciRevision=0x%04x\n", v.hciVersion,
		    v.hciRevision);
		printf("lmpVersion=%u\nlmpSubversion=0x%04x\n", v.lmpVersion,
		    v.lmpSubversion);
		printf("company=0x%04x\npatch=%s\n", v.manufacturer,
		    file != NULL ? file : "none");
		return (0);
	}
	printf("hci:        version %u revision 0x%04x\n", v.hciVersion,
	    v.hciRevision);
	printf("lmp:        version %u subversion 0x%04x\n", v.lmpVersion,
	    v.lmpSubversion);
	printf("company:    0x%04x\n", v.manufacturer);
	if (file != NULL)
		printf("patch:      %s\n", file);
	else
		printf("patch:      none known for subversion 0x%04x\n",
		    v.lmpSubversion);
	return (0);
}

/* Read_BD_ADDR, flagging the "unset" values. */
static int
probeAddr(struct btUart *u)
{
	uint8_t ret[16];
	size_t n;
	struct btAddr a;
	char text[18];
	int err;

	err = btUartCommand(u, BT_HCI_READ_BD_ADDR, NULL, 0, ret, sizeof(ret),
	    &n, ANSWER_MS);
	if (err != BT_OK)
		return (failStep(u, "Read_BD_ADDR", "address", err));
	if (n < 6)
		return (failStep(u, "Read_BD_ADDR", "address", BT_ERR_PROTO));
	for (err = 0; err < 6; err++)
		a.b[err] = ret[err];
	btAddrFormat(&a, text);
	if (quiet)
		printf("address=%s\naddressDefault=%d\n", text,
		    btAddrIsDefault(&a));
	else
		printf("address:    %s%s\n", text, btAddrIsDefault(&a) ?
		    " (default, no address of its own)" : "");
	return (0);
}

/* Read_Local_Name; the 248-byte field is NUL padded. */
static int
probeName(struct btUart *u)
{
	uint8_t ret[NAME_LEN + 8];
	size_t n, i;
	int err;

	err = btUartCommand(u, BT_HCI_READ_LOCAL_NAME, NULL, 0, ret,
	    sizeof(ret), &n, ANSWER_MS);
	if (err != BT_OK)
		return (failStep(u, "Read_Local_Name", "name", err));
	printf(quiet ? "name=" : "name:       ");
	for (i = 0; i < n && ret[i] != '\0'; i++)
		putchar(isprint(ret[i]) ? ret[i] : '?');
	putchar('\n');
	return (0);
}

int
main(int argc, char **argv)
{
	struct btUart u;
	const char *tty = NULL;
	uint32_t speed = DEFAULT_SPEED;
	unsigned resetWaitMs = BT_WAIT_RESET_MS;
	int trace = 0, ch, err, rc = 0, r;

	while ((ch = getopt(argc, argv, "d:qr:s:v")) != -1) {
		switch (ch) {
		case 'd':
			tty = optarg;
			break;
		case 'q':
			quiet = 1;
			break;
		case 'r':
			resetWaitMs = parseWait(optarg);
			break;
		case 's':
			speed = parseSpeed(optarg);
			break;
		case 'v':
			trace = 1;
			break;
		default:
			usage();
		}
	}
	if (tty == NULL || optind != argc)
		usage();
	err = btUartOpen(&u, tty, speed);
	if (err != BT_OK)
		errx(exitCode(err), "open %s at %u: %s", tty, (unsigned)speed,
		    btErrText(err));
	u.trace = trace;
	/* Ask all four even if one fails; report the first failure's code. */
	r = probeReset(&u, resetWaitMs);
	rc = rc ? rc : r;
	r = probeVersion(&u);
	rc = rc ? rc : r;
	r = probeAddr(&u);
	rc = rc ? rc : r;
	r = probeName(&u);
	rc = rc ? rc : r;
	btUartClose(&u);
	return (rc);
}
