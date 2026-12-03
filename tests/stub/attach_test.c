/*
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 The freebsd-rpi-bt authors
 *
 * tools/rpibtattach.c (main renamed to rpibtattachMain) in child
 * processes against the netgraph stand-ins: the full sequence in the
 * foreground, signals, usage errors, every failing stage with its
 * teardown, then the daemon mode (fork, status pipe, SIGTERM).
 */

#include <errno.h>
#include <signal.h>
#include <sysexits.h>

#include "nglog.h"
#include "ngstub.h"

int rpibtattachMain(int argc, char **argv);

static struct runResult r;
static const char *const stageOf[] = { "make h4 node", "name h4 node",
    "make tty node", "name tty node", "set hot character",
    "hand tty to ng_tty", "release hci hook" };

/* run line: fresh log, the stub as configured, one child run. */
static void
run(const char *line)
{

	stubLogReset();
	CHECK(stubRunLine(rpibtattachMain, line, &r) == 0);
	stubReapAll();
}

/* Fresh stub state, then run. */
static void
runFresh(const char *line)
{

	ngStubReset();
	run(line);
}

/* stderr of the last run contains text. */
static void
errHas(const char *text)
{

	CHECK(strstr(r.err, text) != NULL);
	if (strstr(r.err, text) == NULL)
		printf("  stderr: %s\n", r.err);
}

/* Successful foreground run, with the pid file. */
static void
testForeground(void)
{

	runFresh("-F -d /dev/cuau0 -p /var/run/x.pid");
	CHECK_EQ(r.status, 0);
	LOG("pidfile_open /var/run/x.pid 0600", "kldfind ng_tty found",
	    "kldfind ng_h4 found", "mksock", "uart_open /dev/cuau0 115200",
	    BUILD_MSG1, BUILD_MSG2, BUILD_MSG3, BUILD_MSG4, BUILD_MSG5,
	    tcflushLine(), BUILD_MSG6, BUILD_MSG7, "pidfile_write",
	    "sigwait TERM INT HUP", TEARDOWN_TTY, TEARDOWN_H4, "uart_close",
	    "pidfile_remove");
	/* No pid file, other speed, EINTR from sigwait, SIGINT, SIGHUP. */
	ngStubReset();
	ngStub->sigNum = SIGINT;
	ngStub->sigEintr = 1;
	run("-F -d /dev/cuau1 -s 921600");
	CHECK_EQ(r.status, 0);
	LOG("kldfind ng_tty found", "kldfind ng_h4 found", "mksock",
	    "uart_open /dev/cuau1 921600", BUILD_MSG1, BUILD_MSG2, BUILD_MSG3,
	    BUILD_MSG4, BUILD_MSG5, tcflushLine(), BUILD_MSG6, BUILD_MSG7,
	    "sigwait TERM INT HUP", "sigwait TERM INT HUP", TEARDOWN_TTY,
	    TEARDOWN_H4, "uart_close");
	ngStubReset();
	ngStub->sigNum = SIGHUP;
	run("-F -d /dev/cuau0");
	CHECK_EQ(r.status, 0);
	CHECK_EQ(stubLogCount("shutdown"), 2);
}

/* A node name other than the default reaches the messages. */
static void
testNodeName(void)
{

	runFresh("-F -d /dev/cuau0 -n hci0");
	CHECK_EQ(r.status, 0);
	CHECK(strstr(stubLogText(), "name h4 hci0\n") != NULL);
	CHECK(strstr(stubLogText(), "name hci0:tty hci0tty\n") != NULL);
	CHECK(strstr(stubLogText(), "shutdown hci0tty:\n") != NULL);
	/* 28 characters is the longest name that leaves room for "tty". */
	runFresh("-F -d /dev/cuau0 -n xxxxxxxxxxxxxxxxxxxxxxxxxxxx");
	CHECK_EQ(r.status, 0);
}

/* Command line errors: usage, nothing touched. */
static void
testUsage(void)
{
	static const char *const bad[] = {
		"", "-F", "-d /dev/cuau0 extra", "-d /dev/cuau0 -s 0",
		"-d /dev/cuau0 -s abc", "-d /dev/cuau0 -s 4000001",
		"-d /dev/cuau0 -s 12x", "-d /dev/cuau0 -n a.b",
		"-d /dev/cuau0 -n a:b", "-d /dev/cuau0 -n .",
		"-d /dev/cuau0 -n xxxxxxxxxxxxxxxxxxxxxxxxxxxxx",
		"-d /dev/cuau0 -z", "-d",
	};
	char *argv[8] = { (char *)"prog", (char *)"-d", (char *)"/dev/cuau0",
	    (char *)"-n", (char *)"", NULL };
	size_t i;

	for (i = 0; i < sizeof(bad) / sizeof(bad[0]); i++) {
		runFresh(bad[i]);
		CHECK_EQ(r.status, EX_USAGE);
		errHas("usage: rpibtattach");
		LOG(NULL);
	}
	ngStubReset();
	stubLogReset();
	CHECK(stubRun(rpibtattachMain, 5, argv, &r) == 0);
	CHECK_EQ(r.status, EX_USAGE);
	argv[3] = (char *)"-s";
	CHECK(stubRun(rpibtattachMain, 5, argv, &r) == 0);
	CHECK_EQ(r.status, EX_USAGE);
}

