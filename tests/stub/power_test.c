/*
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 The freebsd-rpi-bt authors
 *
 * tools/rpibtpower.c (main renamed to rpibtpowerMain) in a child process
 * against the libgpio stub: sequences, waits, pin model of the Pi 4
 * expander, every error path.
 */

#include <sysexits.h>
#include <unistd.h>

#include "../testlib.h"
#include "gpiostub.h"
#include "stubrun.h"

int rpibtpowerMain(int argc, char **argv);

static struct runResult r;

/* Stand-in for usleep(3): log the wait, do not sleep. */
int
usleep(useconds_t us)
{

	stubLog("sleep %u", (unsigned)us);
	return (0);
}

/* run line: fresh log, same pins, run the command line in a child. */
static void
run(const char *line)
{

	stubLogReset();
	gpioStubClearFail();
	CHECK(stubRunLine(rpibtpowerMain, line, &r) == 0);
}

/* runFresh line: also a fresh board. */
static void
runFresh(const char *line)
{

	gpioStubReset();
	run(line);
}

/* Log text must equal the lines. */
#define LOG(...)	logIs((const char *[]){ __VA_ARGS__, NULL }, __LINE__)

/* Compare the log with a NULL-terminated list of lines. */
static void
logIs(const char **lines, int line)
{
	char want[STUB_LOG_SIZE] = "";
	int i;

	for (i = 0; lines[i] != NULL; i++) {
		strcat(want, lines[i]);
		strcat(want, "\n");
	}
	testAsserts++;
	if (strcmp(want, stubLogText()) != 0) {
		printf("FAIL line %d: log\n--- want\n%s--- got\n%s", line,
		    want, stubLogText());
		testFails++;
	}
}

/* Fail with a message on stderr containing text and the status. */
static void
failsWith(int status, const char *text)
{

	CHECK_EQ(r.status, status);
	CHECK(strstr(r.err, text) != NULL);
	if (strstr(r.err, text) == NULL)
		printf("  stderr: %s\n", r.err);
}

/* Zero 2 W: plain SoC pin. */
static void
testSoc(void)
{

	runFresh("-f /dev/gpioc0 -p 42 on");
	CHECK_EQ(r.status, 0);
	LOG("open /dev/gpioc0", "flags /dev/gpioc0 42 0x2",
	    "phys /dev/gpioc0 42 0", "set /dev/gpioc0 42 1",
	    "phys /dev/gpioc0 42 1", "sleep 150000", "close /dev/gpioc0");
	run("-f /dev/gpioc0 -p 42 status");
	CHECK_STR(r.out, "1\n");
	run("-f /dev/gpioc0 -p 42 off");
	CHECK_EQ(r.status, 0);
	LOG("open /dev/gpioc0", "flags /dev/gpioc0 42 0x2",
	    "phys /dev/gpioc0 42 1", "set /dev/gpioc0 42 0",
	    "phys /dev/gpioc0 42 0", "close /dev/gpioc0");
	run("-f /dev/gpioc0 -p 42 status");
	CHECK_STR(r.out, "0\n");
	run("-f /dev/gpioc0 -p 42 -I status");
	CHECK_STR(r.out, "1\n");
	run("-f /dev/gpioc0 -p 42 cycle");
	CHECK_EQ(r.status, 0);
	LOG("open /dev/gpioc0", "flags /dev/gpioc0 42 0x2",
	    "phys /dev/gpioc0 42 0", "set /dev/gpioc0 42 0",
	    "phys /dev/gpioc0 42 0", "sleep 100000",
	    "flags /dev/gpioc0 42 0x2", "phys /dev/gpioc0 42 0",
	    "set /dev/gpioc0 42 1", "phys /dev/gpioc0 42 1", "sleep 150000",
	    "close /dev/gpioc0");
}

