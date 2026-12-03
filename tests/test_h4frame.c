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

/* Host tests of driver/h4frame.c: framing of every packet type. */

#include <stdlib.h>

#include "h4frame.h"
#include "testlib.h"

#define MAXLOG 8

/* What the sink saw: length and the first bytes of each packet. */
struct sinkLog {
	size_t n;
	size_t len[MAXLOG];
	uint8_t head[MAXLOG][16];
};

/* Sink that records the packets it gets. */
static void
logSink(void *arg, const uint8_t *pkt, size_t len)
{
	struct sinkLog *l = arg;

	if (l->n < MAXLOG) {
		l->len[l->n] = len;
		memcpy(l->head[l->n], pkt, len < 16 ? len : 16);
	}
	l->n++;
}

static const uint8_t pktCmd[] = { 0x01, 0x03, 0x0c, 0x00 };
static const uint8_t pktAcl[] = { 0x02, 0x01, 0x00, 0x03, 0x00, 0xaa, 0xbb, 0xcc };
static const uint8_t pktSco[] = { 0x03, 0x01, 0x00, 0x02, 0xaa, 0xbb };
static const uint8_t pktEvt[] = { 0x04, 0x0e, 0x04, 0x01, 0x03, 0x0c, 0x00 };
static const uint8_t pktIso[] = { 0x05, 0x01, 0x00, 0x02, 0x00, 0xaa, 0xbb };

static const struct {
	const uint8_t *p;
	size_t len;
} pkts[] = {
	{ pktCmd, sizeof(pktCmd) }, { pktAcl, sizeof(pktAcl) },
	{ pktSco, sizeof(pktSco) }, { pktEvt, sizeof(pktEvt) },
	{ pktIso, sizeof(pktIso) },
};

#define ALL_MASK (H4_ACCEPT(1) | H4_ACCEPT(2) | H4_ACCEPT(3) | \
    H4_ACCEPT(4) | H4_ACCEPT(5))

/* Header and payload length rules, including the largest values. */
static void
testLengths(void)
{
	static const uint8_t cmd[] = { 1, 0, 0, 255 }, sco[] = { 3, 0, 0, 255 };
	static const uint8_t evt[] = { 4, 0x0e, 255 };
	static const uint8_t acl[] = { 2, 0, 0, 0x34, 0x12 };
	static const uint8_t aclMax[] = { 2, 0, 0, 0xff, 0xff };
	static const uint8_t iso[] = { 5, 0, 0, 0x23, 0xc1 };
	static const uint8_t isoMax[] = { 5, 0, 0, 0xff, 0xff };

	CHECK_EQ(h4HeaderLen(0), 0);
	CHECK_EQ(h4HeaderLen(1), 4);
	CHECK_EQ(h4HeaderLen(2), 5);
	CHECK_EQ(h4HeaderLen(3), 4);
	CHECK_EQ(h4HeaderLen(4), 3);
	CHECK_EQ(h4HeaderLen(5), 5);
	CHECK_EQ(h4HeaderLen(6), 0);
	CHECK_EQ(h4HeaderLen(0xff), 0);
	CHECK_EQ(h4PayloadLen(cmd), 255);
	CHECK_EQ(h4PayloadLen(sco), 255);
	CHECK_EQ(h4PayloadLen(evt), 255);
	CHECK_EQ(h4PayloadLen(acl), 0x1234);
	CHECK_EQ(h4PayloadLen(aclMax), 65535);
	CHECK_EQ(h4PayloadLen(iso), 0x0123);	/* upper two bits reserved */
	CHECK_EQ(h4PayloadLen(isoMax), 16383);
}

/* Every packet type, split at every byte boundary, and byte by byte. */
static void
testSplits(void)
{
	uint8_t buf[300];
	struct h4Frame fr;
	struct sinkLog l;
	size_t i, k, j;

	for (i = 0; i < sizeof(pkts) / sizeof(pkts[0]); i++) {
		for (k = 0; k <= pkts[i].len; k++) {
			h4FrameInit(&fr, buf, sizeof(buf), ALL_MASK, 0);
			memset(&l, 0, sizeof(l));
			h4FrameFeed(&fr, pkts[i].p, k, 0, logSink, &l);
			h4FrameFeed(&fr, pkts[i].p + k, pkts[i].len - k, 0,
			    logSink, &l);
			CHECK_EQ(l.n, 1);
			CHECK_EQ(l.len[0], pkts[i].len);
			CHECK_MEM(l.head[0], pkts[i].p, pkts[i].len);
			CHECK_EQ(fr.stats.frames, 1);
			CHECK_EQ(fr.stats.bytes, pkts[i].len);
			CHECK_EQ(fr.stats.badIndicator + fr.stats.skipped +
			    fr.stats.oversize + fr.stats.idleResets, 0);
		}
		h4FrameInit(&fr, buf, sizeof(buf), ALL_MASK, 0);
		memset(&l, 0, sizeof(l));
		for (j = 0; j < pkts[i].len; j++)
			h4FrameFeed(&fr, pkts[i].p + j, 1, 0, logSink, &l);
		CHECK_EQ(l.n, 1);
		CHECK_MEM(l.head[0], pkts[i].p, pkts[i].len);
	}
}

