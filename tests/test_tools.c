/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 The freebsd-rpi-bt authors
 *
 * Host tests of tools/rpibtfw.c and tools/rpibtprobe.c (main renamed to
 * rpibtfwMain and rpibtprobeMain): each runs in a child process against the
 * fake radio on a pty in this process.  ofwdump and sysctl are stand-in
 * scripts found on PATH.  Covered: the prose output as before, -q, -S auto,
 * the refusal of a speed the UART has no clock for, every failure path.
 */

#include <ctype.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <sysexits.h>
#include <unistd.h>

#include "stub/stubrun.h"
#include "testrig.h"

int rpibtfwMain(int argc, char **argv);
int rpibtprobeMain(int argc, char **argv);

#define SERIAL		"0000000000123456"	/* gives b8:27:eb:b8:9e:fc */
#define SERIAL_ADDR	"b8:27:eb:b8:9e:fc"
#define RADIO_ADDR	"43:45:c0:00:1f:ac"

static struct runResult r;
static char dir[64];		/* patch file, stand-in programs, tty ttyLink */
static char patch[128];
static char ttyLink[160];		/* dir/cuau0 -> the pty */
static struct rig g;

/* Run the tool with an argument line made of fmt and the rest. */
static void
runTool(int (*fn)(int, char **), const char *fmt, ...)
{
	char line[400];
	va_list ap;

	va_start(ap, fmt);
	vsnprintf(line, sizeof(line), fmt, ap);
	va_end(ap);
	CHECK(stubRunLine(fn, line, &r) == 0);
}

/* A stand-in program name in dir that runs body; NULL body removes it. */
static void
stubProg(const char *name, const char *body)
{
	char path[200];
	FILE *fp;

	snprintf(path, sizeof(path), "%s/%s", dir, name);
	unlink(path);
	if (body == NULL)
		return;
	fp = fopen(path, "w");
	CHECK(fp != NULL);
	if (fp == NULL)
		return;
	fprintf(fp, "#!/bin/sh\n%s\n", body);
	fclose(fp);
	chmod(path, 0755);
}

/* A radio on a pty, with up to two scripted behaviours; thread running. */
static void
radioUp(const struct fakeRule *a, const struct fakeRule *b)
{
	faultReset();
	memset(&g, 0, sizeof(g));
	CHECK_EQ(frOpen(&g.r), 0);
	if (a != NULL)
		frAddRule(&g.r, a);
	if (b != NULL)
		frAddRule(&g.r, b);
	CHECK_EQ(frStart(&g.r), 0);
	unlink(ttyLink);
	CHECK_EQ(symlink(g.r.path, ttyLink), 0);
}

static void
radioDown(void)
{
	frClose(&g.r);
}

static void
radioPlain(void)
{
	radioUp(NULL, NULL);
}

/* Every line is key=value with a camelCase key (no prose). */
static void
allKeyValue(const char *text)
{
	const char *p = text;
	const char *eq;
	int lines = 0, ok = 1;

	while (*p != '\0') {
		const char *nl = strchr(p, '\n');
		const char *k;

		if (nl == NULL)
			nl = p + strlen(p);
		eq = memchr(p, '=', (size_t)(nl - p));
		if (eq == NULL || eq == p)
			ok = 0;
		for (k = p; eq != NULL && k < eq; k++)
			if (!isalpha((unsigned char)*k))
				ok = 0;
		lines++;
		p = *nl == '\0' ? nl : nl + 1;
	}
	CHECK(lines > 0);
	CHECK(ok);
	if (!ok)
		printf("  not key=value:\n%s", text);
}

static int
has(const char *haystack, const char *needle)
{
	int found = strstr(haystack, needle) != NULL;

	if (!found)
		printf("  missing '%s' in:\n%s\n", needle, haystack);
	return (found);
}