/* Pi 4: expander on gpioc1, preset, inverted read-back. */
static void
testExpander(void)
{

	/* Without the preset the pin glitches low first: why -H exists. */
	runFresh("-f /dev/gpioc1 -p 0 on");
	LOG("open /dev/gpioc1", "flags /dev/gpioc1 0 0x2",
	    "phys /dev/gpioc1 0 0", "set /dev/gpioc1 0 1",
	    "phys /dev/gpioc1 0 1", "sleep 150000", "close /dev/gpioc1");
	runFresh("-f /dev/gpioc1 -p 0 -H on");
	CHECK_EQ(r.status, 0);
	LOG("open /dev/gpioc1", "flags /dev/gpioc1 0 0x802",
	    "phys /dev/gpioc1 0 1", "set /dev/gpioc1 0 1",
	    "phys /dev/gpioc1 0 1", "sleep 150000", "close /dev/gpioc1");
	run("-f /dev/gpioc1 -p 0 status");
	CHECK_STR(r.out, "0\n");		/* inverted read-back, raw */
	run("-f /dev/gpioc1 -p 0 -I status");
	CHECK_STR(r.out, "1\n");
	run("-f /dev/gpioc1 -p 0 -H -I off");
	LOG("open /dev/gpioc1", "flags /dev/gpioc1 0 0x402",
	    "phys /dev/gpioc1 0 0", "set /dev/gpioc1 0 0",
	    "phys /dev/gpioc1 0 0", "close /dev/gpioc1");
	run("-f /dev/gpioc1 -p 0 -I status");
	CHECK_STR(r.out, "0\n");
	run("-f /dev/gpioc1 -p 0 -H -I cycle");
	LOG("open /dev/gpioc1", "flags /dev/gpioc1 0 0x402",
	    "phys /dev/gpioc1 0 0", "set /dev/gpioc1 0 0",
	    "phys /dev/gpioc1 0 0", "sleep 100000",
	    "flags /dev/gpioc1 0 0x802", "phys /dev/gpioc1 0 1",
	    "set /dev/gpioc1 0 1", "phys /dev/gpioc1 0 1", "sleep 150000",
	    "close /dev/gpioc1");
	run("-f /dev/gpioc1 -p 0 -I status");
	CHECK_STR(r.out, "1\n");
}

/* -r / -R: the RTS pin, on another controller than the power line. */
static void
testRts(void)
{

	runFresh("-f /dev/gpioc1 -p 0 -H -I -r 14 on");
	CHECK_EQ(r.status, 0);
	LOG("open /dev/gpioc1", "open /dev/gpioc0", "flags /dev/gpioc0 14 0x2",
	    "phys /dev/gpioc0 14 0", "set /dev/gpioc0 14 0",
	    "phys /dev/gpioc0 14 0", "close /dev/gpioc0",
	    "flags /dev/gpioc1 0 0x802", "phys /dev/gpioc1 0 1",
	    "set /dev/gpioc1 0 1", "phys /dev/gpioc1 0 1", "sleep 150000",
	    "close /dev/gpioc1");
	run("-f /dev/gpioc1 -p 0 -H -I -r 14 off");
	LOG("open /dev/gpioc1", "flags /dev/gpioc1 0 0x402",
	    "phys /dev/gpioc1 0 0", "set /dev/gpioc1 0 0",
	    "phys /dev/gpioc1 0 0", "open /dev/gpioc0", "input /dev/gpioc0 14",
	    "close /dev/gpioc0", "close /dev/gpioc1");
	runFresh("-f /dev/gpioc0 -p 42 -R /dev/gpioc2 -r 7 cycle");
	CHECK_EQ(r.status, 0);
	LOG("open /dev/gpioc0", "flags /dev/gpioc0 42 0x2",
	    "phys /dev/gpioc0 42 0", "set /dev/gpioc0 42 0",
	    "phys /dev/gpioc0 42 0", "sleep 100000", "open /dev/gpioc2",
	    "flags /dev/gpioc2 7 0x2", "phys /dev/gpioc2 7 0",
	    "set /dev/gpioc2 7 0", "phys /dev/gpioc2 7 0", "close /dev/gpioc2",
	    "flags /dev/gpioc0 42 0x2", "phys /dev/gpioc0 42 0",
	    "set /dev/gpioc0 42 1", "phys /dev/gpioc0 42 1", "sleep 150000",
	    "close /dev/gpioc0");
	/* status and an RTS pin: the RTS pin is not touched. */
	run("-f /dev/gpioc0 -p 42 -r 7 status");
	CHECK_EQ(stubLogCount("open"), 1);
}

