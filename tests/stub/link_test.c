/*
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 The freebsd-rpi-bt authors
 *
 * tools/rpibtlink.c against the netgraph stand-ins: module loading, the
 * exact message sequence of the graph, the teardown order, and what each
 * failing step leaves behind.
 */

#include <errno.h>
#include <fcntl.h>
#include <unistd.h>

#include "nglog.h"
#include "ngstub.h"
#include "../../tools/rpibtlink.h"

static const char *const stageOf[] = { "make h4 node", "name h4 node",
    "make tty node", "name tty node", "set hot character",
    "hand tty to ng_tty", "release hci hook" };

/* Fresh stub, a link opened over it, the tty descriptor known to the stub. */
static int
openLink(struct rpiLink *l)
{
	int fd = open("/dev/null", O_RDWR);

	ngStubReset();
	stubLogReset();
	ngStub->uartFd = fd;
	linkInit(l, "ubt8");
	CHECK_EQ(linkOpen(l), 0);
	stubLogReset();
	return (fd);
}

/* linkInit and linkOpen. */
static void
testOpen(void)
{
	struct rpiLink l;

	memset(&l, 0xa5, sizeof(l));
	linkInit(&l, "ubt8");
	CHECK_STR(l.node, "ubt8");
	CHECK_STR(l.ttyNode, "ubt8tty");
	CHECK_STR(l.stage, "");
	CHECK_EQ(l.cs, -1);
	CHECK(!l.h4Made && !l.h4Named && !l.ttyMade && !l.ttyNamed);

	ngStubReset();
	stubLogReset();
	CHECK_EQ(linkOpen(&l), 0);
	CHECK(l.cs >= 0);
	CHECK_STR(l.stage, "netgraph socket");
	LOG("kldfind ng_tty found", "kldfind ng_h4 found", "mksock");
	close(l.cs);

	ngStubReset();
	stubLogReset();
	ngStub->loadedTty = ngStub->loadedH4 = 0;
	linkInit(&l, "ubt8");
	CHECK_EQ(linkOpen(&l), 0);
	LOG("kldfind ng_tty missing", "kldload ng_tty", "kldfind ng_h4 missing",
	    "kldload ng_h4", "mksock");
	close(l.cs);

	/* A module loaded by someone else meanwhile (EEXIST) counts. */
	ngStubReset();
	ngStub->loadedTty = ngStub->loadedH4 = 0;
	ngStub->kldloadErrno = EEXIST;
	linkInit(&l, "ubt8");
	CHECK_EQ(linkOpen(&l), 0);
	close(l.cs);

	ngStubReset();
	ngStub->loadedTty = ngStub->loadedH4 = 0;
	ngStub->kldloadErrno = ENOENT;
	ngStub->kldloadOnly = 1;
	linkInit(&l, "ubt8");
	CHECK_EQ(linkOpen(&l), ENOENT);
	CHECK_STR(l.stage, "load ng_tty");
	ngStub->kldloadOnly = 2;
	linkInit(&l, "ubt8");
	ngStub->loadedTty = 1;
	CHECK_EQ(linkOpen(&l), ENOENT);
	CHECK_STR(l.stage, "load ng_h4");

	ngStubReset();
	ngStub->failMksock = 1;
	linkInit(&l, "ubt8");
	CHECK_EQ(linkOpen(&l), EPERM);
	CHECK_STR(l.stage, "netgraph socket");
	CHECK_EQ(l.cs, -1);
}

/* The whole build, then the teardown. */
static void
testBuild(void)
{
	struct rpiLink l;
	int fd = openLink(&l);

	CHECK_EQ(linkBuild(&l, fd), 0);
	LOG(BUILD_MSG1, BUILD_MSG2, BUILD_MSG3, BUILD_MSG4, BUILD_MSG5,
	    tcflushLine(), BUILD_MSG6, BUILD_MSG7);
	CHECK(l.h4Made && l.h4Named && l.ttyMade && l.ttyNamed);
	stubLogReset();
	linkTeardown(&l);
	LOG(TEARDOWN_TTY, TEARDOWN_H4);
	CHECK_EQ(l.cs, -1);
	stubLogReset();
	linkTeardown(&l);			/* twice is harmless */
	LOG(NULL);
	close(fd);
}

/* Each step failing: its stage, and exactly what is undone. */
static void
testBuildFailures(void)
{
	static const char *const undo[7][3] = {
		{ NULL },
		{ "shutdown h4", NULL },
		{ TEARDOWN_H4, NULL },
		{ "shutdown ubt8:tty", TEARDOWN_H4, NULL },
		{ TEARDOWN_TTY, TEARDOWN_H4, NULL },
		{ TEARDOWN_TTY, TEARDOWN_H4, NULL },
		{ TEARDOWN_TTY, TEARDOWN_H4, NULL },
	};
	const char *const built[] = { BUILD_MSG1, BUILD_MSG2, BUILD_MSG3,
	    BUILD_MSG4, BUILD_MSG5, BUILD_MSG6, BUILD_MSG7 };
	struct rpiLink l;
	char want[STUB_LOG_SIZE];
	int n, i, fd;

	for (n = 1; n <= 7; n++) {
		fd = openLink(&l);
		ngStub->failMsg = n;
		CHECK_EQ(linkBuild(&l, fd), EPERM);
		CHECK_STR(l.stage, stageOf[n - 1]);
		linkTeardown(&l);
		want[0] = '\0';
		for (i = 0; i < n; i++) {
			strcat(want, built[i]);
			strcat(want, "\n");
			if (i == 4 && n >= 6) {
				strcat(want, tcflushLine());
				strcat(want, "\n");
			}
		}
		for (i = 0; undo[n - 1][i] != NULL; i++) {
			strcat(want, undo[n - 1][i]);
			strcat(want, "\n");
		}
		testAsserts++;
		if (strcmp(want, stubLogText()) != 0) {
			printf("FAIL step %d log\n--- want\n%s--- got\n%s", n,
			    want, stubLogText());
			testFails++;
		}
		close(fd);
	}
	/* Errors during teardown are ignored. */
	fd = openLink(&l);
	CHECK_EQ(linkBuild(&l, fd), 0);
	ngStub->failMsgFrom = 1;
	linkTeardown(&l);
	CHECK_EQ(l.cs, -1);
	CHECK_EQ(stubLogCount("shutdown"), 2);	/* attempted, errors ignored */
	close(fd);
}

/* Teardown before the control socket exists does nothing. */
static void
testTeardownEarly(void)
{
	struct rpiLink l;

	ngStubReset();
	stubLogReset();
	linkInit(&l, "ubt8");
	l.h4Made = 1;
	linkTeardown(&l);
	LOG(NULL);
}

/* Entry point of the link tests. */
void
testLink(void)
{

	testOpen();
	testBuild();
	testBuildFailures();
	testTeardownEarly();
	ngReport();
}