/* rpibtfw: arguments that are refused before anything is touched. */
static void
testFwUsage(void)
{
	runTool(rpibtfwMain, "");
	CHECK_EQ(r.status, EX_USAGE);
	CHECK(has(r.err, "usage: rpibtfw"));
	runTool(rpibtfwMain, "-d /dev/null stray");
	CHECK_EQ(r.status, EX_USAGE);
	runTool(rpibtfwMain, "-x");
	CHECK_EQ(r.status, EX_USAGE);
	runTool(rpibtfwMain, "-n");
	CHECK_EQ(r.status, EX_USAGE);
	runTool(rpibtfwMain, "-d /dev/null -s abc");
	CHECK_EQ(r.status, EX_USAGE);
	runTool(rpibtfwMain, "-d /dev/null -a nonsense");
	CHECK_EQ(r.status, EX_USAGE);
	runTool(rpibtfwMain, "-c -s 921600");
	CHECK_EQ(r.status, EX_USAGE);
	runTool(rpibtfwMain, "-c -d %s", ttyLink);
	CHECK_EQ(r.status, EX_USAGE);
	runTool(rpibtfwMain, "-d /nonexistent/tty -f %s", patch);
	CHECK_EQ(r.status, EX_IOERR);
}

/* rpibtfw: -r, -m and -l take milliseconds from 0 to 10000, nothing else. */
static void
testFwWaitUsage(void)
{
	static const char *const bad[] = { "-r -1", "-m abc", "-l 10001",
	    "-r ''", "-l 5ms", "-m 99999999999" };
	size_t i;

	for (i = 0; i < sizeof(bad) / sizeof(bad[0]); i++) {
		runTool(rpibtfwMain, "-d %s -f %s %s", ttyLink, patch, bad[i]);
		CHECK_EQ(r.status, EX_USAGE);
		CHECK(has(r.err, "bad wait"));
		CHECK_EQ(r.out[0], '\0');
	}
	/* Refused before the line is touched, also with -n and -c. */
	runTool(rpibtfwMain, "-n -f %s -r x", patch);
	CHECK_EQ(r.status, EX_USAGE);
	runTool(rpibtfwMain, "-c -d %s -s 921600 -l x", ttyLink);
	CHECK_EQ(r.status, EX_USAGE);
	CHECK(has(r.err, "bad wait"));
}

/* rpibtfw: the three waits are the ones asked for; the defaults stay. */
static void
testFwWaits(void)
{
	/* Commands: 0 Reset, 3 Download Minidriver, 7 Launch RAM, 8 Reset. */
	radioPlain();
	runTool(rpibtfwMain, "-d %s -f %s -r 0 -m 0 -l 0", ttyLink, patch);
	CHECK_EQ(r.status, 0);
	CHECK(gap(&g.r, 0, 1) < 50);
	CHECK(gap(&g.r, 3, 4) < 25);
	CHECK(gap(&g.r, 7, 8) < 100);
	CHECK(gap(&g.r, 8, 9) < 50);
	CHECK(has(r.out, "records sent: 4\n"));
	radioDown();

	radioPlain();
	runTool(rpibtfwMain, "-d %s -f %s -r 150 -m 120 -l 310 -q", ttyLink,
	    patch);
	CHECK_EQ(r.status, 0);
	CHECK(gap(&g.r, 0, 1) >= 150);
	CHECK(gap(&g.r, 3, 4) >= 120);
	CHECK(gap(&g.r, 7, 8) >= 310);
	CHECK(gap(&g.r, 8, 9) >= 150);
	radioDown();

	/* One wait alone: the others keep their defaults. */
	radioPlain();
	runTool(rpibtfwMain, "-d %s -f %s -l 0", ttyLink, patch);
	CHECK_EQ(r.status, 0);
	CHECK(gap(&g.r, 0, 1) >= 100);
	CHECK(gap(&g.r, 3, 4) >= 50);
	CHECK(gap(&g.r, 7, 8) < 100);
	radioDown();
}

