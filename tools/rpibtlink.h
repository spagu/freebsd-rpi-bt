/*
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
 * THIS SOFTWARE IS PROVIDED BY THE AUTHOR AND CONTRIBUTORS ``AS IS'' AND
 * ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
 * IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE
 * ARE DISCLAIMED.  IN NO EVENT SHALL THE AUTHOR OR CONTRIBUTORS BE LIABLE
 * FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL
 * DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS
 * OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION)
 * HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT
 * LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY
 * OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF
 * SUCH DAMAGE.
 */

/*
 * The netgraph side of rpibtattach: the nodes, their names and their
 * teardown.  See rpibtlink.c for the graph and the order it is built in.
 */

#ifndef RPIBTLINK_H
#define RPIBTLINK_H

#include <sys/types.h>

#include <netgraph.h>

#define	LINK_TTY_SUFFIX	"tty"		/* the ng_tty node is named <node>tty */

/* Everything the link has built so far and that teardown must undo. */
struct rpiLink {
	const char	*node;			/* name of the h4 node */
	char		ttyNode[NG_NODESIZ];	/* name of the ng_tty node */
	int		cs;			/* control socket, -1 if none */
	int		h4Made, h4Named;	/* h4 node exists / carries its name */
	int		ttyMade, ttyNamed;	/* same for ng_tty */
	const char	*stage;			/* the failed stage, after an error */
};

/* Prepare l for node (the h4 node's name); nothing is built yet. */
void linkInit(struct rpiLink *l, const char *node);

/* Load ng_tty and ng_h4 if missing and open the control socket. */
int linkOpen(struct rpiLink *l);

/*
 * Build the graph and hand the tty descriptor ttyFd (of this process) to
 * ng_tty.  0 or an errno value, with l->stage naming the failed stage.
 */
int linkBuild(struct rpiLink *l, int ttyFd);

/* Undo whatever exists, ignoring errors, and close the control socket. */
void linkTeardown(struct rpiLink *l);

#endif /* RPIBTLINK_H */
