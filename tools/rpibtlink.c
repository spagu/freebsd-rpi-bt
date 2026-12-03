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
 * rpibtlink: the netgraph graph of rpibtattach.
 *
 * Node graph while running (ng_tty has exactly one hook, "hook"):
 *
 *     ng_tty "<node>tty" <--hook/tty--> h4 "<node>" <--"hook"--> (ng_hci)
 *
 * The h4 "hook" is left free for `service bluetooth start <node>`.  The
 * graph is built from h4 outwards, through a throw-away socket node that
 * sits on h4's "hook" only while this program sets up:
 *
 *   1. socket -- mkpeer h4 (socket hook "h4" on h4 "hook")
 *   2. name h4 <node>
 *   3. h4 -- mkpeer tty (h4 "tty" on ng_tty "hook"); name it <node>tty
 *   4. hot character -1 (every byte at once; the default 0 would hold
 *      bytes in ng_tty for ever, no flush timer)
 *   5. tcflush, then NGM_TTY_SET_TTY with our pid and descriptor: bytes
 *      flow only from here, so with h4 already hooked none is lost
 *   6. rmhook the socket from h4: "hook" is free, h4 keeps its tty hook
 *
 * ng_h4 survives step 6 because only the loss of "tty" (or of the last
 * hook) removes the node.  Teardown shuts ng_tty down first, by name
 * once named, then h4.
 */

#include <sys/param.h>
#include <sys/linker.h>
#include <sys/types.h>

#include <errno.h>
#include <netgraph.h>
#include <netgraph/ng_tty.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <termios.h>
#include <unistd.h>

#include "ng_h4.h"
#include "rpibtlink.h"

#define	SOCKET_HOOK	"h4"		/* hook name on the throw-away socket node */

/* Send a netgraph message to path; 0 or an errno value. */
static int
sendMsg(const struct rpiLink *l, const char *path, int cookie, int cmd,
    const void *arg, size_t len)
{

	return (NgSendMsg(l->cs, path, cookie, cmd, arg, len) < 0 ? errno : 0);
}

/* Load a kernel module unless it is there; EEXIST counts as loaded. */
static int
loadModule(const char *name)
{

	if (kldfind(name) >= 0)
		return (0);
	if (kldload(name) < 0 && errno != EEXIST)
		return (errno);
	return (0);
}

/* Path of the ng_tty node as far as it can be reached now. */
static void
ttyPathOf(const struct rpiLink *l, char *out, size_t size)
{

	if (l->ttyNamed)
		snprintf(out, size, "%s:", l->ttyNode);
	else	/* only asked once the h4 node is named */
		snprintf(out, size, "%s:%s", l->node, NG_H4_HOOK_TTY);
}

/* Path of the h4 node as far as it can be reached now. */
static void
h4PathOf(const struct rpiLink *l, char *out, size_t size)
{

	if (l->h4Named)
		snprintf(out, size, "%s:", l->node);
	else
		snprintf(out, size, "%s", SOCKET_HOOK);
}

/* Prepare l for node; nothing is built yet. */
void
linkInit(struct rpiLink *l, const char *node)
{

	memset(l, 0, sizeof(*l));
	l->node = node;
	l->cs = -1;
	l->stage = "";
	snprintf(l->ttyNode, sizeof(l->ttyNode), "%s%s", node, LINK_TTY_SUFFIX);
}

/* Load ng_tty and ng_h4 if missing and open the control socket. */
int
linkOpen(struct rpiLink *l)
{
	int error;

	l->stage = "load ng_tty";
	if ((error = loadModule("ng_tty")) != 0)
		return (error);
	l->stage = "load ng_h4";
	if ((error = loadModule("ng_h4")) != 0)
		return (error);
	l->stage = "netgraph socket";
	if (NgMkSockNode(NULL, &l->cs, NULL) < 0)
		return (errno);
	return (0);
}

/*
 * Undo everything built so far, ignoring errors (a node may be gone
 * already).  ng_tty goes first, while the path to it through h4 still
 * works; shutting it makes h4 drop its tty hook, and h4 is then shut down
 * explicitly in case it is still there.
 */
