/*
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 The freebsd-rpi-bt authors
 *
 * Daemon mode of rpibtattach: the worker forks, builds the graph, reports
 * to the waiting parent over a pipe, detaches and tears down on SIGTERM.
 * The stub sigwait raises the signal itself; the test process is a
 * subreaper so the detached worker is waited for before the log is read.
 */

#include <signal.h>
#include <sysexits.h>

#include "nglog.h"
#include "ngstub.h"

int rpibtattachMain(int argc, char **argv);

static struct runResult r;

/* Run in daemon mode and wait for the worker to finish. */
static void
run(const char *line)
{

	stubLogReset();
	CHECK(stubRunLine(rpibtattachMain, line, &r) == 0);
	stubReapAll();
}

/* The link stands: parent exits 0, the worker runs the whole sequence. */
static void
testDaemonUp(void)
{

	ngStubReset();
	run("-d /dev/cuau0 -p /p");
	CHECK_EQ(r.status, 0);
	LOG("pidfile_open /p 0600", "kldfind ng_tty found",
	    "kldfind ng_h4 found", "mksock", "uart_open /dev/cuau0 115200",
	    BUILD_MSG1, BUILD_MSG2, BUILD_MSG3, BUILD_MSG4, BUILD_MSG5,
	    tcflushLine(), BUILD_MSG6, BUILD_MSG7, "pidfile_write",
	    "sigwait TERM INT HUP", TEARDOWN_TTY, TEARDOWN_H4, "uart_close",
	    "pidfile_remove");
	ngStubReset();
	ngStub->sigNum = SIGINT;
	run("-d /dev/cuau0");
	CHECK_EQ(r.status, 0);
	CHECK_EQ(stubLogCount("shutdown"), 2);
}

/* Setup fails in the worker: stage on stderr, parent exits 69. */
static void
testDaemonFails(void)
{

	ngStubReset();
	ngStub->failMsg = 6;
	run("-d /dev/cuau0 -p /p");
	CHECK_EQ(r.status, EX_UNAVAILABLE);
	CHECK(strstr(r.err, "stage hand tty to ng_tty failed") != NULL);
	CHECK_EQ(stubLogCount("sigwait"), 0);
	CHECK_EQ(stubLogCount("pidfile_remove"), 1);
	CHECK_EQ(stubLogCount("uart_close"), 1);
	/* The worker vanishes before it reports: EX_SOFTWARE. */
	ngStubReset();
	ngStub->dieInPidfile = 1;
	run("-d /dev/cuau0 -p /p");
	CHECK_EQ(r.status, EX_SOFTWARE);
}

/* pipe(2) or fork(2) failing: exit EX_OSERR naming the call. */
static void
testDaemonSyscalls(void)
{

	ngStubReset();
	ngStub->failPipe = 1;
	run("-d /dev/cuau0");
	CHECK_EQ(r.status, EX_OSERR);
	CHECK(strstr(r.err, "pipe") != NULL);
	LOG(NULL);
	ngStubReset();
	ngStub->failFork = 1;
	run("-d /dev/cuau0");
	CHECK_EQ(r.status, EX_OSERR);
	CHECK(strstr(r.err, "fork") != NULL);
	LOG(NULL);
}

/* Entry point of the daemon tests. */
void
testAttachDaemon(void)
{

	testDaemonUp();
	testDaemonFails();
	testDaemonSyscalls();
	ngReport();
}
