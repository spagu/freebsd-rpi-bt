/*
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 The freebsd-rpi-bt authors
 *
 * Test-facing side of the kernel shim (see kshim.h for what it does and
 * does not prove): counters, failure injection, and helpers that drive a
 * node the way netgraph does (create, newhook, connect, data, messages,
 * disconnect, removal).
 */

#ifndef KSHIMAPI_H
#define KSHIMAPI_H

#include "kshim.h"

/* Counters of live objects (leaks) and rule violations, failure injection. */
struct shimState {
	int liveAlloc, liveMbufs, liveItems, liveMsgs;
	int lockDepth;		/* mutexes held right now */
	int violations;		/* double lock, send under lock, bad copy, ... */
	int nDevget, failDevget;	/* the Nth m_devget fails (1-based) */
	int failResp;		/* NG_MKRESPONSE fails */
	int64_t nowMs;		/* what getsbinuptime reports */
	struct ng_mesg *lastResp;	/* last response sent, owned by the shim */
};
extern struct shimState shim;

/* Reset counters and injection (objects still alive stay counted). */
void shimReset(void);
/* Zero when nothing leaked and nothing was violated; prints the culprit. */
int shimLeaks(const char *what);

/* An mbuf chain of len bytes, chunk bytes per mbuf (1 = a byte each). */
struct mbuf *shimMbufChain(const uint8_t *data, size_t len, size_t chunk);
/* Copy a chain out; returns its length. */
size_t shimMbufBytes(const struct mbuf *m, uint8_t *out, size_t size);

/* Create a node of the type under test; *err = constructor result. */
node_p shimNodeNew(int *err);
/* Create hook name (and its peer) on node; NULL and *err on refusal. */
hook_p shimHookNew(node_p node, const char *name, int *err);
/* Run the connect method of the node type on hook. */
int shimHookConnect(hook_p hook);
/* Disconnect hook the way ng_destroy_hook does. */
void shimHookDisconnect(hook_p hook);
/* Finish a node's removal (disconnect all, shutdown) and free everything. */
void shimNodeRemove(node_p node);
/* Hand m to the node on hook (as the peer would); the rcvdata result. */
int shimDeliver(hook_p hook, struct mbuf *m);
/* Take the oldest mbuf the node sent out of hook, or NULL. */
struct mbuf *shimTake(hook_p hook);
/* Send a control message; *resp = the reply or NULL; the rcvmsg result. */
int shimMessage(node_p node, uint32_t cookie, int cmd, const void *arg,
    size_t arglen, struct ng_mesg **resp);

#endif /* KSHIMAPI_H */
