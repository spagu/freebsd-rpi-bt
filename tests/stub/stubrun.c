/*
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 The freebsd-rpi-bt authors
 *
 * Shared log and child runner, see stubrun.h.
 */

#define _GNU_SOURCE
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#ifdef __FreeBSD__
#include <sys/types.h>
#include <sys/procctl.h>
#else
#include <sys/prctl.h>
#endif
#include <sys/wait.h>
#include <unistd.h>

#include "stubrun.h"

static char *logBuf;

/* Allocate len bytes of zeroed memory shared with future children. */
void *
stubShared(size_t len)
{
	void *p;

	p = mmap(NULL, len, PROT_READ | PROT_WRITE,
	    MAP_SHARED | MAP_ANONYMOUS, -1, 0);
	if (p == MAP_FAILED) {
		perror("mmap");
		exit(2);
	}
	return (p);
}

/* Allocate the shared log. */
void
stubInit(void)
{

	if (logBuf == NULL)
		logBuf = stubShared(STUB_LOG_SIZE);
	/* Orphaned daemons of a test come back to us: stubReapAll. */
#ifdef __FreeBSD__
	procctl(P_PID, getpid(), PROC_REAP_ACQUIRE, NULL);
#else
	prctl(PR_SET_CHILD_SUBREAPER, 1);
#endif
}

/* Wait for every child, also the detached ones that exited since. */
void
stubReapAll(void)
{

	while (wait(NULL) > 0)
		;
}

/* Empty the log. */
void
stubLogReset(void)
{

	logBuf[0] = '\0';
}

/* Append one line; a full log is a test bug and stops the run. */
void
stubLog(const char *fmt, ...)
{
	va_list ap;
	size_t used = strlen(logBuf);
	int n;

	va_start(ap, fmt);
	n = vsnprintf(logBuf + used, STUB_LOG_SIZE - used - 1, fmt, ap);
	va_end(ap);
	if (n < 0 || used + (size_t)n + 2 >= STUB_LOG_SIZE) {
		fprintf(stderr, "stub log full\n");
		abort();
	}
	strcat(logBuf, "\n");
}

/* The whole log. */
const char *
stubLogText(void)
{

	return (logBuf);
}

/* Number of lines starting with prefix. */
int
stubLogCount(const char *prefix)
{
	const char *p = logBuf;
	size_t n = strlen(prefix);
	int count = 0;

	while (*p != '\0') {
		if (strncmp(p, prefix, n) == 0)
			count++;
		p = strchr(p, '\n');
		if (p == NULL)
			break;
		p++;
	}
	return (count);
}

/* Read a whole stream (rewound) into buf, NUL terminated. */
static void
slurp(FILE *f, char *buf, size_t size)
{
	size_t n;

	rewind(f);
	n = fread(buf, 1, size - 1, f);
	buf[n] = '\0';
}

/* Run fn in a child with stdout and stderr redirected to temp files. */
int
stubRun(int (*fn)(int, char **), int argc, char **argv, struct runResult *r)
{
	FILE *fo = tmpfile(), *fe = tmpfile();
	pid_t pid;
	int st;

	if (fo == NULL || fe == NULL)
		return (-1);
	fflush(NULL);
	if ((pid = _Fork()) < 0)
		return (-1);
	if (pid == 0) {
		dup2(fileno(fo), STDOUT_FILENO);
		dup2(fileno(fe), STDERR_FILENO);
		optind = 1;
		st = fn(argc, argv);
		fflush(NULL);
		exit(st);
	}
	if (waitpid(pid, &st, 0) != pid)
		return (-1);
	r->status = WIFEXITED(st) ? WEXITSTATUS(st) : 128 + WTERMSIG(st);
	slurp(fo, r->out, sizeof(r->out));
	slurp(fe, r->err, sizeof(r->err));
	fclose(fo);
	fclose(fe);
	return (0);
}

/* Split line on blanks into argv (argv[0] = "prog") and run it. */
int
stubRunLine(int (*fn)(int, char **), const char *line, struct runResult *r)
{
	char copy[512], *argv[32], *tok, *save = NULL;
	int argc = 0;

	strncpy(copy, line, sizeof(copy) - 1);
	copy[sizeof(copy) - 1] = '\0';
	argv[argc++] = (char *)"prog";
	for (tok = strtok_r(copy, " ", &save); tok != NULL;
	    tok = strtok_r(NULL, " ", &save))
		argv[argc++] = tok;
	argv[argc] = NULL;
	return (stubRun(fn, argc, argv, r));
}