/* rpibtfw -n: the file check, prose and -q. */
static void
testFwCheckFile(void)
{
	char bad[160];
	FILE *fp;

	runTool(rpibtfwMain, "-n -f %s", patch);
	CHECK_EQ(r.status, 0);
	CHECK(has(r.out, "4 records"));
	CHECK(has(r.out, "valid"));
	runTool(rpibtfwMain, "-n -q -f %s", patch);
	CHECK_EQ(r.status, 0);
	allKeyValue(r.out);
	CHECK(has(r.out, "result=ok\n"));
	CHECK(has(r.out, "records=4\n"));
	runTool(rpibtfwMain, "-n -f %s/missing.hcd", dir);
	CHECK_EQ(r.status, EX_NOINPUT);
	snprintf(bad, sizeof(bad), "%s/bad.hcd", dir);
	fp = fopen(bad, "w");
	CHECK(fp != NULL);
	if (fp != NULL) {
		fputs("not a patch file", fp);
		fclose(fp);
	}
	runTool(rpibtfwMain, "-n -f %s", bad);
	CHECK_EQ(r.status, EX_DATAERR);
	unlink(bad);
}

/* rpibtfw: a bring-up as before, then with -q, options and the address. */
static void
testFwBringup(void)
{
	radioPlain();
	runTool(rpibtfwMain, "-d %s -f %s", ttyLink, patch);
	CHECK_EQ(r.status, 0);
	CHECK(has(r.out, "version before: lmp subversion 0x6119, hci revision 0x0001\n"));
	CHECK(has(r.out, "version after:  lmp subversion 0x6119, hci revision 0x2222\n"));
	CHECK(has(r.out, "records sent: 4\n"));
	CHECK(has(r.out, "address: " RADIO_ADDR "\n"));
	CHECK(has(r.out, "time: "));
	radioDown();

	radioPlain();
	runTool(rpibtfwMain, "-d %s -f %s -q", ttyLink, patch);
	CHECK_EQ(r.status, 0);
	allKeyValue(r.out);
	CHECK(has(r.out, "result=ok\n"));
	CHECK(has(r.out, "lmpSubversionBefore=0x6119\n"));
	CHECK(has(r.out, "hciRevisionBefore=0x0001\n"));
	CHECK(has(r.out, "lmpSubversionAfter=0x6119\n"));
	CHECK(has(r.out, "hciRevisionAfter=0x2222\n"));
	CHECK(has(r.out, "recordsSent=4\n"));
	CHECK(has(r.out, "address=" RADIO_ADDR "\n"));
	CHECK(has(r.out, "timeMs="));
	radioDown();

	/* -a, -z, -v, -D and a speed the clock allows (unreadable: allowed). */
	radioPlain();
	runTool(rpibtfwMain, "-d %s -D %s -a b8:27:eb:12:34:56 -z -v -s 115200",
	    ttyLink, dir);
	CHECK_EQ(r.status, 0);
	CHECK(has(r.out, "address: b8:27:eb:12:34:56\n"));
	radioDown();
}

/* rpibtfw -S: a serial, "auto" with and without ofwdump. */
static void
testFwSerial(void)
{
	radioPlain();
	runTool(rpibtfwMain, "-d %s -f %s -S %s", ttyLink, patch, SERIAL);
	CHECK(has(r.out, "address: " SERIAL_ADDR "\n"));
	radioDown();

	stubProg("ofwdump", "printf 'Node 0x48: \\n  serial-number:\\n"
	    "    30 30 \\n    '\"'\"'" SERIAL "'\"'\"'\\n'");
	radioPlain();
	runTool(rpibtfwMain, "-d %s -f %s -S auto", ttyLink, patch);
	CHECK_EQ(r.status, 0);
	CHECK(has(r.out, "address: " SERIAL_ADDR "\n"));
	radioDown();

	stubProg("ofwdump", "exit 1");
	radioPlain();
	runTool(rpibtfwMain, "-d %s -f %s -S auto", ttyLink, patch);
	CHECK_EQ(r.status, 0);
	CHECK(has(r.out, "address: " RADIO_ADDR "\n"));
	radioDown();
	stubProg("ofwdump", NULL);
}

