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

/* Host tests of driver/h4frame.c: skipping, oversize, idle reset, limits. */

#include <stdlib.h>

#include "h4frame.h"
#include "testlib.h"

#define MAXLOG 8

struct sinkLog {
	size_t n;
	size_t len[MAXLOG];
	uint8_t first[MAXLOG];
};

/* Sink that records length and indicator of what it gets. */
static void
logSink(void *arg, const uint8_t *pkt, size_t len)
{
	struct sinkLog *l = arg;

	if (l->n < MAXLOG) {
		l->len[l->n] = len;
		l->first[l->n] = pkt[0];
	}
	l->n++;
}

static const uint8_t pktCmd[] = { 0x01, 0x03, 0x0c, 0x00 };
static const uint8_t pktAcl[] = { 0x02, 0x01, 0x00, 0x03, 0x00, 0xaa, 0xbb, 0xcc };
static const uint8_t pktEvt[] = { 0x04, 0x0e, 0x04, 0x01, 0x03, 0x0c, 0x00 };

#define EVT_ONLY H4_ACCEPT(H4_IND_EVT)
#define ALL_MASK (H4_ACCEPT(1) | H4_ACCEPT(2) | H4_ACCEPT(3) | \
    H4_ACCEPT(4) | H4_ACCEPT(5))

/* A known indicator outside the accept mask is skipped in sync. */
static void
testNotAccepted(void)
{
	uint8_t buf[300], all[32];
	struct h4Frame fr;
	struct sinkLog l;
	size_t n, k;

	/* ACL with payload, a command without payload, then an event. */
	n = 0;
	memcpy(all + n, pktAcl, sizeof(pktAcl));
	n += sizeof(pktAcl);
	memcpy(all + n, pktCmd, sizeof(pktCmd));
	n += sizeof(pktCmd);
	memcpy(all + n, pktEvt, sizeof(pktEvt));
	n += sizeof(pktEvt);
	for (k = 0; k <= n; k++) {
		h4FrameInit(&fr, buf, sizeof(buf), EVT_ONLY, 0);
		memset(&l, 0, sizeof(l));
		h4FrameFeed(&fr, all, k, 0, logSink, &l);
		h4FrameFeed(&fr, all + k, n - k, 0, logSink, &l);
		CHECK_EQ(l.n, 1);
		CHECK_EQ(l.first[0], 0x04);
		CHECK_EQ(l.len[0], sizeof(pktEvt));
		CHECK_EQ(fr.stats.skipped, 2);
		CHECK_EQ(fr.stats.frames, 1);
		CHECK_EQ(fr.stats.badIndicator, 0);
	}
	/* Payload bytes that look like indicators do not count as such. */
	h4FrameInit(&fr, buf, sizeof(buf), EVT_ONLY, 0);
	memset(&l, 0, sizeof(l));
	{
		static const uint8_t trick[] = { 0x02, 0, 0, 0x04, 0x00,
		    0x04, 0x0e, 0x04, 0x01 };

		h4FrameFeed(&fr, trick, sizeof(trick), 0, logSink, &l);
	}
	CHECK_EQ(l.n, 0);
	CHECK_EQ(fr.stats.skipped, 1);
	CHECK_EQ(fr.stats.badIndicator, 0);
	h4FrameFeed(&fr, pktEvt, sizeof(pktEvt), 0, logSink, &l);
	CHECK_EQ(l.n, 1);
}

/* A packet that does not fit the buffer is skipped in sync. */
static void
testOversize(void)
{
	uint8_t buf[8], payload[16], pkt[3 + 10 + 7];
	struct h4Frame fr;
	struct sinkLog l;
	size_t k, n;

	memset(payload, 0x55, sizeof(payload));
	pkt[0] = 0x04;
	pkt[1] = 0x3e;
	pkt[2] = 10;
	memcpy(pkt + 3, payload, 10);
	memcpy(pkt + 13, pktEvt, sizeof(pktEvt));
	n = sizeof(pkt);
	for (k = 0; k <= n; k++) {
		h4FrameInit(&fr, buf, sizeof(buf), ALL_MASK, 0);
		memset(&l, 0, sizeof(l));
		h4FrameFeed(&fr, pkt, k, 0, logSink, &l);
		h4FrameFeed(&fr, pkt + k, n - k, 0, logSink, &l);
		CHECK_EQ(l.n, 1);
		CHECK_EQ(l.len[0], sizeof(pktEvt));
		CHECK_EQ(fr.stats.oversize, 1);
		CHECK_EQ(fr.stats.frames, 1);
	}
	/* Exactly the buffer size is delivered; one more is oversize. */
	h4FrameInit(&fr, buf, 8, ALL_MASK, 0);
	memset(&l, 0, sizeof(l));
	pkt[2] = 5;
	h4FrameFeed(&fr, pkt, 3 + 5, 0, logSink, &l);
	CHECK_EQ(l.n, 1);
	CHECK_EQ(l.len[0], 8);
	pkt[2] = 6;
	h4FrameFeed(&fr, pkt, 3 + 6, 0, logSink, &l);
	CHECK_EQ(l.n, 1);
	CHECK_EQ(fr.stats.oversize, 1);
}