void
linkTeardown(struct rpiLink *l)
{
	char path[NG_PATHSIZ];

	if (l->cs < 0)
		return;
	if (l->ttyMade) {
		ttyPathOf(l, path, sizeof(path));
		(void)sendMsg(l, path, NGM_GENERIC_COOKIE, NGM_SHUTDOWN, NULL, 0);
	}
	if (l->h4Made) {
		h4PathOf(l, path, sizeof(path));
		(void)sendMsg(l, path, NGM_GENERIC_COOKIE, NGM_SHUTDOWN, NULL, 0);
	}
	close(l->cs);
	l->cs = -1;
}

/* Create a peer node of type on our hook; 0 or an errno value. */
static int
makePeer(const struct rpiLink *l, const char *path, const char *type,
    const char *ourHook, const char *peerHook)
{
	struct ngm_mkpeer mp;

	memset(&mp, 0, sizeof(mp));
	strlcpy(mp.type, type, sizeof(mp.type));
	strlcpy(mp.ourhook, ourHook, sizeof(mp.ourhook));
	strlcpy(mp.peerhook, peerHook, sizeof(mp.peerhook));
	return (sendMsg(l, path, NGM_GENERIC_COOKIE, NGM_MKPEER, &mp, sizeof(mp)));
}

/* Give the node at path a name; 0 or an errno value. */
static int
nameNode(const struct rpiLink *l, const char *path, const char *name)
{
	struct ngm_name nm;

	memset(&nm, 0, sizeof(nm));
	strlcpy(nm.name, name, sizeof(nm.name));
	return (sendMsg(l, path, NGM_GENERIC_COOKIE, NGM_NAME, &nm, sizeof(nm)));
}

/* Steps 1 to 3 of the header: the h4 node, then ng_tty behind it. */
static int
buildNodes(struct rpiLink *l)
{
	char path[NG_PATHSIZ];
	int error;

	l->stage = "make h4 node";
	if ((error = makePeer(l, ".", NG_H4_NODE_TYPE, SOCKET_HOOK,
	    NG_H4_HOOK_HCI)) != 0)
		return (error);
	l->h4Made = 1;
	l->stage = "name h4 node";
	if ((error = nameNode(l, SOCKET_HOOK, l->node)) != 0)
		return (error);
	l->h4Named = 1;
	l->stage = "make tty node";
	if ((error = makePeer(l, SOCKET_HOOK, NG_TTY_NODE_TYPE,
	    NG_H4_HOOK_TTY, NG_TTY_HOOK)) != 0)
		return (error);
	l->ttyMade = 1;
	l->stage = "name tty node";
	ttyPathOf(l, path, sizeof(path));
	if ((error = nameNode(l, path, l->ttyNode)) != 0)
		return (error);
	l->ttyNamed = 1;
	return (0);
}

/* Steps 4 to 6 of the header: hot character, the tty, release the socket. */
static int
buildTty(struct rpiLink *l, int ttyFd)
{
	struct ngm_rmhook rm;
	char path[NG_PATHSIZ];
	int hotChar = -1, ttyArg[2], error;

	ttyPathOf(l, path, sizeof(path));
	l->stage = "set hot character";
	if ((error = sendMsg(l, path, NGM_TTY_COOKIE, NGM_TTY_SET_HOTCHAR,
	    &hotChar, sizeof(hotChar))) != 0)
		return (error);
	tcflush(ttyFd, TCIFLUSH);	/* drop stale bytes; also unquenches */
	ttyArg[0] = (int)getpid();
	ttyArg[1] = ttyFd;
	l->stage = "hand tty to ng_tty";
	if ((error = sendMsg(l, path, NGM_TTY_COOKIE, NGM_TTY_SET_TTY, ttyArg,
	    sizeof(ttyArg))) != 0)
		return (error);
	memset(&rm, 0, sizeof(rm));
	strlcpy(rm.ourhook, SOCKET_HOOK, sizeof(rm.ourhook));
	l->stage = "release hci hook";
	return (sendMsg(l, ".", NGM_GENERIC_COOKIE, NGM_RMHOOK, &rm,
	    sizeof(rm)));
}

/* Build the whole graph, see the header comment. */
int
linkBuild(struct rpiLink *l, int ttyFd)
{
	int error;

	if ((error = buildNodes(l)) != 0)
		return (error);
	return (buildTty(l, ttyFd));
}
