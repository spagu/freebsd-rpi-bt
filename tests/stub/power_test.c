/*
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 The freebsd-rpi-bt authors
 *
 * tools/rpibtpower.c (main renamed to rpibtpowerMain) in a child process
 * against the libgpio stub: sequences, waits, pin model of the Pi 4
 * expander, the direction check of "status", every error path.  "Off" is
 * checked on the pin model: an output driven low (docs/hardware.md 3.2: on
 * the Pi 4 an input lets the radio power up).
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sysexits.h>
#include <unistd.h>

#include <dlfcn.h>
#include <errno.h>
#include <stdarg.h>
#include <sys/ioctl.h>

#include "../testlib.h"
#include "gpiostub.h"
#include "stubrun.h"

int rpibtpowerMain(int argc, char **argv);

/*
 * Stand-in for ioctl(2): the modem line requests of -t are logged (and
 * fail with STUB_IOCTL_FAIL set), everything else goes to the real call.
 */
int
ioctl(int fd, unsigned long req, ...)
{
	static int (*real)(int, unsigned long, ...);
	va_list ap;
	void *arg;

	if (req == TIOCMBIS || req == TIOCMBIC) {
		stubLog("rts %s", req == TIOCMBIS ? "assert" : "clear");
		if (getenv("STUB_IOCTL_FAIL") != NULL) {
			errno = EIO;
			return (-1);
		}
		return (0);
	}
	if (real == NULL)
		real = (int (*)(int, unsigned long, ...))
		    dlsym(RTLD_NEXT, "ioctl");
	va_start(ap, req);
	arg = va_arg(ap, void *);
	va_end(ap);
	return (real(fd, req, arg));
}

static struct runResult r;

static void runFail(const char *line);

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

/* The pin must be an output driven low: the only state that is "off". */
#define OFF(dev, pin)	isOff(dev, pin, __LINE__)