/* A partial packet older than idleMs is dropped; the byte restarts. */
static void
testIdle(void)
{
	uint8_t buf[300];
	struct h4Frame fr;
	struct sinkLog l;

	h4FrameInit(&fr, buf, sizeof(buf), EVT_ONLY, 100);
	memset(&l, 0, sizeof(l));
	h4FrameFeed(&fr, pktEvt, 3, 1000, logSink, &l);
	h4FrameFeed(&fr, pktEvt + 3, 4, 1100, logSink, &l);	/* exactly idleMs */
	CHECK_EQ(l.n, 1);
	CHECK_EQ(fr.stats.idleResets, 0);
	/*
	 * Stalled mid-packet: the partial packet is gone and the next byte
	 * (01) is an indicator, so "01 03 0c 00" is a skipped command.
	 */
	h4FrameFeed(&fr, pktEvt, 3, 2000, logSink, &l);
	h4FrameFeed(&fr, pktEvt + 3, 4, 2101, logSink, &l);
	CHECK_EQ(fr.stats.idleResets, 1);
	CHECK_EQ(l.n, 1);
	CHECK_EQ(fr.stats.skipped, 1);
	/* A whole packet after a stall is delivered. */
	h4FrameFeed(&fr, pktEvt, 2, 3000, logSink, &l);
	h4FrameFeed(&fr, pktEvt, sizeof(pktEvt), 3500, logSink, &l);
	CHECK_EQ(fr.stats.idleResets, 2);
	CHECK_EQ(l.n, 2);
	/* Between packets a long pause is not a stall. */
	h4FrameFeed(&fr, pktEvt, sizeof(pktEvt), 900000, logSink, &l);
	CHECK_EQ(fr.stats.idleResets, 2);
	CHECK_EQ(l.n, 3);
	/* idleMs 0 turns the rule off. */
	h4FrameInit(&fr, buf, sizeof(buf), EVT_ONLY, 0);
	memset(&l, 0, sizeof(l));
	h4FrameFeed(&fr, pktEvt, 3, 0, logSink, &l);
	h4FrameFeed(&fr, pktEvt + 3, 4, 9000000, logSink, &l);
	CHECK_EQ(l.n, 1);
	CHECK_EQ(fr.stats.idleResets, 0);
}

/* Largest lengths of every type, delivered, and skipped in sync. */
static void
testLargest(void)
{
	static const struct {
		uint8_t ind;
		size_t hdr;
		size_t payload;
	} big[] = {
		{ 1, 4, 255 }, { 2, 5, 65535 }, { 3, 4, 255 }, { 4, 3, 255 },
		{ 5, 5, 16383 },
	};
	uint8_t *buf, *pkt;
	struct h4Frame fr;
	struct sinkLog l;
	size_t i, total;

	buf = malloc(70000);
	pkt = malloc(70000 + 8);
	CHECK(buf != NULL && pkt != NULL);
	for (i = 0; i < sizeof(big) / sizeof(big[0]); i++) {
		total = big[i].hdr + big[i].payload;
		memset(pkt, 0x11, total);
		pkt[0] = big[i].ind;
		if (big[i].ind == 4) {
			pkt[2] = 0xff;
		} else if (big[i].ind == 2 || big[i].ind == 5) {
			pkt[3] = (uint8_t)(big[i].payload & 0xff);
			pkt[4] = (uint8_t)(big[i].payload >> 8);
		} else {
			pkt[3] = 0xff;
		}
		memcpy(pkt + total, pktEvt, sizeof(pktEvt));
		h4FrameInit(&fr, buf, 70000, ALL_MASK, 0);
		memset(&l, 0, sizeof(l));
		h4FrameFeed(&fr, pkt, total + sizeof(pktEvt), 0, logSink, &l);
		CHECK_EQ(l.n, 2);
		CHECK_EQ(l.len[0], total);
		CHECK_EQ(l.first[0], big[i].ind);
		CHECK_EQ(l.len[1], sizeof(pktEvt));
		/* Too large for a small buffer: skipped, next one in sync. */
		h4FrameInit(&fr, buf, 300, ALL_MASK, 0);
		memset(&l, 0, sizeof(l));
		h4FrameFeed(&fr, pkt, total + sizeof(pktEvt), 0, logSink, &l);
		if (total > 300) {
			CHECK_EQ(l.n, 1);
			CHECK_EQ(fr.stats.oversize, 1);
		} else {
			CHECK_EQ(l.n, 2);
		}
		CHECK_EQ(l.first[l.n - 1], 0x04);
	}
	free(buf);
	free(pkt);
}

int
main(void)
{
	testNotAccepted();
	testOversize();
	testIdle();
	testLargest();
	return (testDone("test_h4frame_rules"));
}
