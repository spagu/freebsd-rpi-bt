/*
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 The freebsd-rpi-bt authors
 *
 * Host stand-in for FreeBSD's <netgraph.h> and netgraph/ng_message.h: the
 * sizes, cookies, command numbers and structures of the generic messages
 * (values of FreeBSD 15.1 sys/netgraph/ng_message.h), and the two libnetgraph
 * calls rpibtlink.c uses.
 */

#ifndef _NETGRAPH_H_
#define _NETGRAPH_H_

#include <stddef.h>

#define NG_TYPESIZ		32
#define NG_HOOKSIZ		32
#define NG_NODESIZ		32
#define NG_PATHSIZ		512

#define NGM_GENERIC_COOKIE	1137070366
enum {
	NGM_SHUTDOWN	= 1,
	NGM_MKPEER	= 2,
	NGM_CONNECT	= 3,
	NGM_NAME	= 4,
	NGM_RMHOOK	= 5
};

struct ngm_mkpeer {
	char	type[NG_TYPESIZ];
	char	ourhook[NG_HOOKSIZ];
	char	peerhook[NG_HOOKSIZ];
};
struct ngm_name {
	char	name[NG_NODESIZ];
};
struct ngm_rmhook {
	char	ourhook[NG_HOOKSIZ];
};

int NgMkSockNode(const char *, int *, int *);
int NgSendMsg(int, const char *, int, int, const void *, size_t);

#endif