static void
isOff(const char *dev, int pin, int line)
{
	struct gpioPinModel *p = gpioStubPin(dev, pin);

	testAsserts++;
	if (p == NULL || !p->output || p->phys != 0) {
		printf("FAIL line %d: %s pin %d is not an output driven low\n",
		    line, dev, pin);
		testFails++;
	}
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
	OFF("/dev/gpioc0", 42);
	run("-f /dev/gpioc0 -p 42 status");
	CHECK_EQ(r.status, 0);
	CHECK_STR(r.out, "0\n");
	CHECK_STR(r.err, "");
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

/* -w: the wait after power on, 0 to 10000 ms; the default stays 150. */
static void
testSettle(void)
{
	static const char *const bad[] = { "-1", "x", "10001", "5ms",
	    "99999999999999999999" };
	char line[96];
	size_t i;

	runFresh("-f /dev/gpioc0 -p 42 -w 0 on");
	CHECK_EQ(r.status, 0);
	LOG("open /dev/gpioc0", "flags /dev/gpioc0 42 0x2",
	    "phys /dev/gpioc0 42 0", "set /dev/gpioc0 42 1",
	    "phys /dev/gpioc0 42 1", "sleep 0", "close /dev/gpioc0");
	run("-f /dev/gpioc0 -p 42 -w 2500 on");
	CHECK_EQ(stubLogCount("sleep 2500000"), 1);
	run("-f /dev/gpioc0 -p 42 -w 10000 on");
	CHECK_EQ(stubLogCount("sleep 10000000"), 1);
	/* cycle: the low time stays 100 ms, the settle wait follows -w. */
	run("-f /dev/gpioc0 -p 42 -w 40 cycle");
	CHECK_EQ(r.status, 0);
	CHECK_EQ(stubLogCount("sleep"), 2);
	CHECK_EQ(stubLogCount("sleep 100000"), 1);
	CHECK_EQ(stubLogCount("sleep 40000"), 1);
	/* With -L the wait is between the line and the late RTS. */
	run("-f /dev/gpioc1 -p 0 -H -I -L -r 31 -w 60 on");
	CHECK_EQ(r.status, 0);
	CHECK_EQ(stubLogCount("sleep 60000"), 1);
	/* off and status wait for nothing. */
	run("-f /dev/gpioc0 -p 42 -w 40 off");
	CHECK_EQ(stubLogCount("sleep"), 0);
	run("-f /dev/gpioc0 -p 42 -w 40 status");
	CHECK_EQ(stubLogCount("sleep"), 0);
	/* Without -w: unchanged. */
	run("-f /dev/gpioc0 -p 42 on");
	CHECK_EQ(stubLogCount("sleep 150000"), 1);
	for (i = 0; i < sizeof(bad) / sizeof(bad[0]); i++) {
		snprintf(line, sizeof(line), "-f /dev/gpioc0 -p 42 -w %s on",
		    bad[i]);
		run(line);
		failsWith(EX_USAGE, "bad wait");
		CHECK_EQ(stubLogCount("open"), 0);
	}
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
	CHECK_STR(r.out, "1\n");		/* expander recognised: inverted */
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

/*
 * status without -I: the controller is recognised by dev.gpio.N.%desc
 * (a stand-in sysctl whose answer for unit 1 is STUB_GPIO_DESC) and the
 * inversion follows; -I behaves as before.
 */
static void
testDetect(void)
{

	runFresh("-f /dev/gpioc1 -p 0 -H on");
	/* Another controller on unit 1: raw read-back; -I still inverts. */
	setenv("STUB_GPIO_DESC", "BCM2835 GPIO controller", 1);
	run("-f /dev/gpioc1 -p 0 status");
	CHECK_STR(r.out, "0\n");
	run("-f /dev/gpioc1 -p 0 -I status");
	CHECK_STR(r.out, "1\n");
	/* No answer from sysctl: raw, as before detection existed. */
	setenv("STUB_GPIO_DESC", "", 1);
	run("-f /dev/gpioc1 -p 0 status");
	CHECK_STR(r.out, "0\n");
	/* The firmware expander: inverted with and without -I, never twice. */
	setenv("STUB_GPIO_DESC", "Raspberry Pi Firmware GPIO controller", 1);
	run("-f /dev/gpioc1 -p 0 status");
	CHECK_STR(r.out, "1\n");
	run("-f /dev/gpioc1 -p 0 -I status");
	CHECK_STR(r.out, "1\n");
	/* The SoC controller is never the expander. */
	run("-f /dev/gpioc0 -p 42 status");
	CHECK_STR(r.out, "0\n");
}

/* Put a sysctl on PATH that answers dev.gpio.1.%desc from the environment. */
static void
installSysctl(void)
{
	static char dir[] = "/tmp/pwr.XXXXXX";
	char path[64];
	FILE *fp;

	CHECK(mkdtemp(dir) != NULL);
	snprintf(path, sizeof(path), "%s/sysctl", dir);
	fp = fopen(path, "w");
	CHECK(fp != NULL);
	if (fp == NULL)
		return;
	fputs("#!/bin/sh\n[ \"$2\" = 'dev.gpio.1.%desc' ] && "
	    "echo \"$STUB_GPIO_DESC\"\nexit 0\n", fp);
	fclose(fp);
	chmod(path, 0755);
	setenv("PATH", dir, 1);
	setenv("STUB_GPIO_DESC", "Raspberry Pi Firmware GPIO controller", 1);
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
	OFF("/dev/gpioc1", 0);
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

/*
 * -L: RTS high while the power line rises and through the wait, then low
 * (the Pi 4's radio, docs/testing.md 2m).  off releases it as without -L.
 */
static void
testLateRts(void)
{

	runFresh("-f /dev/gpioc1 -p 0 -H -I -L -r 31 on");
	CHECK_EQ(r.status, 0);
	LOG("open /dev/gpioc1", "open /dev/gpioc0", "flags /dev/gpioc0 31 0x2",
	    "phys /dev/gpioc0 31 0", "set /dev/gpioc0 31 1",
	    "phys /dev/gpioc0 31 1", "close /dev/gpioc0",
	    "flags /dev/gpioc1 0 0x802", "phys /dev/gpioc1 0 1",
	    "set /dev/gpioc1 0 1", "phys /dev/gpioc1 0 1", "sleep 150000",
	    "open /dev/gpioc0", "flags /dev/gpioc0 31 0x2",
	    "phys /dev/gpioc0 31 1", "set /dev/gpioc0 31 0",
	    "phys /dev/gpioc0 31 0", "close /dev/gpioc0", "close /dev/gpioc1");
	CHECK(gpioStubPin("/dev/gpioc0", 31)->output == 1);
	CHECK_EQ(gpioStubPin("/dev/gpioc0", 31)->phys, 0);
	run("-f /dev/gpioc1 -p 0 -H -I -L -r 31 cycle");
	CHECK_EQ(r.status, 0);
	LOG("open /dev/gpioc1", "flags /dev/gpioc1 0 0x402",
	    "phys /dev/gpioc1 0 0", "set /dev/gpioc1 0 0",
	    "phys /dev/gpioc1 0 0", "sleep 100000", "open /dev/gpioc0",
	    "flags /dev/gpioc0 31 0x2", "phys /dev/gpioc0 31 0",
	    "set /dev/gpioc0 31 1", "phys /dev/gpioc0 31 1",
	    "close /dev/gpioc0", "flags /dev/gpioc1 0 0x802",
	    "phys /dev/gpioc1 0 1", "set /dev/gpioc1 0 1",
	    "phys /dev/gpioc1 0 1", "sleep 150000", "open /dev/gpioc0",
	    "flags /dev/gpioc0 31 0x2", "phys /dev/gpioc0 31 1",
	    "set /dev/gpioc0 31 0", "phys /dev/gpioc0 31 0",
	    "close /dev/gpioc0", "close /dev/gpioc1");
	run("-f /dev/gpioc1 -p 0 -H -I -L -r 31 off");
	CHECK_EQ(r.status, 0);
	OFF("/dev/gpioc1", 0);
	CHECK(gpioStubPin("/dev/gpioc0", 31)->output == 0);
	/* The late assert fails: the stage is named, the radio stays on. */
	gpioStubReset();
	gpioStub->failFlags = 3;
	stubLogReset();
	CHECK(stubRunLine(rpibtpowerMain, "-f /dev/gpioc1 -p 0 -H -I -L -r 31 on",
	    &r) == 0);
	failsWith(EX_IOERR, "stage rts pin 31 on /dev/gpioc0");
	CHECK_EQ(stubLogCount("sleep"), 1);
}

/*
 * -t: RTS through the tty's modem lines (the Pi 5).  Held clears it,
 * asserted sets it, released and status do not touch it; -r and -t exclude
 * each other; a tty that does not open or an ioctl that fails names the
 * stage.  /dev/null stands in for the tty: only the requests are logged.
 */
static void
testRtsTty(void)
{

	runFresh("-f /dev/gpioc0 -p 29 -t /dev/null on");
	CHECK_EQ(r.status, 0);
	LOG("open /dev/gpioc0", "rts assert", "flags /dev/gpioc0 29 0x2",
	    "phys /dev/gpioc0 29 0", "set /dev/gpioc0 29 1",
	    "phys /dev/gpioc0 29 1", "sleep 150000", "close /dev/gpioc0");
	runFresh("-f /dev/gpioc0 -p 29 -t /dev/null -L -w 40 cycle");
	CHECK_EQ(r.status, 0);
	LOG("open /dev/gpioc0", "flags /dev/gpioc0 29 0x2",
	    "phys /dev/gpioc0 29 0", "set /dev/gpioc0 29 0",
	    "phys /dev/gpioc0 29 0", "sleep 100000", "rts clear",
	    "flags /dev/gpioc0 29 0x2", "phys /dev/gpioc0 29 0",
	    "set /dev/gpioc0 29 1", "phys /dev/gpioc0 29 1", "sleep 40000",
	    "rts assert", "sleep 500000", "close /dev/gpioc0");
	run("-f /dev/gpioc0 -p 29 -t /dev/null off");
	CHECK_EQ(r.status, 0);
	CHECK_EQ(stubLogCount("rts"), 0);
	OFF("/dev/gpioc0", 29);
	run("-f /dev/gpioc0 -p 29 -t /dev/null status");
	CHECK_EQ(stubLogCount("rts"), 0);
	run("-f /dev/gpioc0 -p 29 -t /dev/null -r 7 on");
	CHECK_EQ(r.status, EX_USAGE);
	runFail("-f /dev/gpioc0 -p 29 -t /nonexistent/tty on");
	failsWith(EX_IOERR, "stage rts line: open /nonexistent/tty");
	CHECK_EQ(stubLogCount("set"), 0);	/* power line never driven */
	setenv("STUB_IOCTL_FAIL", "1", 1);
	runFail("-f /dev/gpioc0 -p 29 -t /dev/null on");
	failsWith(EX_IOERR, "stage rts line on /dev/null");
	unsetenv("STUB_IOCTL_FAIL");
}

/*
 * Pi 4 after boot: pin 0 is an input.  status prints the level, warns
 * that the radio's state is undefined and exits 1; off makes the pin an
 * output driven low; a pin turned back into an input warns again.
 */
static void
testDirection(void)
{
	struct gpioPinModel *p;

	runFresh("-f /dev/gpioc1 -p 0 -I status");
	CHECK_EQ(r.status, 1);
	CHECK_STR(r.out, "0\n");
	CHECK(strstr(r.err, "pin 0 on /dev/gpioc1 is not an output: radio "
	    "state undefined") != NULL);
	CHECK_EQ(stubLogCount("flags"), 0);	/* status drives nothing */
	CHECK_EQ(stubLogCount("input"), 0);
	CHECK(gpioStubPin("/dev/gpioc1", 0)->output == 0);
	run("-f /dev/gpioc1 -p 0 -H -I off");
	CHECK_EQ(r.status, 0);
	OFF("/dev/gpioc1", 0);
	run("-f /dev/gpioc1 -p 0 -H -I status");
	CHECK_EQ(r.status, 0);
	CHECK_STR(r.out, "0\n");
	CHECK_STR(r.err, "");
	/* gpioctl -c 0 IN by hand: the radio powers up, status says so. */
	p = gpioStubPin("/dev/gpioc1", 0);
	p->output = 0;
	run("-f /dev/gpioc1 -p 0 -H -I status");
	CHECK_EQ(r.status, 1);
	CHECK(strstr(r.err, "not an output") != NULL);
	/* No command of rpibtpower leaves the power pin an input. */
	run("-f /dev/gpioc1 -p 0 -H -I -r 14 cycle");
	run("-f /dev/gpioc1 -p 0 -H -I -r 14 on");
	run("-f /dev/gpioc1 -p 0 -H -I -r 14 off");
	OFF("/dev/gpioc1", 0);
	CHECK(gpioStubPin("/dev/gpioc0", 14)->output == 0);	/* RTS let go */
	CHECK(gpioStubPin("/dev/gpioc1", 7) == NULL);
}

/* Command line errors: usage, exit EX_USAGE, nothing opened. */
static void
testUsage(void)
{
	static const char *const bad[] = {
		"", "on", "-f /dev/gpioc0 on", "-p 42 on",
		"-f /dev/gpioc0 -p 42", "-f /dev/gpioc0 -p 42 on off",
		"-f /dev/gpioc0 -p 42 -z on", "-f /dev/gpioc0 -p 42 -R",
		"-f /dev/gpioc0 -p 42 -L on",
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
	CHECK_EQ(r.status, 1);		/* fresh pin: an input */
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
	gpioStubReset();
	gpioStub->failConfig = 1;
	runFail("-f /dev/gpioc1 -p 0 -I status");
	failsWith(EX_IOERR, "stage status: pin 0 on /dev/gpioc1");
	CHECK_STR(r.out, "");
	CHECK_EQ(stubLogCount("get"), 0);
}

int
main(void)
{

	stubInit();
	gpioStubInit();
	installSysctl();
	testSoc();
	testExpander();
	testSettle();
	testDetect();
	testRts();
	testLateRts();
	testRtsTty();
	testDirection();
	testUsage();
	testErrors();
	return (testDone("rpibtpower"));
}