/* rpibtfw: no baud clock, no speed above 115200, nothing sent. */
static void
testFwRefusal(void)
{
	stubProg("sysctl", "[ \"$2\" = dev.uart.0.rclk ] && echo 0");
	radioPlain();
	runTool(rpibtfwMain, "-d %s -f %s -s 921600", ttyLink, patch);
	CHECK_EQ(r.status, EX_CONFIG);
	CHECK(has(r.err, "cannot set 921600 bit/s"));
	CHECK(has(r.err, "dev.uart.0.rclk is 0"));
	CHECK_EQ(r.out[0], '\0');
	CHECK_EQ(frLogCount(&g.r), 0);
	runTool(rpibtfwMain, "-d %s -f %s -s 921600 -q", ttyLink, patch);
	CHECK_EQ(r.status, EX_CONFIG);
	allKeyValue(r.out);
	CHECK(has(r.out, "result=refused\nreason=noBaudClock\nspeed=921600\nrclk=0\n"));
	CHECK_EQ(frLogCount(&g.r), 0);
	/* -c asks the same without a radio. */
	runTool(rpibtfwMain, "-c -d %s -s 921600", ttyLink);
	CHECK_EQ(r.status, EX_CONFIG);
	runTool(rpibtfwMain, "-c -q -d %s -s 3000000", ttyLink);
	CHECK_EQ(r.status, EX_CONFIG);
	CHECK(has(r.out, "result=refused\n"));
	/* The start speed and anything below it never need a clock. */
	runTool(rpibtfwMain, "-c -d %s -s 115200", ttyLink);
	CHECK_EQ(r.status, 0);
	CHECK(has(r.out, "115200 bit/s possible\n"));
	CHECK_EQ(frLogCount(&g.r), 0);
	radioDown();

	/* A clock: the speed goes through (the fake radio follows it). */
	stubProg("sysctl", "echo 48000000");
	radioPlain();
	runTool(rpibtfwMain, "-c -d %s -s 921600", ttyLink);
	CHECK_EQ(r.status, 0);
	CHECK(has(r.out, "921600 bit/s possible\n"));
	runTool(rpibtfwMain, "-c -q -d %s -s 921600", ttyLink);
	CHECK_EQ(r.status, 0);
	allKeyValue(r.out);
	CHECK(has(r.out, "result=ok\nspeed=921600\n"));
	runTool(rpibtfwMain, "-d %s -f %s -s 921600", ttyLink, patch);
	CHECK_EQ(r.status, 0);
	CHECK(has(r.out, "records sent: 4\n"));
	radioDown();

	/*
	 * The mini UART: rclk 0 is no reason to refuse, uart_mu's divisor of
	 * 250 MHz is.  Nothing reaches the radio either way (-c).
	 */
	stubProg("sysctl", "case $2 in *.%desc) echo 'BCM2835 Mini-UART';; "
	    "*) echo 0;; esac");
	radioPlain();
	runTool(rpibtfwMain, "-c -d %s -s 460800", ttyLink);
	CHECK_EQ(r.status, 0);
	CHECK(has(r.out, "460800 bit/s possible\n"));
	runTool(rpibtfwMain, "-c -d %s -s 3000000", ttyLink);
	CHECK_EQ(r.status, EX_CONFIG);
	CHECK(has(r.err, "cannot set 3000000 bit/s"));
	CHECK(has(r.err, "misses it by 5.4%"));
	runTool(rpibtfwMain, "-c -q -d %s -s 1000000", ttyLink);
	CHECK_EQ(r.status, EX_CONFIG);
	allKeyValue(r.out);
	CHECK(has(r.out, "result=refused\nreason=miniUartDivisor\n"
	    "speed=1000000\nerrorPermille=24\n"));
	CHECK_EQ(frLogCount(&g.r), 0);
	radioDown();

	/* A tty that is no uart(4) unit, or no sysctl: not a reason to refuse. */
	stubProg("sysctl", "echo 0");
	radioPlain();
	runTool(rpibtfwMain, "-c -d %s -s 921600", g.r.path);
	CHECK_EQ(r.status, 0);
	stubProg("sysctl", NULL);
	runTool(rpibtfwMain, "-c -d %s -s 921600", ttyLink);
	CHECK_EQ(r.status, 0);
	radioDown();
}

