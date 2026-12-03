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

/* Host tests of lib/btuartutil.c: clock, speeds, trace, texts, sleep. */

#include <fcntl.h>
#include <signal.h>
#include <sys/time.h>

#include "btuartint.h"
#include "testrig.h"

static volatile int alarms;

/* SIGALRM handler: only counts. */
static void
onAlarm(int sig)
{
	(void)sig;
	alarms++;
}

/* The clock never goes back and moves with real time. */
static void
testClock(void)
{
	uint64_t a, b;

	a = btNowMs();
	btSleepMs(40);
	b = btNowMs();
	CHECK(b >= a + 39);
	CHECK(b < a + 400);
}

/* Sleeping restarts after a signal and sleeps the whole time. */
static void
testSleep(void)
{
	struct sigaction sa;
	struct itimerval it;
	uint64_t t0;

	memset(&sa, 0, sizeof(sa));
	sa.sa_handler = onAlarm;		/* no SA_RESTART: nanosleep gets EINTR */
	sigaction(SIGALRM, &sa, NULL);
	memset(&it, 0, sizeof(it));
	it.it_value.tv_usec = 20000;
	it.it_interval.tv_usec = 20000;
	t0 = rigNow();
	setitimer(ITIMER_REAL, &it, NULL);
	btSleepMs(150);
	memset(&it, 0, sizeof(it));
	setitimer(ITIMER_REAL, &it, NULL);
	CHECK(rigNow() - t0 >= 149);
	CHECK(alarms >= 2);
	t0 = rigNow();
	btSleepMs(0);
	CHECK(rigNow() - t0 < 50);
}

/* Speed constants of the speeds the radios use; unknown speeds give 0. */
static void
testSpeeds(void)
{
	static const uint32_t speeds[] = { 9600, 19200, 38400, 57600, 115200,
	    230400, 460800, 921600, 1000000, 2000000, 3000000 };
	size_t i, j;

	for (i = 0; i < sizeof(speeds) / sizeof(speeds[0]); i++) {
		CHECK(btSpeedConst(speeds[i]) != 0);
		for (j = 0; j < i; j++)
			CHECK(btSpeedConst(speeds[i]) != btSpeedConst(speeds[j]));
	}
#ifndef __FreeBSD__
	CHECK(btSpeedConst(115200) == B115200);
	CHECK(btSpeedConst(3000000) == B3000000);
	CHECK(btSpeedConst(0) == 0);
	CHECK(btSpeedConst(12345) == 0);
	CHECK(btSpeedConst(4000000) == 0);
#endif
}

/* Error texts: one distinct line each. */
static void
testTexts(void)
{
	static const int errs[] = { BT_OK, BT_ERR_IO, BT_ERR_TIMEOUT,
	    BT_ERR_STATUS, BT_ERR_PROTO, BT_ERR_ARG, 42 };
	size_t i, j;

	CHECK_STR(btErrText(BT_OK), "ok");
	CHECK_STR(btErrText(42), "unknown error");
	CHECK(strstr(btErrText(BT_ERR_TIMEOUT), "timeout") != NULL);
	for (i = 0; i < sizeof(errs) / sizeof(errs[0]); i++)
		for (j = 0; j < i; j++)
			CHECK(strcmp(btErrText(errs[i]), btErrText(errs[j])) != 0);
}

/* Read back what was written to stderr into out (NUL terminated). */
static void
slurp(const char *path, char *out, size_t size)
{
	FILE *fp = fopen(path, "r");
	size_t n = 0;

	if (fp != NULL) {
		n = fread(out, 1, size - 1, fp);
		fclose(fp);
	}
	out[n] = '\0';
}

/* The hex trace: off prints nothing, on prints both directions. */
static void
testTrace(void)
{
	static const uint8_t pkt[] = { 0x01, 0x03, 0x0c, 0x00 };
	char tmpl[] = "/tmp/btt-trace.XXXXXX";
	char text[512];
	struct btUart u;
	struct rig g;
	int fd, saved;

	fd = mkstemp(tmpl);
	CHECK(fd >= 0);
	saved = dup(2);
	dup2(fd, 2);
	memset(&u, 0, sizeof(u));
	btTraceHex(&u, '>', pkt, sizeof(pkt));		/* off: nothing */
	rigUp(&g, 1);
	CHECK_EQ(btUartCommand(&g.u, BT_HCI_RESET, NULL, 0, NULL, 0, NULL,
	    1000), BT_OK);			/* trace still off */
	fflush(stderr);
	slurp(tmpl, text, sizeof(text));
	CHECK_STR(text, "");
	u.trace = 1;
	btTraceHex(&u, '<', pkt, sizeof(pkt));
	g.u.trace = 1;
	CHECK_EQ(btUartCommand(&g.u, BT_HCI_RESET, NULL, 0, NULL, 0, NULL,
	    1000), BT_OK);
	fflush(stderr);
	dup2(saved, 2);
	close(saved);
	close(fd);
	slurp(tmpl, text, sizeof(text));
	CHECK_STR(text, "< 01 03 0c 00\n> 01 03 0c 00\n< 04 0e 04 01 03 0c 00\n");
	unlink(tmpl);
	rigDown(&g);
}

int
main(void)
{
	testClock();
	testSleep();
	testSpeeds();
	testTexts();
	testTrace();
	return (testDone("test_btuartutil"));
}
