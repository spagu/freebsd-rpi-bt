/*
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 The freebsd-rpi-bt authors
 *
 * Kernel shim: netgraph objects (nodes, hooks, items, messages), the
 * function side of the NG_* macros, and the drivers of the tests.  See
 * kshim.h (what this proves).
 */

#include "kshimapi.h"


static struct ng_node *nodes[4];	/* nodes created, for removal */
static struct ng_hook *hooks[16];	/* ours; the peer is ->peer */
static struct ng_node peerNode;		/* what the far ends belong to */

/* Count a violation when a node is called into while a mutex is held. */
static void
checkNoLocks(void)
{

	if (shim.lockDepth != 0)
		shim.violations++;
}

/* NG_SEND_DATA: queue m on the peer of hook; errors free m like netgraph. */
int
shimSendData(hook_p hook, struct mbuf *m, int flags)
{
	hook_p peer = hook->peer;

	checkNoLocks();
	if (hook->sendErr != 0 || peer == NULL) {
		m_freem(m);
		return (hook->sendErr != 0 ? hook->sendErr : ENOTCONN);
	}
	if (peer->recvTail == NULL)
		peer->recvHead = m;
	else
		peer->recvTail->m_nextpkt = m;
	peer->recvTail = m;
	peer->recvCount++;
	peer->lastFlags = flags;
	return (0);
}

/* ng_rmnode_self: only counted; shimNodeRemove completes the removal. */
void
shimRmnodeSelf(node_p node)
{

	node->rmnodeCalls++;
	node->valid = 0;
}

/* A response message with len bytes of zeroed data, or NULL on injection. */
struct ng_mesg *
shimMkResponse(const struct ng_mesg *msg, size_t len, int how)
{
	struct ng_mesg *r;

	(void)how;
	if (shim.failResp)
		return (NULL);
	r = (calloc)(1, sizeof(*r) + len);
	r->header = msg->header;
	r->header.arglen = (uint32_t)len;
	shim.liveMsgs++;
	return (r);
}

/* Free an item and what it still holds. */
void
shimFreeItem(item_p item)
{

	if (item->m != NULL)
		m_freem(item->m);
	shimFreeMsg(item->msg);
	shim.liveItems--;
	(free)(item);
}

/* Free a message (NULL is fine). */
void
shimFreeMsg(struct ng_mesg *msg)
{

	if (msg == NULL)
		return;
	shim.liveMsgs--;
	(free)(msg);
}

/* NG_RESPOND_MSG: keep resp for the test, free the item. */
void
shimRespond(item_p item, struct ng_mesg *resp)
{

	if (resp != NULL) {
		shimFreeMsg(shim.lastResp);
		shim.lastResp = resp;
	}
	shimFreeItem(item);
}

/* Register a hook in the table; ours is index-found by node. */
static void
hookTrack(hook_p h)
{
	size_t i;

	for (i = 0; i < sizeof(hooks) / sizeof(hooks[0]); i++)
		if (hooks[i] == NULL) {
			hooks[i] = h;
			return;
		}
}

node_p
shimNodeNew(int *err)
{
	node_p node = (calloc)(1, sizeof(*node));
	size_t i;

	node->refs = 1;
	node->valid = 1;
	for (i = 0; i < sizeof(nodes) / sizeof(nodes[0]); i++)
		if (nodes[i] == NULL) {
			nodes[i] = node;
			break;
		}
	*err = shimNgType->constructor(node);
	return (node);
}

hook_p
shimHookNew(node_p node, const char *name, int *err)
{
	hook_p ours = (calloc)(1, sizeof(*ours));
	hook_p peer = (calloc)(1, sizeof(*peer));

	strncpy(ours->name, name, sizeof(ours->name) - 1);
	ours->node = node;
	ours->peer = peer;
	ours->refs = 1;
	peer->node = &peerNode;
	peer->peer = ours;
	peer->refs = 1;
	*err = shimNgType->newhook(node, ours, name);
	if (*err != 0) {
		(free)(ours);
		(free)(peer);
		return (NULL);
	}
	node->numhooks++;
	ours->connected = 1;
	hookTrack(ours);
	return (ours);
}

int
shimHookConnect(hook_p hook)
{

	return (shimNgType->connect(hook));
}

/* ng_destroy_hook: out of the list and counted down BEFORE the method. */
void
shimHookDisconnect(hook_p hook)
{

	if (!hook->connected)
		return;
	hook->connected = 0;
	hook->node->numhooks--;
	shimNgType->disconnect(hook);
}

/* Free a mbuf queue left on a hook. */
static void
dropQueue(hook_p h)
{
	struct mbuf *m;

	while ((m = h->recvHead) != NULL) {
		h->recvHead = m->m_nextpkt;
		m_freem(m);
	}
}

void
shimNodeRemove(node_p node)
{
	size_t i;

	node->valid = 0;
	for (i = 0; i < sizeof(hooks) / sizeof(hooks[0]); i++)
		if (hooks[i] != NULL && hooks[i]->node == node)
			shimHookDisconnect(hooks[i]);
	shimNgType->shutdown(node);
	for (i = 0; i < sizeof(hooks) / sizeof(hooks[0]); i++)
		if (hooks[i] != NULL && hooks[i]->node == node) {
			dropQueue(hooks[i]);
			dropQueue(hooks[i]->peer);
			(free)(hooks[i]->peer);
			(free)(hooks[i]);
			hooks[i] = NULL;
		}
	for (i = 0; i < sizeof(nodes) / sizeof(nodes[0]); i++)
		if (nodes[i] == node)
			nodes[i] = NULL;
	if (node->refs != 0)
		shim.violations++;
	(free)(node);
}

int
shimDeliver(hook_p hook, struct mbuf *m)
{
	item_p item = (calloc)(1, sizeof(*item));

	item->m = m;
	shim.liveItems++;
	return (shimNgType->rcvdata(hook, item));
}

struct mbuf *
shimTake(hook_p hook)
{
	hook_p peer = hook->peer;
	struct mbuf *m = peer->recvHead;

	if (m == NULL)
		return (NULL);
	peer->recvHead = m->m_nextpkt;
	if (peer->recvHead == NULL)
		peer->recvTail = NULL;
	m->m_nextpkt = NULL;
	return (m);
}

int
shimMessage(node_p node, uint32_t cookie, int cmd, const void *arg,
    size_t arglen, struct ng_mesg **resp)
{
	item_p item = (calloc)(1, sizeof(*item));
	struct ng_mesg *msg = (calloc)(1, sizeof(*msg) + arglen);
	int error;

	msg->header.typecookie = cookie;
	msg->header.cmd = (uint32_t)cmd;
	msg->header.arglen = (uint32_t)arglen;
	if (arglen > 0)
		memcpy(msg->data, arg, arglen);
	item->msg = msg;
	shim.liveItems++;
	shim.liveMsgs++;
	shim.lastResp = NULL;
	error = shimNgType->rcvmsg(node, item, NULL);
	*resp = shim.lastResp;
	shim.lastResp = NULL;
	return (error);
}
