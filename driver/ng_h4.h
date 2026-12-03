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
 * ng_h4: netgraph node between ng_tty ("tty" hook) and ng_hci ("hook").
 * Receive: bytes from the tty are framed into H4 packets.  Transmit: ng_hci
 * packets already start with the H4 indicator and go to the tty unchanged.
 */

#ifndef _NG_H4_H_
#define _NG_H4_H_

#include "h4frame.h"

#define NG_H4_NODE_TYPE	"h4"
#define NG_H4_VERSION	"0.1.0"
#define NGM_H4_COOKIE	1796256000

#define NG_H4_HOOK_TTY	"tty"		/* peer: ng_tty "hook" */
#define NG_H4_HOOK_HCI	"hook"		/* peer: ng_hci "drv" */

/* Control messages of NGM_H4_COOKIE. */
enum {
	NGM_H4_GET_STAT = 1,
	NGM_H4_RESET_STAT = 2,
	NGM_H4_RESET = 3
};

/* Reply of NGM_H4_GET_STAT. */
struct ngH4Stat {
	uint32_t bytesRecv, pcktsRecv, bytesSent, pcktsSent;
	uint32_t badIndicator, oversize, skipped, idleResets;
	uint32_t dropsIn, dropsOut, errorsOut;
};

#ifdef _KERNEL
#include <sys/lock.h>
#include <sys/mutex.h>
#include <netgraph/ng_message.h>
#include <netgraph/netgraph.h>

#define NG_H4_BUF_SIZE	(4096 + 5)	/* payload 4096 plus the longest header */
#define NG_H4_IDLE_MS	1000		/* a stalled partial packet is dropped */

/* Private data of one node; mtx protects everything below it. */
struct ngH4 {
	node_p node;
	hook_p ttyHook, hciHook;
	struct mtx mtx;
	struct h4Frame frame;
	struct ngH4Stat stat;		/* frame-derived fields filled on read */
	uint8_t buf[NG_H4_BUF_SIZE];
};

extern const struct ng_cmdlist ngH4CmdList[];
int ngH4RcvMsg(node_p node, item_p item, hook_p lasthook);	/* ng_h4_msg.c */
int ngH4RcvData(hook_p hook, item_p item);			/* ng_h4_data.c */
int ngH4IsTtyHook(struct ngH4 *sc, hook_p hook);		/* ng_h4.c */
#endif /* _KERNEL */

#endif /* _NG_H4_H_ */