/* Failures before the graph: pid file, modules, socket, tty. */
static void
testEarlyFailures(void)
{

	ngStubReset();
	ngStub->pidfileMode = 1;
	run("-F -d /dev/cuau0 -p /p");
	CHECK_EQ(r.status, EX_UNAVAILABLE);
	errHas("already running as pid 4242");
	errHas("stage pid file failed: File exists");
	LOG("pidfile_open /p 0600");
	ngStubReset();
	ngStub->pidfileMode = 2;
	run("-F -d /dev/cuau0 -p /p");
	CHECK_EQ(r.status, EX_UNAVAILABLE);
	errHas("stage pid file failed: Permission denied");
	CHECK(strstr(r.err, "already running") == NULL);
	ngStubReset();
	ngStub->loadedTty = 0;
	ngStub->kldloadErrno = ENOENT;
	run("-F -d /dev/cuau0 -p /p");
	CHECK_EQ(r.status, EX_UNAVAILABLE);
	errHas("stage load ng_tty failed: No such file or directory");
	LOG("pidfile_open /p 0600", "kldfind ng_tty missing", "kldload ng_tty",
	    "pidfile_remove");
	ngStubReset();
	ngStub->loadedH4 = 0;
	ngStub->kldloadErrno = ENOENT;
	ngStub->kldloadOnly = 2;
	run("-F -d /dev/cuau0");
	errHas("stage load ng_h4 failed");
	ngStubReset();
	ngStub->failMksock = 1;
	run("-F -d /dev/cuau0");
	errHas("stage netgraph socket failed: Operation not permitted");
	ngStubReset();
	ngStub->failUartOpen = 1;
	run("-F -d /dev/cuau0 -p /p");
	CHECK_EQ(r.status, EX_UNAVAILABLE);
	errHas("stage open tty failed: No such device or address");
	LOG("pidfile_open /p 0600", "kldfind ng_tty found",
	    "kldfind ng_h4 found", "mksock", "uart_open /dev/cuau0 115200",
	    "pidfile_remove");
}

/* Each graph message failing, with the full teardown after it. */
static void
testGraphFailures(void)
{
	static const char *const undo[7] = {
		"", "shutdown h4\n", TEARDOWN_H4 "\n",
		"shutdown ubt8:tty\n" TEARDOWN_H4 "\n",
		TEARDOWN_TTY "\n" TEARDOWN_H4 "\n",
		TEARDOWN_TTY "\n" TEARDOWN_H4 "\n",
		TEARDOWN_TTY "\n" TEARDOWN_H4 "\n",
	};
	char msg[128], tail[160];
	int n;

	for (n = 1; n <= 7; n++) {
		ngStubReset();
		ngStub->failMsg = n;
		run("-F -d /dev/cuau0 -p /p");
		CHECK_EQ(r.status, EX_UNAVAILABLE);
		snprintf(msg, sizeof(msg), "stage %s failed: Operation not "
		    "permitted", stageOf[n - 1]);
		errHas(msg);
		snprintf(tail, sizeof(tail), "%suart_close\npidfile_remove\n",
		    undo[n - 1]);
		testAsserts++;
		if (strstr(stubLogText(), tail) == NULL ||
		    strlen(strstr(stubLogText(), tail)) != strlen(tail)) {
			printf("FAIL step %d: log must end with\n%s--- got\n%s",
			    n, tail, stubLogText());
			testFails++;
		}
		CHECK_EQ(stubLogCount("sigwait"), 0);
	}
	ngStubReset();
	ngStub->failPidWrite = 1;
	ngStub->failMsgFrom = 8;		/* teardown errors are ignored */
	run("-F -d /dev/cuau0 -p /p");
	CHECK_EQ(r.status, EX_UNAVAILABLE);
	errHas("stage write pid file failed: Input/output error");
	CHECK_EQ(stubLogCount("shutdown"), 2);
	CHECK_EQ(stubLogCount("pidfile_remove"), 1);
	CHECK_EQ(stubLogCount("uart_close"), 1);
}

/* Entry point of the foreground tests. */
void
testAttach(void)
{

	testForeground();
	testNodeName();
	testUsage();
	testEarlyFailures();
	testGraphFailures();
	ngReport();
}
