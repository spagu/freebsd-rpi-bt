/*
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 The freebsd-rpi-bt authors
 *
 * Kernel shim for the host tests of driver/ng_h4*.c.  THIS SHIM PROVES
 * LOGIC, NOT KERNEL CORRECTNESS: it models the few <sys/...> and
 * <netgraph/...> interfaces the node uses as simply as possible (mbufs
 * backed by malloc, mutexes that only count, NG_* macros that record) and
 * says nothing about real mbuf layout, locking rules, netgraph queueing,
 * item refcounts, ABI or the C compiler flags of a kernel build.  Layout
 * and prototypes follow FreeBSD 15.1 only as far as the node touches them.
 *
 * Every sys/ and netgraph/ header of this directory includes this file.
 * Include the C library headers BEFORE it: it redefines malloc() and
 * free() with the kernel signatures (the shim itself uses (malloc)()).
 */

#ifndef KSHIM_H
#define KSHIM_H

#include <errno.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

/* ---- time, malloc, mutex ------------------------------------------------ */
typedef int64_t sbintime_t;
#define SBT_1MS		(((sbintime_t)1 << 32) / 1000)
sbintime_t getsbinuptime(void);

struct malloc_type { int dummy; };
extern struct malloc_type M_NETGRAPH[1];
#define M_NOWAIT	0x0001
#define M_WAITOK	0x0002
#define M_ZERO		0x0100
void *shimMalloc(size_t size, struct malloc_type *type, int flags);
void shimFree(void *p, struct malloc_type *type);
#define malloc(size, type, flags)	shimMalloc((size), (type), (flags))
#define free(p, type)			shimFree((p), (type))

struct mtx { int locked; };
#define MTX_DEF		0
void mtx_init(struct mtx *m, const char *name, const char *type, int opts);
void mtx_lock(struct mtx *m);
void mtx_unlock(struct mtx *m);
void mtx_destroy(struct mtx *m);

#define MODULE_VERSION(name, version)
#define NETGRAPH_INIT(name, type)	const struct ng_type *shimNgType = (type)

/* ---- mbuf -------------------------------------------------------------- */
#define SHIM_MBUF_DATA	128	/* data bytes per mbuf: long packets chain */
struct pkthdr { int len; };
struct mbuf {
	struct mbuf	*m_next, *m_nextpkt;
	char		*m_data;
	int		m_len;
	struct pkthdr	m_pkthdr;	/* valid in the first mbuf of a chain */
	char		m_buf[SHIM_MBUF_DATA];
};
#define mtod(m, t)	((t)(void *)(m)->m_data)
struct mbuf *m_devget(char *buf, int len, int offset, void *ifp, void *copy);
void m_copydata(const struct mbuf *m, int off, int len, void *buf);
void m_freem(struct mbuf *m);

/* ---- netgraph ---------------------------------------------------------- */
#define NG_ABI_VERSION	12
#define NG_NOFLAGS	0
#define NG_QUEUE	0x04
struct ng_hook; struct ng_node; struct ng_item;
typedef struct ng_item *item_p;
typedef struct ng_node *node_p;
typedef struct ng_hook *hook_p;
typedef int ng_constructor_t(node_p node);
typedef int ng_shutdown_t(node_p node);
typedef int ng_newhook_t(node_p node, hook_p hook, const char *name);
typedef int ng_connect_t(hook_p hook);
typedef int ng_rcvdata_t(hook_p hook, item_p item);
typedef int ng_rcvmsg_t(node_p node, item_p item, hook_p lasthook);
typedef int ng_disconnect_t(hook_p hook);

struct ng_parse_type {
	const struct ng_parse_type *supertype;
	const void *info;
};
struct ng_parse_struct_field {
	const char *name;
	const struct ng_parse_type *type;
};
extern const struct ng_parse_type ng_parse_struct_type, ng_parse_uint32_type;

struct ng_cmdlist {
	uint32_t cookie;
	int cmd;
	const char *name;
	const struct ng_parse_type *mesgType, *respType;
};
struct ng_msghdr { uint32_t typecookie, cmd, arglen; };
struct ng_mesg { struct ng_msghdr header; char data[]; };

struct ng_type {
	uint32_t version;
	const char *name;
	ng_constructor_t *constructor;
	ng_rcvmsg_t *rcvmsg;
	ng_shutdown_t *shutdown;
	ng_newhook_t *newhook;
	ng_connect_t *connect;
	ng_rcvdata_t *rcvdata;
	ng_disconnect_t *disconnect;
	const struct ng_cmdlist *cmdlist;
};
extern const struct ng_type *shimNgType;

struct ng_node {
	void *priv;
	int refs, numhooks, valid, rmnodeCalls;
};
struct ng_hook {
	char name[32];
	node_p node;
	hook_p peer;			/* the other side; delivery target */
	void *priv;
	int refs, forceQueue, connected;
	int sendErr;			/* errno NG_SEND_DATA reports, 0 = ok */
	struct mbuf *recvHead, *recvTail;	/* what the peer was sent */
	int recvCount, lastFlags;
};
struct ng_item { struct mbuf *m; struct ng_mesg *msg; };

int shimSendData(hook_p hook, struct mbuf *m, int flags);
void shimRmnodeSelf(node_p node);
struct ng_mesg *shimMkResponse(const struct ng_mesg *msg, size_t len, int how);
void shimRespond(item_p item, struct ng_mesg *resp);
void shimFreeItem(item_p item);
void shimFreeMsg(struct ng_mesg *msg);

#define NG_NODE_PRIVATE(n)		((n)->priv)
#define NG_NODE_SET_PRIVATE(n, p)	((n)->priv = (p))
#define NG_NODE_UNREF(n)		((n)->refs--)
#define NG_NODE_NUMHOOKS(n)		((n)->numhooks)
#define NG_NODE_IS_VALID(n)		((n)->valid)
#define ng_rmnode_self(n)		shimRmnodeSelf(n)
#define NG_HOOK_NODE(h)			((h)->node)
#define NG_HOOK_PEER(h)			((h)->peer)
#define NG_HOOK_PRIVATE(h)		((h)->priv)
#define NG_HOOK_SET_PRIVATE(h, p)	((h)->priv = (p))
#define NG_HOOK_FORCE_QUEUE(h)		((h)->forceQueue = 1)
#define NG_HOOK_REF(h)			((h)->refs++)
#define NG_HOOK_UNREF(h)		((h)->refs--)
#define NG_FREE_M(m)			do { if (m) { m_freem(m); (m) = NULL; } } while (0)
#define NGI_GET_M(i, m)			do { (m) = (i)->m; (i)->m = NULL; } while (0)
#define NGI_GET_MSG(i, m)		do { (m) = (i)->msg; (i)->msg = NULL; } while (0)
#define NG_FREE_ITEM(i)			shimFreeItem(i)
#define NG_FREE_MSG(m)			do { shimFreeMsg(m); (m) = NULL; } while (0)
#define NG_SEND_DATA_FLAGS(error, hook, m, flags) 	do { (error) = shimSendData((hook), (m), (flags)); (m) = NULL; } while (0)
#define NG_SEND_DATA_ONLY(error, hook, m) 	NG_SEND_DATA_FLAGS(error, hook, m, NG_NOFLAGS)
#define NG_MKRESPONSE(rsp, msg, len, how) 	((rsp) = shimMkResponse((msg), (len), (how)))
#define NG_RESPOND_MSG(error, here, item, resp) 	do { shimRespond((item), (resp)); (item) = NULL; (void)(error); } while (0)

#endif /* KSHIM_H */
