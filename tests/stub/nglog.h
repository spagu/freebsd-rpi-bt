/*
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 The freebsd-rpi-bt authors
 *
 * Expected log lines of the netgraph stand-ins, shared by link_test.c and
 * attach_test.c, and the log comparison helper.
 */

#ifndef NGLOG_H
#define NGLOG_H

#include <termios.h>

#include "../testlib.h"
#include "stubrun.h"

/* The seven messages of linkBuild for node ubt8, in order, with tcflush after the 5th. */
#define BUILD_MSG1	"mkpeer . type=h4 our=h4 peer=hook"
#define BUILD_MSG2	"name h4 ubt8"
#define BUILD_MSG3	"mkpeer h4 type=tty our=tty peer=hook"
#define BUILD_MSG4	"name ubt8:tty ubt8tty"
#define BUILD_MSG5	"hotchar ubt8tty: -1"
#define BUILD_MSG6	"set_tty ubt8tty: pid=self fd=uart"
#define BUILD_MSG7	"rmhook . h4"
#define TEARDOWN_TTY	"shutdown ubt8tty:"
#define TEARDOWN_H4	"shutdown ubt8:"

/* Compare the stub log with the given lines (NULL terminated). */
#define LOG(...)	logIs((const char *[]){ __VA_ARGS__, NULL }, __LINE__)

/* Compare the log with a NULL-terminated list of lines. */
static inline void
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

/* The tcflush line for the tty descriptor (TCIFLUSH differs per OS). */
static inline const char *
tcflushLine(void)
{
	static char buf[64];

	snprintf(buf, sizeof(buf), "tcflush uart queue=%d", (int)TCIFLUSH);
	return (buf);
}

/* testlib.h counters are per translation unit: each entry point adds its own here. */
extern int ngTotalAsserts, ngTotalFails;

/* Move this file's counters into the program totals. */
static inline void
ngReport(void)
{

	ngTotalAsserts += testAsserts;
	ngTotalFails += testFails;
	testAsserts = testFails = 0;
}

void testLink(void);
void testAttach(void);
void testAttachDaemon(void);

#endif /* NGLOG_H */