/* Two or more packets in one piece, and across pieces. */
static void
testBatches(void)
{
	uint8_t buf[300], all[64];
	struct h4Frame fr;
	struct sinkLog l;
	size_t n = 0, i, k;

	for (i = 0; i < 5; i++) {
		memcpy(all + n, pkts[i].p, pkts[i].len);
		n += pkts[i].len;
	}
	h4FrameInit(&fr, buf, sizeof(buf), ALL_MASK, 0);
	memset(&l, 0, sizeof(l));
	h4FrameFeed(&fr, all, n, 0, logSink, &l);
	CHECK_EQ(l.n, 5);
	for (i = 0; i < 5; i++) {
		CHECK_EQ(l.len[i], pkts[i].len);
		CHECK_MEM(l.head[i], pkts[i].p, pkts[i].len);
	}
	CHECK_EQ(fr.stats.frames, 5);
	CHECK_EQ(fr.stats.bytes, n);
	for (k = 0; k <= n; k++) {
		h4FrameInit(&fr, buf, sizeof(buf), ALL_MASK, 0);
		memset(&l, 0, sizeof(l));
		h4FrameFeed(&fr, all, k, 0, logSink, &l);
		h4FrameFeed(&fr, all + k, n - k, 0, logSink, &l);
		CHECK_EQ(l.n, 5);
	}
}

/* Unknown indicator bytes are dropped one by one. */
static void
testGarbage(void)
{
	static const uint8_t junk[] = { 0x07, 0xff, 0x00, 0x06 };
	uint8_t buf[300];
	struct h4Frame fr;
	struct sinkLog l;

	h4FrameInit(&fr, buf, sizeof(buf), ALL_MASK, 0);
	memset(&l, 0, sizeof(l));
	h4FrameFeed(&fr, junk, sizeof(junk), 0, logSink, &l);
	h4FrameFeed(&fr, pktEvt, sizeof(pktEvt), 0, logSink, &l);
	CHECK_EQ(l.n, 1);
	CHECK_MEM(l.head[0], pktEvt, sizeof(pktEvt));
	CHECK_EQ(fr.stats.badIndicator, 4);
	CHECK_EQ(fr.stats.frames, 1);
	/* The framer stays usable after garbage in the same piece. */
	h4FrameFeed(&fr, junk, 1, 0, logSink, &l);
	CHECK_EQ(fr.stats.badIndicator, 5);
}

/* NULL sink: packets are only counted; reset keeps the statistics. */
static void
testNullSinkAndReset(void)
{
	uint8_t buf[300];
	struct h4Frame fr;
	struct sinkLog l;

	h4FrameInit(&fr, buf, sizeof(buf), ALL_MASK, 0);
	h4FrameFeed(&fr, pktEvt, sizeof(pktEvt), 0, NULL, NULL);
	h4FrameFeed(&fr, pktAcl, sizeof(pktAcl), 0, NULL, NULL);
	CHECK_EQ(fr.stats.frames, 2);
	CHECK_EQ(fr.stats.bytes, sizeof(pktEvt) + sizeof(pktAcl));
	/* Reset in the middle of a packet drops the rest's header meaning. */
	memset(&l, 0, sizeof(l));
	h4FrameFeed(&fr, pktEvt, 4, 0, logSink, &l);
	h4FrameReset(&fr);
	h4FrameFeed(&fr, pktEvt, sizeof(pktEvt), 0, logSink, &l);
	CHECK_EQ(l.n, 1);
	CHECK_EQ(fr.stats.frames, 3);
	/* Init clears the statistics. */
	h4FrameInit(&fr, buf, sizeof(buf), ALL_MASK, 0);
	CHECK_EQ(fr.stats.frames, 0);
	CHECK_EQ(fr.stats.bytes, 0);
}

/* h4FrameCheck and h4FrameCheckHeader, positive and negative. */
static void
testCheck(void)
{
	static const uint8_t unknown[] = { 0x06, 0, 0, 0 };
	static const uint8_t zero[] = { 0x00, 0, 0, 0 };
	uint8_t big[8];
	size_t i;

	for (i = 0; i < sizeof(pkts) / sizeof(pkts[0]); i++) {
		CHECK_EQ(h4FrameCheck(pkts[i].p, pkts[i].len), 0);
		CHECK_EQ(h4FrameCheck(pkts[i].p, pkts[i].len - 1), -1);
		CHECK_EQ(h4FrameCheck(pkts[i].p, pkts[i].len + 1), -1);
		CHECK_EQ(h4FrameCheck(pkts[i].p, h4HeaderLen(pkts[i].p[0]) - 1),
		    -1);
		CHECK_EQ(h4FrameCheckHeader(pkts[i].p, h4HeaderLen(pkts[i].p[0]),
		    pkts[i].len), 0);
		CHECK_EQ(h4FrameCheckHeader(pkts[i].p, h4HeaderLen(pkts[i].p[0]),
		    pkts[i].len + 2), -1);
	}
	CHECK_EQ(h4FrameCheck(pktEvt, 0), -1);
	CHECK_EQ(h4FrameCheckHeader(pktEvt, 0, 7), -1);
	CHECK_EQ(h4FrameCheck(unknown, 4), -1);
	CHECK_EQ(h4FrameCheck(zero, 4), -1);
	CHECK_EQ(h4FrameCheckHeader(unknown, 4, 4), -1);
	/* Header shorter than the type needs. */
	CHECK_EQ(h4FrameCheckHeader(pktAcl, 4, sizeof(pktAcl)), -1);
	CHECK_EQ(h4FrameCheckHeader(pktEvt, 2, sizeof(pktEvt)), -1);
	/* A packet with a non-flat tail passes a header copy and a total. */
	memcpy(big, pktAcl, 5);
	CHECK_EQ(h4FrameCheckHeader(big, 5, 8), 0);
	CHECK_EQ(h4FrameCheckHeader(big, 5, 9), -1);
}

int
main(void)
{
	testLengths();
	testSplits();
	testBatches();
	testGarbage();
	testNullSinkAndReset();
	testCheck();
	return (testDone("test_h4frame"));
}
