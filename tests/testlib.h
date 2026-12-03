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

/*
 * Assertion macros and counters shared by the host tests.  Every test
 * program ends with testDone(), which prints one summary line and gives the
 * exit status.
 */

#ifndef TESTLIB_H
#define TESTLIB_H

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

static int testAsserts;
static int testFails;

/* Count one assertion; report where it failed. */
#define CHECK(cond) do {						\
	testAsserts++;							\
	if (!(cond)) {							\
		printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);	\
		testFails++;						\
	}								\
} while (0)

/* Compare two integers, printing both on failure. */
#define CHECK_EQ(a, b) do {						\
	long long va = (long long)(a), vb = (long long)(b);		\
	testAsserts++;							\
	if (va != vb) {							\
		printf("FAIL %s:%d: %s == %s (%lld vs %lld)\n",		\
		    __FILE__, __LINE__, #a, #b, va, vb);		\
		testFails++;						\
	}								\
} while (0)

/* Compare two byte ranges. */
#define CHECK_MEM(a, b, n) do {						\
	testAsserts++;							\
	if (memcmp((a), (b), (n)) != 0) {				\
		printf("FAIL %s:%d: bytes %s == %s\n", __FILE__,	\
		    __LINE__, #a, #b);					\
		testFails++;						\
	}								\
} while (0)

/* Compare two C strings (NULL-safe). */
#define CHECK_STR(a, b) do {						\
	const char *sa = (a), *sb = (b);				\
	testAsserts++;							\
	if (sa == NULL || sb == NULL ? sa != sb : strcmp(sa, sb) != 0) {\
		printf("FAIL %s:%d: %s == %s (\"%s\" vs \"%s\")\n",	\
		    __FILE__, __LINE__, #a, #b, sa ? sa : "(null)",	\
		    sb ? sb : "(null)");				\
		testFails++;						\
	}								\
} while (0)

#define TEST_KIDS 64

static struct {
	pid_t pid;
	int fd;
} testKids[TEST_KIDS];
static int testNKids;

/*
 * Run fn(arg) in a child process so that slow cases overlap.  The child's
 * assertion counts come back through testWaitAll(), which must be called
 * before testDone().  The child exits normally so gcov data is written.
 */
static inline void
testSpawn(void (*fn)(void *), void *arg)
{
	int p[2], v[2];
	pid_t pid;

	if (testNKids >= TEST_KIDS || pipe(p) < 0) {
		testFails++;
		return;
	}
	fflush(stdout);
	pid = fork();
	if (pid == 0) {
		close(p[0]);
		testAsserts = 0;
		testFails = 0;
		fn(arg);
		fflush(stdout);
		v[0] = testAsserts;
		v[1] = testFails;
		if (write(p[1], v, sizeof(v)) != (ssize_t)sizeof(v))
			exit(2);
		exit(0);
	}
	close(p[1]);
	testKids[testNKids].pid = pid;
	testKids[testNKids].fd = p[0];
	testNKids++;
}

/* Wait for every child and add up its counts; a crashed child is a failure. */
static inline void
testWaitAll(void)
{
	int i, v[2], status;

	for (i = 0; i < testNKids; i++) {
		if (read(testKids[i].fd, v, sizeof(v)) == (ssize_t)sizeof(v)) {
			testAsserts += v[0];
			testFails += v[1];
		} else {
			printf("FAIL: test child %d died\n", i);
			testFails++;
		}
		close(testKids[i].fd);
		waitpid(testKids[i].pid, &status, 0);
	}
	testNKids = 0;
}

/* Print the summary line; the return value is the exit status. */
static inline int
testDone(const char *name)
{
	printf("%s: %d assertions, %d failures\n", name, testAsserts,
	    testFails);
	return (testFails == 0 ? 0 : 1);
}

#endif /* TESTLIB_H */
