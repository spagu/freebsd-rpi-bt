/*
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 The freebsd-rpi-bt authors
 *
 * Host stand-in for FreeBSD's <netgraph/ng_tty.h> (sys/netgraph/ng_tty.h).
 */

#ifndef _NETGRAPH_NG_TTY_H_
#define _NETGRAPH_NG_TTY_H_

#define NG_TTY_NODE_TYPE	"tty"
#define NGM_TTY_COOKIE		1226109660
#define NG_TTY_HOOK		"hook"

enum {
	NGM_TTY_GET_HOTCHAR = 1,
	NGM_TTY_SET_HOTCHAR,
	NGM_TTY_SET_TTY
};

#endif
