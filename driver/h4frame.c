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
 * H4 packet framer: a byte-at-a-time state machine over a caller buffer.
 * Receive rules are this project's own (H4 has no recovery); see h4frame.h.
 */

#ifdef _KERNEL
#include <sys/param.h>
#include <sys/systm.h>
#else
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#endif

#include "h4frame.h"

enum {
	stIndicator,		/* waiting for an indicator byte */
	stHeader,		/* collecting the header into buf */
	stBody,			/* collecting the payload into buf */
	stSkip			/* discarding the rest of a packet */
};

/* Header length including the indicator, indexed by indicator. */
static const uint8_t headerLen[] = { 0, 4, 5, 4, 3, 5 };

/* Return the header length for an indicator, 0 if the indicator is unknown. */
size_t
h4HeaderLen(uint8_t indicator)
{
	return (indicator < sizeof(headerLen) ? headerLen[indicator] : 0);
}

/* Return the payload length declared by a complete header. */
size_t
h4PayloadLen(const uint8_t *hdr)
{
	size_t le16;

	if (hdr[0] == H4_IND_EVT)
		return (hdr[2]);
	if (hdr[0] != H4_IND_ACL && hdr[0] != H4_IND_ISO)
		return (hdr[3]);
	le16 = (size_t)hdr[3] | ((size_t)hdr[4] << 8);
	return (hdr[0] == H4_IND_ACL ? le16 : le16 & 0x3fff);
}

/*
 * Return 0 if hdr holds a complete header of a known indicator and the
 * header length plus the declared payload length equals totalLen, else -1.
 * hdr need not be the whole packet: a non-flat packet passes a copy of its
 * first bytes and its total length.
 */
int
h4FrameCheckHeader(const uint8_t *hdr, size_t hdrLen, size_t totalLen)
{
	size_t hl;

	if (hdrLen == 0)
		return (-1);
	hl = h4HeaderLen(hdr[0]);
	if (hl == 0 || hdrLen < hl)
		return (-1);
	return (totalLen == hl + h4PayloadLen(hdr) ? 0 : -1);
}

/* Return 0 if pkt is exactly one well-formed packet, else -1. */
int
h4FrameCheck(const uint8_t *pkt, size_t len)
{
	return (h4FrameCheckHeader(pkt, len, len));
}

/* Prepare a framer over buf; bufSize must hold at least one header. */
void
h4FrameInit(struct h4Frame *fr, uint8_t *buf, size_t bufSize,
    uint32_t acceptMask, uint32_t idleMs)
{
	fr->buf = buf;
	fr->bufSize = bufSize;
	fr->acceptMask = acceptMask;
	fr->idleMs = idleMs;
	fr->lastMs = 0;
	fr->stats = (struct h4FrameStats){ 0, 0, 0, 0, 0, 0 };
	h4FrameReset(fr);
}

/* Drop any partial packet and expect an indicator; stats are kept. */
void
h4FrameReset(struct h4Frame *fr)
{
	fr->state = stIndicator;
	fr->have = 0;
	fr->need = 0;
}

/* Hand one complete packet to the sink and expect the next indicator. */
static void
deliver(struct h4Frame *fr, h4FrameSink sink, void *arg)
{
	fr->stats.frames++;
	fr->stats.bytes += (uint32_t)fr->have;
	if (sink != NULL)
		sink(arg, fr->buf, fr->have);
	fr->state = stIndicator;
}

/* A header is complete: deliver, collect the payload, or skip the packet. */
static void
headerDone(struct h4Frame *fr, h4FrameSink sink, void *arg)
{
	size_t payload = h4PayloadLen(fr->buf);
	size_t total = fr->have + payload;

	if ((fr->acceptMask & H4_ACCEPT(fr->buf[0])) == 0)
		fr->stats.skipped++;
	else if (total > fr->bufSize)
		fr->stats.oversize++;
	else if (payload == 0) {
		deliver(fr, sink, arg);
		return;
	} else {
		fr->need = total;
		fr->state = stBody;
		return;
	}
	/* Not delivered: consume the declared payload to stay in sync. */
	fr->need = payload;
	fr->state = payload == 0 ? stIndicator : stSkip;
}

/* Take up to len bytes for the current state; return how many were used. */
static size_t
step(struct h4Frame *fr, const uint8_t *data, size_t len, h4FrameSink sink,
    void *arg)
{
	size_t take;

	if (fr->state == stIndicator) {
		size_t hl = h4HeaderLen(data[0]);

		if (hl == 0) {
			fr->stats.badIndicator++;
			return (1);
		}
		fr->buf[0] = data[0];
		fr->have = 1;
		fr->need = hl;
		fr->state = stHeader;
		return (1);
	}
	if (fr->state == stSkip) {
		take = len < fr->need ? len : fr->need;
		fr->need -= take;
		if (fr->need == 0)
			fr->state = stIndicator;
		return (take);
	}
	take = fr->need - fr->have;
	if (take > len)
		take = len;
	memcpy(fr->buf + fr->have, data, take);
	fr->have += take;
	if (fr->have < fr->need)
		return (take);
	if (fr->state == stHeader) {
		headerDone(fr, sink, arg);
		return (take);
	}
	deliver(fr, sink, arg);
	return (take);
}

/* Feed received bytes, in pieces of any length, calling sink per packet. */
void
h4FrameFeed(struct h4Frame *fr, const uint8_t *data, size_t len,
    uint64_t nowMs, h4FrameSink sink, void *arg)
{
	size_t used;

	if (len == 0)
		return;
	if (fr->idleMs != 0 && fr->state != stIndicator &&
	    nowMs - fr->lastMs > fr->idleMs) {
		fr->stats.idleResets++;
		h4FrameReset(fr);
	}
	fr->lastMs = nowMs;
	while (len > 0) {
		used = step(fr, data, len, sink, arg);
		data += used;
		len -= used;
	}
}