/* Command line errors: usage, exit EX_USAGE, nothing opened. */
static void
testUsage(void)
{
	static const char *const bad[] = {
		"", "on", "-f /dev/gpioc0 on", "-p 42 on",
		"-f /dev/gpioc0 -p 42", "-f /dev/gpioc0 -p 42 on off",
		"-f /dev/gpioc0 -p 42 -z on", "-f /dev/gpioc0 -p 42 -R",
	};
	char *argv[8];
	size_t i;

	for (i = 0; i < sizeof(bad) / sizeof(bad[0]); i++) {
		run(bad[i]);
		CHECK_EQ(r.status, EX_USAGE);
		CHECK(strstr(r.err, "usage: rpibtpower") != NULL);
		CHECK_EQ(stubLogCount("open"), 0);
	}
	/* Unknown command: opens the device, closes it, usage. */
	run("-f /dev/gpioc0 -p 42 toggle");
	CHECK_EQ(r.status, EX_USAGE);
	LOG("open /dev/gpioc0", "close /dev/gpioc0");
	/* Pin numbers. */
	run("-f /dev/gpioc0 -p x on");
	failsWith(EX_USAGE, "-p: not a pin number: x");
	run("-f /dev/gpioc0 -p 4096 on");
	failsWith(EX_USAGE, "not a pin number: 4096");
	run("-f /dev/gpioc0 -p 42x on");
	failsWith(EX_USAGE, "not a pin number: 42x");
	run("-f /dev/gpioc0 -p -1 on");
	failsWith(EX_USAGE, "not a pin number: -1");
	run("-f /dev/gpioc0 -p 42 -r y on");
	failsWith(EX_USAGE, "-r: not a pin number: y");
	run("-f /dev/gpioc0 -p 4095 status");
	CHECK_EQ(r.status, 0);
	argv[0] = (char *)"prog";
	argv[1] = (char *)"-f";
	argv[2] = (char *)"/dev/gpioc0";
	argv[3] = (char *)"-p";
	argv[4] = (char *)"";
	argv[5] = (char *)"on";
	argv[6] = NULL;
	stubLogReset();
	CHECK(stubRun(rpibtpowerMain, 6, argv, &r) == 0);
	failsWith(EX_USAGE, "not a pin number");
}

/* runFail line: like run(), but keep the failure injection set up. */
static void
runFail(const char *line)
{

	stubLogReset();
	CHECK(stubRunLine(rpibtpowerMain, line, &r) == 0);
}

/* Failures of the GPIO calls: the stage is named, the exit is EX_*. */
static void
testErrors(void)
{

	gpioStubReset();
	gpioStub->failOpen = 1;
	runFail("-f /dev/gpioc0 -p 42 on");
	failsWith(EX_OSERR, "stage open: /dev/gpioc0");
	gpioStubReset();
	gpioStub->failOpen = 2;
	runFail("-f /dev/gpioc1 -p 0 -r 14 on");
	failsWith(EX_OSERR, "stage open: /dev/gpioc0");
	CHECK_EQ(stubLogCount("flags"), 0);
	gpioStubReset();
	gpioStub->failFlags = 1;
	runFail("-f /dev/gpioc0 -p 42 on");
	failsWith(EX_IOERR, "stage power high: pin 42 on /dev/gpioc0");
	gpioStubReset();
	gpioStub->failSet = 1;
	runFail("-f /dev/gpioc0 -p 42 off");
	failsWith(EX_IOERR, "stage power low: pin 42 on /dev/gpioc0");
	gpioStubReset();
	gpioStub->failFlags = 1;
	runFail("-f /dev/gpioc1 -p 0 -r 14 on");
	failsWith(EX_IOERR, "stage rts pin 14 on /dev/gpioc0");
	CHECK_EQ(stubLogCount("set"), 0);	/* power line never driven */
	gpioStubReset();
	gpioStub->failInput = 1;
	runFail("-f /dev/gpioc1 -p 0 -r 14 off");
	failsWith(EX_IOERR, "stage rts pin 14 on /dev/gpioc0");
	gpioStubReset();
	gpioStub->failGet = 1;
	runFail("-f /dev/gpioc0 -p 42 status");
	failsWith(EX_IOERR, "stage status: pin 42 on /dev/gpioc0");
	CHECK_STR(r.out, "");
}

int
main(void)
{

	stubInit();
	gpioStubInit();
	testSoc();
	testExpander();
	testRts();
	testUsage();
	testErrors();
	return (testDone("rpibtpower"));
}
