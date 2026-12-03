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
 * A fake Bluetooth controller behind a pseudo terminal, for the host tests
 * of the tty layer and the bring-up.  A thread reads HCI commands from the
 * master side, logs them, and answers per a small script of rules.
 */

#ifndef FAKERADIO_H
#define FAKERADIO_H

#include <pthread.h>
#include <stddef.h>
#include <stdint.h>

#include "btaddr.h"

#define FR_MAXLOG	1024
#define FR_MAXRULES	16
#define FR_MAXPKT	260

/*
 * One scripted behaviour.  A rule applies to commands with this opcode;
 * nth is the 1-based occurrence of that opcode it applies to (0 = every
 * one).  The first matching rule wins.  Zero fields mean "normal".
 */
struct fakeRule {
	uint16_t opcode;
	unsigned nth;
	int silent;		/* no answer at all */
	int hangup;		/* close the controller side instead */
	int status;		/* Command Complete with this status */
	int cmdStatus;		/* answer with Command Status (status in value) */
	int useCmdStatus;
	unsigned delayMs;	/* wait before answering */
	unsigned splitSize;	/* send the answer in pieces this long */
	unsigned splitGapMs;	/* pause between the pieces (0 = 3 ms) */
	int noise;		/* unrelated events and an answer to another opcode first */
	unsigned garbage;	/* bytes that are no indicator, first */
	const uint8_t *raw;	/* send these bytes instead of the answer */
	size_t rawLen;
	const uint8_t *ret;	/* return parameters after the status, instead of the usual */
	size_t retLen;
	int useRet;
	uint16_t answerOpcode;	/* answer a different opcode (0 = the right one) */
	int noEffect;		/* do not apply the side effect (address, launch) */
};

struct fakeLogEntry {
	uint8_t pkt[FR_MAXPKT];
	size_t len;
	uint64_t ms;		/* monotonic time of arrival */
};

struct fakeRadio {
	int master;
	int slave;		/* kept open so the line never hangs up early */
	char path[128];		/* the tty to open from the host side */
	pthread_t thread;
	int started;
	volatile int stop;
	pthread_mutex_t lock;
	struct fakeRule rules[FR_MAXRULES];
	size_t nRules;
	struct fakeLogEntry *log;
	size_t nLog;
	size_t junkBytes;	/* bytes received that were no command */
	/* The state of the radio. */
	struct btAddr addr;
	uint16_t subversion;
	uint16_t revisionBefore, revisionAfter;
	int launched;
};

/* Open the pty (slave raw) and set the defaults; 0 or -1. */
int frOpen(struct fakeRadio *r);

/* Add a rule; at most FR_MAXRULES. */
void frAddRule(struct fakeRadio *r, const struct fakeRule *rule);

/* Start the answering thread; 0 or -1. */
int frStart(struct fakeRadio *r);

/* Stop the thread and close everything; safe after a hangup rule. */
void frClose(struct fakeRadio *r);

/* Send raw bytes to the host now (an event nobody asked for). */
void frSend(struct fakeRadio *r, const uint8_t *p, size_t len);

/* Sleep ms milliseconds. */
void frNap(unsigned ms);

/* Answer one command per its rule, or normally when rule is NULL. */
void frAnswer(struct fakeRadio *r, uint16_t op, const uint8_t *params,
    size_t plen, const struct fakeRule *rule);

/* How many commands arrived so far. */
size_t frLogCount(struct fakeRadio *r);

/* The i-th command received (copy of the pointer; stable until close). */
const struct fakeLogEntry *frLogAt(struct fakeRadio *r, size_t i);

/* Opcode of a logged command. */
uint16_t frLogOpcode(const struct fakeLogEntry *e);

/* How many commands with this opcode arrived. */
size_t frCountOpcode(struct fakeRadio *r, uint16_t opcode);

#endif /* FAKERADIO_H */
