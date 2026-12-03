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
 * ng_h4 control messages: get_stat, reset_stat, reset, with ng_parse types
 * so that "ngctl msg <node>: get_stat" prints the fields.
 */

#include <sys/param.h>
#include <sys/systm.h>
#include <sys/kernel.h>
#include <sys/lock.h>
#include <sys/malloc.h>
#include <sys/mbuf.h>
#include <sys/mutex.h>
#include <netgraph/ng_message.h>
#include <netgraph/netgraph.h>
#include <netgraph/ng_parse.h>

#include "ng_h4.h"

static const struct ng_parse_struct_field ngH4StatFields[] = {
	{ "bytesRecv",		&ng_parse_uint32_type },
	{ "pcktsRecv",		&ng_parse_uint32_type },
	{ "bytesSent",		&ng_parse_uint32_type },
	{ "pcktsSent",		&ng_parse_uint32_type },
	{ "badIndicator",	&ng_parse_uint32_type },
	{ "oversize",		&ng_parse_uint32_type },
	{ "skipped",		&ng_parse_uint32_type },
	{ "idleResets",		&ng_parse_uint32_type },
	{ "dropsIn",		&ng_parse_uint32_type },
	{ "dropsOut",		&ng_parse_uint32_type },
	{ "errorsOut",		&ng_parse_uint32_type },
	{ NULL }
};

static const struct ng_parse_type ngH4StatType = {
	&ng_parse_struct_type,
	&ngH4StatFields
};

const struct ng_cmdlist ngH4CmdList[] = {
	{ NGM_H4_COOKIE, NGM_H4_GET_STAT, "get_stat", NULL, &ngH4StatType },
	{ NGM_H4_COOKIE, NGM_H4_RESET_STAT, "reset_stat", NULL, NULL },
	{ NGM_H4_COOKIE, NGM_H4_RESET, "reset", NULL, NULL },
	{ 0 }
};

/* Copy the counters, merging in those kept by the framer, into out. */
static void
statSnapshot(struct ngH4 *sc, struct ngH4Stat *out)
{
	mtx_lock(&sc->mtx);
	*out = sc->stat;
	out->bytesRecv = sc->frame.stats.bytes;
	out->pcktsRecv = sc->frame.stats.frames;
	out->badIndicator = sc->frame.stats.badIndicator;
	out->oversize = sc->frame.stats.oversize;
	out->skipped = sc->frame.stats.skipped;
	out->idleResets = sc->frame.stats.idleResets;
	mtx_unlock(&sc->mtx);
}

/* Handle one control message of our cookie; return an errno. */
static int
handleOwn(struct ngH4 *sc, struct ng_mesg *msg, struct ng_mesg **resp)
{
	switch (msg->header.cmd) {
	case NGM_H4_GET_STAT:
		NG_MKRESPONSE(*resp, msg, sizeof(struct ngH4Stat), M_NOWAIT);
		if (*resp == NULL)
			return (ENOMEM);
		statSnapshot(sc, (struct ngH4Stat *)(*resp)->data);
		return (0);
	case NGM_H4_RESET_STAT:
		mtx_lock(&sc->mtx);
		bzero(&sc->stat, sizeof(sc->stat));
		bzero(&sc->frame.stats, sizeof(sc->frame.stats));
		mtx_unlock(&sc->mtx);
		return (0);
	case NGM_H4_RESET:
		mtx_lock(&sc->mtx);
		h4FrameReset(&sc->frame);
		mtx_unlock(&sc->mtx);
		return (0);
	default:
		return (EINVAL);
	}
}

/* Receive a control message; generic ones are handled by netgraph itself. */
int
ngH4RcvMsg(node_p node, item_p item, hook_p lasthook)
{
	struct ngH4 *sc = NG_NODE_PRIVATE(node);
	struct ng_mesg *msg, *resp = NULL;
	int error;

	NGI_GET_MSG(item, msg);
	if (msg->header.typecookie == NGM_H4_COOKIE)
		error = handleOwn(sc, msg, &resp);
	else
		error = EINVAL;
	NG_RESPOND_MSG(error, node, item, resp);
	NG_FREE_MSG(msg);
	return (error);
}
