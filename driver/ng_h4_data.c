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
 * ng_h4 data path.  Receive ("tty" hook): bytes are framed into H4 packets
 * under the node mutex and the packets are sent to ng_hci after it is
 * dropped, in arrival order.  Transmit ("hook"): ng_hci packets already
 * start with the indicator and go to the tty unchanged once validated.
 * Hooks are used outside the mutex only through counted references, so a
 * disconnect cannot free one that is being sent to.
 */

#include <sys/param.h>
#include <sys/systm.h>
#include <sys/kernel.h>
#include <sys/lock.h>
#include <sys/malloc.h>
#include <sys/mbuf.h>
#include <sys/mutex.h>
#include <sys/time.h>
#include <netgraph/ng_message.h>
#include <netgraph/netgraph.h>

#include "ng_h4.h"

/*
 * Context of one receive run, valid while sc->mtx is held: packets that
 * the framer completes are chained (m_nextpkt, in arrival order) and are
 * sent only after the mutex is dropped.
 */
struct rxCtx {
	struct ngH4 *sc;
	int haveHci;			/* a "hook" peer exists: build packets */
	struct mbuf *head, *tail;
};

/* Add n to a counter under the node mutex. */
static void
statAdd(struct ngH4 *sc, uint32_t *counter, uint32_t n)
{
	mtx_lock(&sc->mtx);
	*counter += n;
	mtx_unlock(&sc->mtx);
}

/*
 * Take a counted reference on a hook slot's current value (NULL if none),
 * so that the hook cannot be freed while we send to it unlocked.
 */
static hook_p
hookGet(struct ngH4 *sc, hook_p *slot)
{
	hook_p hook;

	mtx_lock(&sc->mtx);
	hook = *slot;
	if (hook != NULL)
		NG_HOOK_REF(hook);
	mtx_unlock(&sc->mtx);
	return (hook);
}

/* Framer sink: one packet becomes one mbuf on the context's chain. */
static void
rxSink(void *arg, const uint8_t *pkt, size_t len)
{
	struct rxCtx *ctx = arg;
	struct mbuf *m;

	if (!ctx->haveHci ||
	    (m = m_devget((char *)(uintptr_t)pkt, len, 0, NULL, NULL)) == NULL) {
		ctx->sc->stat.dropsIn++;
		return;
	}
	if (ctx->tail == NULL)
		ctx->head = m;
	else
		ctx->tail->m_nextpkt = m;
	ctx->tail = m;
}

/* Send the chained packets to hci in order; consumes the chain. */
static void
rxFlush(struct ngH4 *sc, hook_p hci, struct mbuf *head)
{
	struct mbuf *m;
	int error;

	while ((m = head) != NULL) {
		head = m->m_nextpkt;
		m->m_nextpkt = NULL;
		NG_SEND_DATA_FLAGS(error, hci, m, NG_QUEUE);
		if (error != 0)
			statAdd(sc, &sc->stat.dropsIn, 1);
	}
}

/*
 * Receive bytes from ng_tty; the framer runs under the mutex, the packets
 * are sent after it is dropped, in arrival order.  Consumes the mbuf.
 */
static void
rxFromTty(struct ngH4 *sc, struct mbuf *m)
{
	struct rxCtx ctx = { sc, 0, NULL, NULL };
	struct mbuf *n;
	hook_p hci;
	uint64_t nowMs = (uint64_t)(getsbinuptime() / SBT_1MS);

	mtx_lock(&sc->mtx);
	hci = sc->hciHook;
	if (hci != NULL)
		NG_HOOK_REF(hci);
	ctx.haveHci = hci != NULL;
	for (n = m; n != NULL; n = n->m_next)
		h4FrameFeed(&sc->frame, mtod(n, const uint8_t *), n->m_len,
		    nowMs, rxSink, &ctx);
	mtx_unlock(&sc->mtx);
	NG_FREE_M(m);
	if (hci != NULL) {
		rxFlush(sc, hci, ctx.head);
		NG_HOOK_UNREF(hci);
	}
}

/* True if m is exactly one well-formed H4 packet (header read via copy). */
static int
txValid(struct mbuf *m)
{
	uint8_t hdr[H4_HDR_MAX] = { 0, 0, 0, 0, 0 };
	size_t len = (size_t)m->m_pkthdr.len;
	size_t have = len < sizeof(hdr) ? len : sizeof(hdr);

	m_copydata(m, 0, have, hdr);
	return (h4FrameCheckHeader(hdr, have, len) == 0);
}

/* Send an ng_hci packet to the tty unchanged, after validating it. */
static int
txToTty(struct ngH4 *sc, struct mbuf *m)
{
	uint32_t len = (uint32_t)m->m_pkthdr.len;
	hook_p tty;
	int error;

	if (!txValid(m)) {
		statAdd(sc, &sc->stat.errorsOut, 1);
		NG_FREE_M(m);
		return (EINVAL);
	}
	tty = hookGet(sc, &sc->ttyHook);
	if (tty == NULL) {
		statAdd(sc, &sc->stat.dropsOut, 1);
		NG_FREE_M(m);
		return (ENOTCONN);
	}
	NG_SEND_DATA_ONLY(error, tty, m);
	NG_HOOK_UNREF(tty);
	if (error != 0)
		statAdd(sc, &sc->stat.dropsOut, 1);
	else {
		statAdd(sc, &sc->stat.pcktsSent, 1);
		statAdd(sc, &sc->stat.bytesSent, len);
	}
	return (error);
}

/* Data from either hook: "tty" is receive, "hook" is transmit. */
int
ngH4RcvData(hook_p hook, item_p item)
{
	struct ngH4 *sc = NG_NODE_PRIVATE(NG_HOOK_NODE(hook));
	struct mbuf *m;

	NGI_GET_M(item, m);
	NG_FREE_ITEM(item);
	if (ngH4IsTtyHook(sc, hook)) {
		rxFromTty(sc, m);
		return (0);
	}
	return (txToTty(sc, m));
}
