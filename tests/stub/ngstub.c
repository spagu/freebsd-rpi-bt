/*
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 The freebsd-rpi-bt authors
 *
 * Stand-ins for kldfind/kldload, libnetgraph, pidfile(3), btUartOpen and
 * btUartClose, tcflush, sigwait, fork and pipe, see ngstub.h.  The
 * messages are decoded into one log line each, "<kind> <path> <fields>".
 */

#define _GNU_SOURCE
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <termios.h>
#include <unistd.h>

#include <libutil.h>
#include <netgraph.h>
#include <netgraph/ng_tty.h>
#include <sys/linker.h>

#include "btuart.h"
#include "ngstub.h"

struct ngStub *ngStub;
struct pidfh { int dummy; };
static struct pidfh pidHandle;

/* Allocate the shared state. */
void
ngStubInit(void)
{

	ngStub = stubShared(sizeof(*ngStub));
}

/* Defaults. */
void
ngStubReset(void)
{

	memset(ngStub, 0, sizeof(*ngStub));
	ngStub->loadedTty = ngStub->loadedH4 = 1;
	ngStub->sigNum = SIGTERM;
}

/* True if name is the module a kldload failure applies to. */
static int
kldTargets(const char *name)
{

	if (ngStub->kldloadOnly == 0)
		return (1);
	return (strcmp(name, ngStub->kldloadOnly == 1 ? "ng_tty" : "ng_h4") == 0);
}

int
kldfind(const char *name)
{
	int loaded = strcmp(name, "ng_tty") == 0 ? ngStub->loadedTty :
	    ngStub->loadedH4;

	stubLog("kldfind %s %s", name, loaded ? "found" : "missing");
	return (loaded ? 1 : -1);
}

int
kldload(const char *name)
{

	stubLog("kldload %s", name);
	if (ngStub->kldloadErrno != 0 && kldTargets(name)) {
		errno = ngStub->kldloadErrno;
		return (-1);
	}
	return (1);
}

int
NgMkSockNode(const char *name, int *cs, int *ds)
{

	(void)name;
	(void)ds;
	stubLog("mksock");
	if (ngStub->failMksock) {
		errno = EPERM;
		return (-1);
	}
	*cs = open("/dev/null", O_RDWR);
	return (0);
}

/* Name a descriptor for the log: the tty descriptor or a number. */
static void
fdName(int fd, char *out, size_t size)
{

	if (fd == ngStub->uartFd)
		snprintf(out, size, "uart");
	else
		snprintf(out, size, "%d", fd);
}

/* Log one message in readable form; length mismatches are flagged. */
static void
logMsg(const char *path, int cookie, int cmd, const void *arg, size_t len)
{
	const struct ngm_mkpeer *mp = arg;
	const struct ngm_name *nm = arg;
	const struct ngm_rmhook *rm = arg;
	const int *iv = arg;
	char fd[16];

	if (cookie == NGM_GENERIC_COOKIE && cmd == NGM_MKPEER &&
	    len == sizeof(*mp))
		stubLog("mkpeer %s type=%s our=%s peer=%s", path, mp->type,
		    mp->ourhook, mp->peerhook);
	else if (cookie == NGM_GENERIC_COOKIE && cmd == NGM_NAME &&
	    len == sizeof(*nm))
		stubLog("name %s %s", path, nm->name);
	else if (cookie == NGM_GENERIC_COOKIE && cmd == NGM_RMHOOK &&
	    len == sizeof(*rm))
		stubLog("rmhook %s %s", path, rm->ourhook);
	else if (cookie == NGM_GENERIC_COOKIE && cmd == NGM_SHUTDOWN &&
	    len == 0 && arg == NULL)
		stubLog("shutdown %s", path);
	else if (cookie == NGM_TTY_COOKIE && cmd == NGM_TTY_SET_HOTCHAR &&
	    len == sizeof(int))
		stubLog("hotchar %s %d", path, iv[0]);
	else if (cookie == NGM_TTY_COOKIE && cmd == NGM_TTY_SET_TTY &&
	    len == 2 * sizeof(int)) {
		fdName(iv[1], fd, sizeof(fd));
		stubLog("set_tty %s pid=%s fd=%s", path,
		    iv[0] == (int)getpid() ? "self" : "other", fd);
	} else
		stubLog("badmsg %s cookie=%d cmd=%d len=%zu", path, cookie,
		    cmd, len);
}

int
NgSendMsg(int cs, const char *path, int cookie, int cmd, const void *arg,
    size_t len)
{

	(void)cs;
	logMsg(path, cookie, cmd, arg, len);
	ngStub->nMsg++;
	if (ngStub->nMsg == ngStub->failMsg ||
	    (ngStub->failMsgFrom != 0 && ngStub->nMsg >= ngStub->failMsgFrom)) {
		errno = EPERM;
		return (-1);
	}
	return (0);
}

struct pidfh *
pidfile_open(const char *path, mode_t mode, pid_t *other)
{

	stubLog("pidfile_open %s 0%o", path, (unsigned)mode);
	if (ngStub->dieInPidfile)
		_exit(3);
	if (ngStub->pidfileMode == 1) {
		*other = 4242;
		errno = EEXIST;
		return (NULL);
	}
	if (ngStub->pidfileMode == 2) {
		errno = EACCES;
		return (NULL);
	}
	return (&pidHandle);
}

int
pidfile_write(struct pidfh *pfh)
{

	(void)pfh;
	stubLog("pidfile_write");
	if (ngStub->failPidWrite) {
		errno = EIO;
		return (-1);
	}
	return (0);
}

int
pidfile_remove(struct pidfh *pfh)
{

	(void)pfh;
	stubLog("pidfile_remove");
	return (0);
}

int
btUartOpen(struct btUart *u, const char *path, uint32_t speed)
{

	stubLog("uart_open %s %u", path, (unsigned)speed);
	if (ngStub->failUartOpen) {
		errno = ENXIO;
		return (BT_ERR_IO);
	}
	u->fd = open("/dev/null", O_RDWR);
	ngStub->uartFd = u->fd;
	return (BT_OK);
}

void
btUartClose(struct btUart *u)
{

	stubLog("uart_close");
	close(u->fd);
	u->fd = -1;
}

int
tcflush(int fd, int queue)
{

	stubLog("tcflush %s queue=%d", fd == ngStub->uartFd ? "uart" : "other",
	    queue);
	return (0);
}

/* The stub raises the configured signal itself, then waits for real. */
int
sigwait(const sigset_t *set, int *sig)
{
	int (*realWait)(const sigset_t *, int *);

	stubLog("sigwait%s%s%s", sigismember(set, SIGTERM) ? " TERM" : "",
	    sigismember(set, SIGINT) ? " INT" : "",
	    sigismember(set, SIGHUP) ? " HUP" : "");
	if (ngStub->sigEintr && ngStub->nSigwait++ == 0)
		return (EINTR);
	raise(ngStub->sigNum);
	*(void **)(&realWait) = dlsym(RTLD_NEXT, "sigwait");
	return (realWait(set, sig));
}

pid_t
fork(void)
{

	if (ngStub->failFork) {
		errno = EAGAIN;
		return (-1);
	}
	return (_Fork());
}

int
pipe(int fds[2])
{

	if (ngStub->failPipe) {
		errno = EMFILE;
		return (-1);
	}
	return (pipe2(fds, 0));
}