/* rpibtfw: a failed stage is named, the exit code follows the error. */
static void
testFwFailure(void)
{
	struct fakeRule st, rec;

	st = rule(BT_HCI_READ_LOCAL_VERSION, 1);
	st.status = 0x01;
	radioUp(&st, NULL);
	runTool(rpibtfwMain, "-d %s -f %s", ttyLink, patch);
	CHECK_EQ(r.status, EX_UNAVAILABLE);
	CHECK(has(r.err, "controller status 0x01"));
	CHECK_EQ(r.out[0], '\0');
	radioDown();

	radioUp(&st, NULL);
	runTool(rpibtfwMain, "-d %s -f %s -q", ttyLink, patch);
	CHECK_EQ(r.status, EX_UNAVAILABLE);
	allKeyValue(r.out);
	CHECK(has(r.out, "result=failed\n"));
	CHECK(has(r.out, "record=0\n"));
	CHECK(has(r.out, "stage="));
	CHECK(has(r.out, "error="));
	radioDown();

	rec = rule(BT_BCM_WRITE_RAM, 2);
	rec.status = 0x01;
	radioUp(&rec, NULL);
	runTool(rpibtfwMain, "-d %s -f %s", ttyLink, patch);
	CHECK_EQ(r.status, EX_UNAVAILABLE);
	CHECK(has(r.err, "failed at record"));
	radioDown();

	rec = rule(BT_HCI_RESET, 1);
	rec.hangup = 1;
	radioUp(&rec, NULL);
	runTool(rpibtfwMain, "-d %s -f %s", ttyLink, patch);
	CHECK(r.status == EX_IOERR || r.status == EX_UNAVAILABLE);
	radioDown();
#ifndef __FreeBSD__
	/* No such speed constant here: the stage fails with a bad argument. */
	radioPlain();
	runTool(rpibtfwMain, "-d %s -f %s -s 4000000", ttyLink, patch);
	CHECK_EQ(r.status, EX_USAGE);
	radioDown();
#endif
}

