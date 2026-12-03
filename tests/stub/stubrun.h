/*
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 The freebsd-rpi-bt authors
 *
 * Helpers of the stub-based tests: a call log in shared memory (so that it
 * survives a forked child that exits through exit()), and a runner that
 * calls a renamed main() in a child process and captures its exit status,
 * stdout and stderr.
 */

#ifndef STUBRUN_H
#define STUBRUN_H

#include <stddef.h>

#define STUB_LOG_SIZE	16384
#define STUB_OUT_SIZE	4096

/* Outcome of one child run. */
struct runResult {
	int	status;			/* exit status, or 128 + signal */
	char	out[STUB_OUT_SIZE];	/* captured stdout */
	char	err[STUB_OUT_SIZE];	/* captured stderr */
};

/* Allocate the shared log (once, before any fork). */
void stubInit(void);
/* Wait until all children, also orphaned daemons, are gone. */
void stubReapAll(void);
/* Allocate len bytes of zeroed shared memory (state that children change). */
void *stubShared(size_t len);
/* Empty the log. */
void stubLogReset(void);
/* Append one formatted line to the log. */
void stubLog(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
/* The whole log, one line per entry. */
const char *stubLogText(void);
/* Number of log lines that start with prefix. */
int stubLogCount(const char *prefix);
/* Run fn(argc, argv) in a child; the result in r.  0 or -1. */
int stubRun(int (*fn)(int, char **), int argc, char **argv,
    struct runResult *r);
/* Split a command line on blanks (in place) and run it as above. */
int stubRunLine(int (*fn)(int, char **), const char *line,
    struct runResult *r);

#endif /* STUBRUN_H */
