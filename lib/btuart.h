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

#ifndef BTUART_H
#define BTUART_H

#include <stddef.h>
#include <stdint.h>

#include "h4frame.h"

enum btErr {
	BT_OK = 0,
	BT_ERR_IO = -1,
	BT_ERR_TIMEOUT = -2,
	BT_ERR_STATUS = -3,
	BT_ERR_PROTO = -4,
	BT_ERR_ARG = -5
};

struct btUart {
	int fd;
	struct h4Frame frame;
	uint8_t rxBuf[1 + 2 + 255];
	uint8_t evt[1 + 2 + 255];	/* the matched answer, indicator first */
	size_t evtLen;
	int haveEvt;
	uint8_t lastStatus;		/* controller status of the last command */
	int trace;			/* != 0: hex of every packet to stderr */
	int drainNext;			/* the last command timed out or was
					   malformed: drop stale input first */
};

/* Open a tty: raw 8N1, CLOCAL, no CRTSCTS, flushed. 0 or negative btErr. */
int btUartOpen(struct btUart *u, const char *path, uint32_t speed);

/* Change the host line speed (the radio must already have switched). */
int btUartSetSpeed(struct btUart *u, uint32_t speed);

/* Close the tty (fd becomes -1); safe to call twice. */
void btUartClose(struct btUart *u);

/*
 * Send one command and wait for its Command Complete or Command Status;
 * other events are ignored. Return parameters after the status byte are
 * copied to ret (cut to retSize). BT_ERR_STATUS with u->lastStatus set when
 * the controller reports a non-zero status.
 */
int btUartCommand(struct btUart *u, uint16_t opcode, const uint8_t *params,
    size_t paramLen, uint8_t *ret, size_t retSize, size_t *retLen,
    int timeoutMs);

/* One-line text for a btErr value. */
const char *btErrText(int err);

/* Sleep at least ms milliseconds, restarting after signals. */
void btSleepMs(unsigned ms);

#endif /* BTUART_H */
