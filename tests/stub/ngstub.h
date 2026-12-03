/*
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 The freebsd-rpi-bt authors
 *
 * Test-facing side of the stand-ins used by rpibtlink.c and rpibtattach.c:
 * kldfind/kldload, libnetgraph, pidfile(3), btUartOpen/Close, tcflush,
 * sigwait, fork and pipe.  Every call is logged (stubLog); the Nth call of
 * a kind can be made to fail.  The state is in shared memory (the daemon
 * mode of rpibtattach runs in a grandchild).
 */

#ifndef NGSTUB_H
#define NGSTUB_H

#include "stubrun.h"

/* Failure injection and state; counters are 1-based, 0 = never fail. */
struct ngStub {
	int	loadedTty, loadedH4;	/* module already in the kernel */
	int	kldloadErrno;		/* kldload fails with this errno */
	int	kldloadOnly;		/* 0 both modules, 1 ng_tty, 2 ng_h4 */
	int	failMksock;
	int	failMsg;		/* the Nth message fails */
	int	failMsgFrom;		/* every message from the Nth on fails */
	int	failUartOpen;
	int	pidfileMode;		/* 0 ok, 1 EEXIST (pid 4242), 2 EACCES */
	int	failPidWrite;
	int	dieInPidfile;		/* the process exits at pidfile_open */
	int	failPipe, failFork;
	int	sigNum;			/* signal the stub sigwait raises */
	int	sigEintr;		/* first sigwait returns EINTR */
	int	nMsg, nSigwait;
	int	uartFd;			/* fd handed out by btUartOpen */
};

extern struct ngStub *ngStub;

/* Allocate the shared state (after stubInit). */
void ngStubInit(void);
/* Back to defaults: modules loaded, nothing failing, SIGTERM. */
void ngStubReset(void);

#endif /* NGSTUB_H */
