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
 * ng_h4: netgraph node type "h4".  Hook "tty" talks to ng_tty (one byte per
 * mbuf, delivered from the tty software-interrupt thread under the tty
 * mutex), hook "hook" talks to ng_hci's "drv" hook.  This file holds the
 * node type, its hooks and its life cycle; the data path is ng_h4_data.c
 * and the control messages are ng_h4_msg.c.  Nothing here sleeps.
 */

#include <sys/param.h>
#include <sys/systm.h>
#include <sys/kernel.h>
#include <sys/lock.h>
#include <sys/malloc.h>
#include <sys/mbuf.h>
#include <sys/module.h>
#include <sys/mutex.h>
#include <sys/time.h>
#include <netgraph/ng_message.h>
#include <netgraph/netgraph.h>

#include "ng_h4.h"

static ng_constructor_t	ngH4Constructor;
static ng_shutdown_t	ngH4Shutdown;
static ng_newhook_t	ngH4NewHook;
static ng_connect_t	ngH4Connect;
static ng_disconnect_t	ngH4Disconnect;

static struct ng_type typestruct = {
	.version =	NG_ABI_VERSION,
	.name =		NG_H4_NODE_TYPE,
	.constructor =	ngH4Constructor,
	.rcvmsg =	ngH4RcvMsg,
	.shutdown =	ngH4Shutdown,
	.newhook =	ngH4NewHook,
	.connect =	ngH4Connect,
	.rcvdata =	ngH4RcvData,
	.disconnect =	ngH4Disconnect,
	.cmdlist =	ngH4CmdList,
};
NETGRAPH_INIT(h4, &typestruct);
MODULE_VERSION(ng_h4, 1);
/* NETGRAPH_INIT already declares the dependency on netgraph. */

/* Create the private data; user-created nodes are allowed (ng_tty mkpeer). */
static int
ngH4Constructor(node_p node)
{
	struct ngH4 *sc;

	sc = malloc(sizeof(*sc), M_NETGRAPH, M_WAITOK | M_ZERO);
	sc->node = node;
	mtx_init(&sc->mtx, "ng_h4", NULL, MTX_DEF);
	h4FrameInit(&sc->frame, sc->buf, sizeof(sc->buf),
	    H4_ACCEPT(H4_IND_ACL) | H4_ACCEPT(H4_IND_SCO) |
	    H4_ACCEPT(H4_IND_EVT), NG_H4_IDLE_MS);
	NG_NODE_SET_PRIVATE(node, sc);
	return (0);
}

/* Free everything; the hooks are already gone when netgraph calls this. */
static int
ngH4Shutdown(node_p node)
{
	struct ngH4 *sc = NG_NODE_PRIVATE(node);

	NG_NODE_SET_PRIVATE(node, NULL);
	mtx_destroy(&sc->mtx);
	free(sc, M_NETGRAPH);
	NG_NODE_UNREF(node);
	return (0);
}

/* True if hook is this node's "tty" hook (decided by its private marker). */
int
ngH4IsTtyHook(struct ngH4 *sc, hook_p hook)
{
	return (NG_HOOK_PRIVATE(hook) == &sc->ttyHook);
}

/* Accept one "tty" and one "hook" hook, by name. */
static int
ngH4NewHook(node_p node, hook_p hook, const char *name)
{
	struct ngH4 *sc = NG_NODE_PRIVATE(node);
	hook_p *slot;

	if (strcmp(name, NG_H4_HOOK_TTY) == 0)
		slot = &sc->ttyHook;
	else if (strcmp(name, NG_H4_HOOK_HCI) == 0)
		slot = &sc->hciHook;
	else
		return (EINVAL);
	mtx_lock(&sc->mtx);
	if (*slot != NULL) {
		mtx_unlock(&sc->mtx);
		return (EISCONN);
	}
	*slot = hook;
	mtx_unlock(&sc->mtx);
	NG_HOOK_SET_PRIVATE(hook, slot);
	return (0);
}

/*
 * Force queued delivery: to our "tty" hook (ng_tty sends under the tty
 * mutex) and to the peer of "hook" (ng_hci's "drv", as ng_ubt does; any
 * other peer, such as a socket hook, merely gets queued delivery too).
 * Either hook may connect first.
 */
static int
ngH4Connect(hook_p hook)
{
	struct ngH4 *sc = NG_NODE_PRIVATE(NG_HOOK_NODE(hook));

	if (ngH4IsTtyHook(sc, hook))
		NG_HOOK_FORCE_QUEUE(hook);
	else
		NG_HOOK_FORCE_QUEUE(NG_HOOK_PEER(hook));
	return (0);
}

/*
 * Clear the hook pointer.  Losing "tty" ends the node; losing "hook"
 * alone does not (rpibtattach removes its socket hook this way), only
 * losing the last hook does.
 */
static int
ngH4Disconnect(hook_p hook)
{
	node_p node = NG_HOOK_NODE(hook);
	struct ngH4 *sc = NG_NODE_PRIVATE(node);
	int wasTty = ngH4IsTtyHook(sc, hook);

	mtx_lock(&sc->mtx);
	if (wasTty) {
		sc->ttyHook = NULL;
		h4FrameReset(&sc->frame);
	} else
		sc->hciHook = NULL;
	mtx_unlock(&sc->mtx);
	if ((wasTty || NG_NODE_NUMHOOKS(node) == 0) && NG_NODE_IS_VALID(node))
		ng_rmnode_self(node);
	return (0);
}

