/*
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
 * THIS SOFTWARE IS PROVIDED BY THE AUTHOR AND CONTRIBUTORS ``AS IS'' AND
 * ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
 * IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE
 * ARE DISCLAIMED.  IN NO EVENT SHALL THE AUTHOR OR CONTRIBUTORS BE LIABLE
 * FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL
 * DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS
 * OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION)
 * HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT
 * LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY
 * OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF
 * SUCH DAMAGE.
 */

/*
 * rpibtattach: hook the radio's tty to the netgraph Bluetooth stack.
 *
 *   rpibtattach -d tty [-s speed] [-n nodeName] [-p pidfile] [-F]
 *
 * ng_tty takes a tty from a process and a descriptor number
 * (NGM_TTY_SET_TTY) but does not own the descriptor: closing it removes
 * neither the hook nor the node, and a closed uart(4) throws received
 * bytes away (docs/findings.md section 2).  So this program opens the tty
 * and keeps it open, as a daemon, for the life of the link.  The graph it
 * builds (ng_tty <-> h4 <-> free "hook" for ng_hci) is in rpibtlink.c.
 *
 * Any failure shuts down what exists, closes the descriptor and removes
 * the pid file.  On SIGTERM, SIGINT or SIGHUP the same teardown runs:
 * ng_tty never goes away by itself, so it is shut down explicitly.  Setup
 * runs in the daemon child (the pid given to ng_tty must be the daemon's)
 * and its result is passed to the parent over a pipe, so the caller's exit
 * status tells whether the link stands.
 */

#include <sys/param.h>
#include <sys/types.h>

#include <err.h>
#include <errno.h>
#include <fcntl.h>
#include <libutil.h>
#include <netgraph.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sysexits.h>
#include <unistd.h>

#include "btuart.h"
#include "rpibtlink.h"

#define	DEFAULT_SPEED	115200
#define	DEFAULT_NODE	"ubt8"

/* Everything that exists and must be undone. */
struct attach {
	struct rpiLink	link;
	int		uartOpen;
	struct btUart	uart;
	struct pidfh	*pfh;
};

/* Report a failed stage and return -1, for the caller to unwind. */
static int
fail(const char *stage, int error)
{

	fprintf(stderr, "rpibtattach: stage %s failed: %s\n", stage,
	    strerror(error));
	return (-1);
}

/* Undo everything built so far, ignoring errors. */
static void
teardown(struct attach *at)
{

	linkTeardown(&at->link);
	if (at->uartOpen) {
		btUartClose(&at->uart);
		at->uartOpen = 0;
	}
	if (at->pfh != NULL) {
		pidfile_remove(at->pfh);
		at->pfh = NULL;
	}
}

/* Take the pid file, open the tty, build the graph; -1 after printing. */
static int
setup(struct attach *at, const char *tty, uint32_t speed, const char *pidPath)
{
	pid_t other;
	int error;

	if (pidPath != NULL) {
		at->pfh = pidfile_open(pidPath, 0600, &other);
		if (at->pfh == NULL) {
			if (errno == EEXIST)
				fprintf(stderr, "rpibtattach: already running "
				    "as pid %d\n", (int)other);
			return (fail("pid file", errno));
		}
	}
	if ((error = linkOpen(&at->link)) != 0)
		return (fail(at->link.stage, error));
	if (btUartOpen(&at->uart, tty, speed) != BT_OK)
		return (fail("open tty", errno));
	at->uartOpen = 1;
	if ((error = linkBuild(&at->link, at->uart.fd)) != 0)
		return (fail(at->link.stage, error));
	if (at->pfh != NULL && pidfile_write(at->pfh) < 0)
		return (fail("write pid file", errno));
	return (0);
}

/* Block until SIGTERM, SIGINT or SIGHUP arrives. */
static void
waitForSignal(const sigset_t *set)
{
	int sig;

	while (sigwait(set, &sig) != 0)
		;
}

/* Leave the controlling terminal and the caller's directory and stdio. */
static void
detach(void)
{
	int fd;

	(void)setsid();
	(void)chdir("/");
	fd = open("/dev/null", O_RDWR);
	if (fd >= 0) {
		dup2(fd, STDIN_FILENO);
		dup2(fd, STDOUT_FILENO);
		dup2(fd, STDERR_FILENO);
		if (fd > STDERR_FILENO)
			close(fd);
	}
}

/* Print the usage line and exit. */
static void
usage(void)
{

	fprintf(stderr, "usage: rpibtattach -d tty [-s speed] [-n nodeName] "
	    "[-p pidfile] [-F]\n");
	exit(EX_USAGE);
}

/*
 * Fork unless foreground.  Returns in the process that does the work (the
 * child); the parent waits for the child's one-byte verdict on `status`
 * and exits.  *status is the write end in the child, -1 in foreground.
 */
static void
startWorker(int foreground, int *status, const sigset_t *set)
{
	int fds[2];
	unsigned char verdict = EX_SOFTWARE;
	pid_t pid;

	*status = -1;
	if (foreground)
		return;
	if (pipe(fds) < 0)
		err(EX_OSERR, "pipe");
	if ((pid = fork()) < 0)
		err(EX_OSERR, "fork");
	if (pid == 0) {
		close(fds[0]);
		*status = fds[1];
		return;
	}
	close(fds[1]);
	sigprocmask(SIG_UNBLOCK, set, NULL);	/* the parent only waits */
	if (read(fds[0], &verdict, 1) != 1)
		verdict = EX_SOFTWARE;
	exit(verdict);
}

int
main(int argc, char **argv)
{
	struct attach at;
	sigset_t set;
	const char *tty = NULL, *pidPath = NULL, *node = DEFAULT_NODE;
	unsigned long speed = DEFAULT_SPEED;
	unsigned char verdict;
	int ch, foreground = 0, status;
	char *end;

	while ((ch = getopt(argc, argv, "d:s:n:p:F")) != -1) {
		switch (ch) {
		case 'd':
			tty = optarg;
			break;
		case 's':
			speed = strtoul(optarg, &end, 10);
			if (*optarg == '\0' || *end != '\0' || speed == 0 ||
			    speed > 4000000)
				usage();
			break;
		case 'n':
			node = optarg;
			break;
		case 'p':
			pidPath = optarg;
			break;
		case 'F':
			foreground = 1;
			break;
		default:
			usage();
		}
	}
	/* The name goes into netgraph paths: no '.', ':' or empty, and room for the suffix. */
	if (tty == NULL || argc != optind || *node == '\0' ||
	    strpbrk(node, ".: ") != NULL ||
	    strlen(node) + sizeof(LINK_TTY_SUFFIX) > NG_NODESIZ)
		usage();

	sigemptyset(&set);
	sigaddset(&set, SIGTERM);
	sigaddset(&set, SIGINT);
	sigaddset(&set, SIGHUP);
	sigprocmask(SIG_BLOCK, &set, NULL);	/* kept pending until waitForSignal */

	startWorker(foreground, &status, &set);
	memset(&at, 0, sizeof(at));
	linkInit(&at.link, node);

	if (setup(&at, tty, (uint32_t)speed, pidPath) != 0) {
		teardown(&at);
		verdict = EX_UNAVAILABLE;
		if (status >= 0)
			(void)write(status, &verdict, 1);
		return (EX_UNAVAILABLE);
	}
	if (status >= 0) {
		verdict = 0;
		(void)write(status, &verdict, 1);
		close(status);
		detach();
	}
	waitForSignal(&set);
	teardown(&at);
	return (0);
}
