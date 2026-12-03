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

/* The answers of the fake controller of fakeradio.h: what a command gets back. */

#include <errno.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include "bthci.h"
#include "fakeradio.h"

#define OP_VERSION	0x1001
#define OP_BDADDR	0x1009
#define OP_NAME		0x0c14
#define OP_WRITE_ADDR	0xfc01
#define OP_LAUNCH	0xfc4e
#define SPLIT_GAP_MS	3

/* Sleep ms milliseconds. */
void
frNap(unsigned ms)
{
	struct timespec ts;

	ts.tv_sec = ms / 1000;
	ts.tv_nsec = (long)(ms % 1000) * 1000000L;
	nanosleep(&ts, NULL);
}

/* Write all bytes to the master. */
void
frSend(struct fakeRadio *r, const uint8_t *p, size_t len)
{
	ssize_t n;

	while (len > 0 && r->master >= 0) {
		n = write(r->master, p, len);
		if (n < 0 && errno == EINTR)
			continue;
		if (n < 0 && errno == EAGAIN) {
			frNap(1);
			continue;
		}
		if (n <= 0)
			return;
		p += n;
		len -= (size_t)n;
	}
}

/* Send in pieces of piece bytes (0 = at once) with a short gap. */
static void
sendSplit(struct fakeRadio *r, const uint8_t *p, size_t len, size_t piece,
    unsigned gapMs)
{
	size_t n;

	if (piece == 0)
		piece = len;
	while (len > 0) {
		n = len < piece ? len : piece;
		frSend(r, p, n);
		p += n;
		len -= n;
		if (len > 0)
			frNap(gapMs != 0 ? gapMs : SPLIT_GAP_MS);
	}
}

/* The usual return parameters after the status, and the side effects. */
static size_t
usualReturn(struct fakeRadio *r, uint16_t op, const uint8_t *params,
    size_t plen, uint8_t *ret, int effects)
{
	uint16_t rev = r->launched ? r->revisionAfter : r->revisionBefore;

	switch (op) {
	case OP_VERSION:
		ret[0] = 6;
		ret[1] = (uint8_t)(rev & 0xff);
		ret[2] = (uint8_t)(rev >> 8);
		ret[3] = 6;
		ret[4] = 0x0f;
		ret[5] = 0x00;
		ret[6] = (uint8_t)(r->subversion & 0xff);
		ret[7] = (uint8_t)(r->subversion >> 8);
		return (8);
	case OP_BDADDR:
		memcpy(ret, r->addr.b, 6);
		return (6);
	case OP_NAME:
		memset(ret, 0, 248);
		memcpy(ret, "FAKE RADIO", 10);
		return (248);
	case OP_WRITE_ADDR:
		if (effects && plen == 6)
			memcpy(r->addr.b, params, 6);
		return (0);
	case OP_LAUNCH:
		if (effects)
			r->launched = 1;
		return (0);
	default:
		return (0);
	}
}

/* Answer one command per its rule (or normally). */
void
frAnswer(struct fakeRadio *r, uint16_t op, const uint8_t *params, size_t plen,
    const struct fakeRule *rule)
{
	static const uint8_t noise[] = {
		0x04, 0x05, 0x04, 0x00, 0x01, 0x00, 0x13,	/* disconnect */
		0x04, 0x13, 0x05, 0x01, 0x01, 0x00, 0x01, 0x00,	/* completed */
		0x04, 0x0e, 0x04, 0x01, 0xff, 0xff, 0x00,	/* other opcode */
	};
	uint8_t pkt[FR_MAXPKT], junk[64];
	uint16_t aop = op;
	size_t n, i;
	int effects = (rule == NULL || !rule->noEffect);

	if (rule != NULL && rule->delayMs > 0)
		frNap(rule->delayMs);
	if (rule != NULL && rule->garbage > 0) {
		for (i = 0; i < rule->garbage && i < sizeof(junk); i++)
			junk[i] = (uint8_t)(i % 2 ? 0xff : 0x07);
		frSend(r, junk, i);
	}
	if (rule != NULL && rule->noise)
		frSend(r, noise, sizeof(noise));
	if (rule != NULL && rule->rawLen > 0) {
		sendSplit(r, rule->raw, rule->rawLen, rule->splitSize,
		    rule->splitGapMs);
		return;
	}
	if (rule != NULL && rule->answerOpcode != 0)
		aop = rule->answerOpcode;
	pkt[0] = 0x04;
	if (rule != NULL && rule->useCmdStatus) {
		pkt[1] = 0x0f;
		pkt[2] = 4;
		pkt[3] = (uint8_t)rule->cmdStatus;
		pkt[4] = 1;
		pkt[5] = (uint8_t)(aop & 0xff);
		pkt[6] = (uint8_t)(aop >> 8);
		n = 7;
	} else {
		pkt[1] = 0x0e;
		pkt[3] = 1;
		pkt[4] = (uint8_t)(aop & 0xff);
		pkt[5] = (uint8_t)(aop >> 8);
		pkt[6] = (uint8_t)(rule != NULL ? rule->status : 0);
		if (rule != NULL && rule->useRet) {
			memcpy(pkt + 7, rule->ret, rule->retLen);
			i = rule->retLen;
		} else {
			i = usualReturn(r, op, params, plen, pkt + 7, effects);
		}
		pkt[2] = (uint8_t)(4 + i);
		n = 7 + i;
	}
	sendSplit(r, pkt, n, rule != NULL ? rule->splitSize : 0,
	    rule != NULL ? rule->splitGapMs : 0);
}