/* rpibtprobe: arguments, the prose, -q, and every failing step. */
static void
testProbe(void)
{
	struct fakeRule st, shortRet;
	static const uint8_t two[] = { 0x00, 0x01 };

	runTool(rpibtprobeMain, "");
	CHECK_EQ(r.status, EX_USAGE);
	CHECK(has(r.err, "usage: rpibtprobe"));
	runTool(rpibtprobeMain, "-x");
	CHECK_EQ(r.status, EX_USAGE);
	runTool(rpibtprobeMain, "-d /dev/null stray");
	CHECK_EQ(r.status, EX_USAGE);
	runTool(rpibtprobeMain, "-d /dev/null -s 0");
	CHECK_EQ(r.status, EX_USAGE);
	runTool(rpibtprobeMain, "-d /nonexistent/tty");
	CHECK_EQ(r.status, EX_IOERR);
#ifndef __FreeBSD__
	runTool(rpibtprobeMain, "-d /dev/null -s 4000000");
	CHECK_EQ(r.status, EX_USAGE);
#endif

	radioPlain();
	runTool(rpibtprobeMain, "-d %s -v", ttyLink);
	CHECK_EQ(r.status, 0);
	CHECK(has(r.out, "reset:      ok\n"));
	CHECK(has(r.out, "hci:        version "));
	CHECK(has(r.out, "lmp:        version "));
	CHECK(has(r.out, "company:    0x"));
	CHECK(has(r.out, "patch:      "));
	CHECK(has(r.out, "address:    " RADIO_ADDR));
	CHECK(has(r.out, "name:       "));
	radioDown();

	radioPlain();
	runTool(rpibtprobeMain, "-d %s -q", ttyLink);
	CHECK_EQ(r.status, 0);
	allKeyValue(r.out);
	CHECK(has(r.out, "resetTries=1\nreset=ok\n"));
	CHECK(has(r.out, "hciVersion="));
	CHECK(has(r.out, "hciRevision=0x"));
	CHECK(has(r.out, "lmpVersion="));
	CHECK(has(r.out, "lmpSubversion=0x6119\n"));
	CHECK(has(r.out, "company=0x"));
	CHECK(has(r.out, "patch=BCM4345C0.hcd\n"));
	CHECK(has(r.out, "address=" RADIO_ADDR "\n"));
	CHECK(has(r.out, "addressDefault="));
	CHECK(has(r.out, "name="));
	radioDown();

	/* A subversion with no patch file, an address of its own. */
	radioPlain();
	g.r.subversion = 0x1234;
	btAddrParse("b8:27:eb:12:34:56", &g.r.addr);
	runTool(rpibtprobeMain, "-d %s", ttyLink);
	CHECK(has(r.out, "patch:      none known for subversion 0x1234\n"));
	CHECK(has(r.out, "address:    b8:27:eb:12:34:56\n"));
	runTool(rpibtprobeMain, "-d %s -q", ttyLink);
	CHECK(has(r.out, "patch=none\n"));
	CHECK(has(r.out, "addressDefault=0\n"));
	radioDown();

	/* Each question failing alone, all four still asked. */
	st = rule(BT_HCI_RESET, 1);
	st.status = 0x01;
	radioUp(&st, NULL);
	runTool(rpibtprobeMain, "-d %s -q", ttyLink);
	CHECK_EQ(r.status, EX_PROTOCOL);
	CHECK(has(r.out, "reset=failed\n"));
	CHECK(has(r.out, "hciVersion="));
	CHECK(has(r.err, "HCI_Reset: controller status 0x01"));
	CHECK(has(r.out, "resetTries=1\n"));
	radioDown();

	/* No answer to the first Reset: sent again, answered. */
	st = rule(BT_HCI_RESET, 1);
	st.silent = 1;
	radioUp(&st, NULL);
	runTool(rpibtprobeMain, "-d %s -q", ttyLink);
	CHECK_EQ(r.status, 0);
	CHECK(has(r.out, "resetTries=2\nreset=ok\n"));
	radioDown();
	radioUp(&st, NULL);
	runTool(rpibtprobeMain, "-d %s", ttyLink);
	CHECK_EQ(r.status, 0);
	CHECK(has(r.out, "reset:      ok, answered on the second try\n"));
	radioDown();

	/* No answer to either: failed after two tries. */
	st = rule(BT_HCI_RESET, 0);
	st.silent = 1;
	radioUp(&st, NULL);
	runTool(rpibtprobeMain, "-d %s -q", ttyLink);
	CHECK_EQ(r.status, EX_UNAVAILABLE);
	CHECK(has(r.out, "resetTries=2\nreset=failed\n"));
	CHECK(has(r.out, "hciVersion="));
	radioDown();

	st = rule(BT_HCI_READ_LOCAL_VERSION, 1);
	st.status = 0x01;
	radioUp(&st, NULL);
	runTool(rpibtprobeMain, "-d %s -q", ttyLink);
	CHECK(has(r.out, "version=failed\n"));
	CHECK(has(r.out, "address="));
	radioDown();

	st = rule(BT_HCI_READ_BD_ADDR, 1);
	st.status = 0x01;
	radioUp(&st, NULL);
	runTool(rpibtprobeMain, "-d %s -q", ttyLink);
	CHECK(has(r.out, "address=failed\n"));
	CHECK(has(r.out, "name="));
	radioDown();

	st = rule(BT_HCI_READ_LOCAL_NAME, 1);
	st.status = 0x01;
	radioUp(&st, NULL);
	runTool(rpibtprobeMain, "-d %s", ttyLink);
	CHECK_EQ(r.status, EX_PROTOCOL);
	CHECK(has(r.err, "Read_Local_Name"));
	radioDown();

	/* Answers too short to decode. */
	shortRet = rule(BT_HCI_READ_BD_ADDR, 1);
	shortRet.useRet = 1;
	shortRet.ret = two;
	shortRet.retLen = sizeof(two);
	radioUp(&shortRet, NULL);
	runTool(rpibtprobeMain, "-d %s", ttyLink);
	CHECK_EQ(r.status, EX_PROTOCOL);
	radioDown();
	shortRet = rule(BT_HCI_READ_LOCAL_VERSION, 1);
	shortRet.useRet = 1;
	shortRet.ret = two;
	shortRet.retLen = sizeof(two);
	radioUp(&shortRet, NULL);
	runTool(rpibtprobeMain, "-d %s", ttyLink);
	CHECK_EQ(r.status, EX_PROTOCOL);
	radioDown();

	/* The line drops: a tty error. */
	st = rule(BT_HCI_READ_LOCAL_NAME, 1);
	st.hangup = 1;
	radioUp(&st, NULL);
	runTool(rpibtprobeMain, "-d %s", ttyLink);
	CHECK(r.status == EX_IOERR || r.status == EX_UNAVAILABLE);
	radioDown();

	/* No answer at all to the last question. */
	st = rule(BT_HCI_READ_LOCAL_NAME, 1);
	st.silent = 1;
	radioUp(&st, NULL);
	runTool(rpibtprobeMain, "-d %s", ttyLink);
	CHECK_EQ(r.status, EX_UNAVAILABLE);
	radioDown();

	/* The default wait without -r. */
	radioPlain();
	runTool(rpibtprobeMain, "-d %s", ttyLink);
	CHECK(gap(&g.r, 0, 1) >= 100);
	radioDown();

	/* -r: the wait after Reset, 0 to 10000 ms. */
	radioPlain();
	runTool(rpibtprobeMain, "-d %s -r 0", ttyLink);
	CHECK_EQ(r.status, 0);
	CHECK(gap(&g.r, 0, 1) < 50);
	radioDown();
	radioPlain();
	runTool(rpibtprobeMain, "-d %s -r 180 -q", ttyLink);
	CHECK_EQ(r.status, 0);
	CHECK(gap(&g.r, 0, 1) >= 180);
	radioDown();
	runTool(rpibtprobeMain, "-d %s -r -1", ttyLink);
	CHECK_EQ(r.status, EX_USAGE);
	CHECK(has(r.err, "bad wait"));
	runTool(rpibtprobeMain, "-d %s -r 10001", ttyLink);
	CHECK_EQ(r.status, EX_USAGE);
	runTool(rpibtprobeMain, "-d %s -r x", ttyLink);
	CHECK_EQ(r.status, EX_USAGE);
}

int
main(void)
{
	uint8_t file[256];
	const char *oldPath = getenv("PATH");
	char saved[1024];
	size_t n;

	snprintf(saved, sizeof(saved), "%s", oldPath != NULL ? oldPath : "");
	stubInit();
	tmpDir(dir);
	n = hcdBuild(file, 3);
	tmpWrite(dir, "BCM4345C0.hcd", file, n, patch);
	snprintf(ttyLink, sizeof(ttyLink), "%s/cuau0", dir);
	setenv("PATH", dir, 1);

	testFwUsage();
	testFwWaitUsage();
	testFwCheckFile();
	testFwBringup();
	testFwWaits();
	testFwSerial();
	testFwRefusal();
	testFwFailure();
	testProbe();

	setenv("PATH", saved, 1);
	unlink(ttyLink);
	stubProg("ofwdump", NULL);
	stubProg("sysctl", NULL);
	unlink(patch);
	rmdir(dir);
	stubReapAll();
	return (testDone("test_tools"));
}
