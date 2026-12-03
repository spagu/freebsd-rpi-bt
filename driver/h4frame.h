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
 * H4 packet framer.  Pure code: no allocation, no globals, no I/O.  Used by
 * the kernel node (ng_h4.c) and by userland (lib/btuart.c).
 */

#ifndef _H4FRAME_H_
#define _H4FRAME_H_

#ifdef _KERNEL
#include <sys/param.h>
#include <sys/systm.h>
#else
#include <stddef.h>
#include <stdint.h>
#endif

#define H4_IND_CMD 0x01
#define H4_IND_ACL 0x02
#define H4_IND_SCO 0x03
#define H4_IND_EVT 0x04
#define H4_IND_ISO 0x05
#define H4_HDR_MAX 5				/* longest header incl. indicator */
#define H4_ACCEPT(ind) (1u << (ind))		/* bit for acceptMask */

struct h4FrameStats {
	uint32_t frames, bytes, badIndicator, oversize, skipped, idleResets;
};

struct h4Frame {		/* fields private to h4frame.c except stats */
	uint8_t *buf;
	size_t bufSize;
	size_t have;
	size_t need;
	int state;
	uint32_t acceptMask;
	uint32_t idleMs;
	uint64_t lastMs;
	struct h4FrameStats stats;
};

/* pkt[0] is the indicator */
typedef void (*h4FrameSink)(void *arg, const uint8_t *pkt, size_t len);

/* bufSize must be at least 5, the longest header including the indicator. */
void	h4FrameInit(struct h4Frame *fr, uint8_t *buf, size_t bufSize,
	    uint32_t acceptMask, uint32_t idleMs);
/* Back to "expect indicator", stats kept. */
void	h4FrameReset(struct h4Frame *fr);
void	h4FrameFeed(struct h4Frame *fr, const uint8_t *data, size_t len,
	    uint64_t nowMs, h4FrameSink sink, void *arg);
/* Bytes incl. indicator: CMD 4, ACL 5, SCO 4, EVT 3, ISO 5; 0 = unknown. */
size_t	h4HeaderLen(uint8_t indicator);
/* From a complete header (ACL LE16; ISO 14 bits LE; others 1 byte). */
size_t	h4PayloadLen(const uint8_t *hdr);
/*
 * 0 if hdr (hdrLen bytes, the start of a packet) holds a complete header of
 * a known indicator and header length + payload length == totalLen, else -1.
 */
int	h4FrameCheckHeader(const uint8_t *hdr, size_t hdrLen, size_t totalLen);
/* 0 if pkt is exactly one well-formed packet, else -1. */
int	h4FrameCheck(const uint8_t *pkt, size_t len);

#endif /* _H4FRAME_H_ */
