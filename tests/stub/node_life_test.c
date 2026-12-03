/*
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 The freebsd-rpi-bt authors
 *
 * ng_h4.c: type structure, constructor, newhook, connect, disconnect and
 * shutdown, with the hooks coming and going in different orders.
 */

#include "nodetest.h"

extern const struct ng_cmdlist ngH4CmdList[];

/* The type structure the node registers. */
static void
testType(void)
{

	CHECK_STR(shimNgType->name, NG_H4_NODE_TYPE);
	CHECK_STR(shimNgType->name, "h4");
	CHECK_EQ(shimNgType->version, NG_ABI_VERSION);
	CHECK(shimNgType->cmdlist == ngH4CmdList);
	CHECK(shimNgType->constructor != NULL && shimNgType->shutdown != NULL);
	CHECK(shimNgType->newhook != NULL && shimNgType->connect != NULL);
	CHECK(shimNgType->rcvdata != NULL && shimNgType->rcvmsg != NULL);
	CHECK(shimNgType->disconnect != NULL);
	CHECK_EQ(NGM_H4_COOKIE, 1796256000);
}

/* Constructor and shutdown without any hook. */
static void
testCreate(void)
{
	int err;
	node_p node;

	shimReset();
	node = shimNodeNew(&err);
	CHECK_EQ(err, 0);
	CHECK(NG_NODE_PRIVATE(node) != NULL);
	shimNodeRemove(node);
	endTest("create/shutdown");
}

/* Only "tty" and "hook" are accepted, once each; the slot logic holds. */
static void
testNewHook(void)
{
	struct fixture f;
	struct ngH4Stat st;
	hook_p extra;
	int err;

	fixtureUp(&f, 1);
	CHECK(ngH4IsTtyHook(NG_NODE_PRIVATE(f.node), f.tty));
	CHECK(!ngH4IsTtyHook(NG_NODE_PRIVATE(f.node), f.hci));
	CHECK_EQ(f.node->numhooks, 2);
	extra = shimHookNew(f.node, "bogus", &err);
	CHECK(extra == NULL);
	CHECK_EQ(err, EINVAL);
	extra = shimHookNew(f.node, "TTY", &err);
	CHECK_EQ(err, EINVAL);
	extra = shimHookNew(f.node, NG_H4_HOOK_TTY, &err);
	CHECK(extra == NULL);
	CHECK_EQ(err, EISCONN);
	extra = shimHookNew(f.node, NG_H4_HOOK_HCI, &err);
	CHECK(extra == NULL);
	CHECK_EQ(err, EISCONN);
	CHECK_EQ(f.node->numhooks, 2);
	getStat(f.node, &st);		/* node still works */
	shimNodeRemove(f.node);
	endTest("newhook");
}

/* Queued delivery is forced the same way whichever hook connects first. */
static void
testConnect(void)
{
	struct fixture f;
	int order;

	for (order = 0; order < 2; order++) {
		fixtureUp(&f, order);
		CHECK_EQ(f.tty->forceQueue, 1);		/* our "tty" hook */
		CHECK_EQ(f.hci->peer->forceQueue, 1);	/* peer of "hook" */
		CHECK_EQ(f.hci->forceQueue, 0);
		CHECK_EQ(f.tty->peer->forceQueue, 0);
		shimNodeRemove(f.node);
		endTest("connect");
	}
}

/* Losing "hook" keeps the node; losing "tty" removes it. */
static void
testDisconnect(void)
{
	struct fixture f;
	struct ngH4Stat st;
	int err, order;

	for (order = 0; order < 2; order++) {
		fixtureUp(&f, order);
		shimHookDisconnect(f.hci);
		CHECK_EQ(f.node->rmnodeCalls, 0);
		CHECK(NG_NODE_IS_VALID(f.node));
		getStat(f.node, &st);
		/* "hook" can come back (service bluetooth start again). */
		f.hci = shimHookNew(f.node, NG_H4_HOOK_HCI, &err);
		CHECK_EQ(err, 0);
		CHECK_EQ(shimHookConnect(f.hci), 0);
		shimHookDisconnect(f.tty);
		CHECK_EQ(f.node->rmnodeCalls, 1);
		CHECK(!NG_NODE_IS_VALID(f.node));
		shimNodeRemove(f.node);
		CHECK_EQ(shim.violations, 0);
		endTest("disconnect hook, then tty");
	}
	/* "tty" first while "hook" is still there. */
	fixtureUp(&f, 1);
	shimHookDisconnect(f.tty);
	CHECK_EQ(f.node->rmnodeCalls, 1);
	shimNodeRemove(f.node);
	endTest("disconnect tty first");
	/* A node with only "hook" goes when that goes: no hooks remain. */
	shimReset();
	f.node = shimNodeNew(&err);
	f.hci = shimHookNew(f.node, NG_H4_HOOK_HCI, &err);
	shimHookDisconnect(f.hci);
	CHECK_EQ(f.node->numhooks, 0);
	CHECK_EQ(f.node->rmnodeCalls, 1);
	shimNodeRemove(f.node);
	endTest("last hook goes");
	/* Removal of a healthy node never asks for removal again. */
	fixtureUp(&f, 1);
	shimNodeRemove(f.node);
	endTest("shutdown with both hooks");
}

/* Entry point of the lifecycle tests. */
void
testNodeLife(void)
{

	testType();
	testCreate();
	testNewHook();
	testConnect();
	testDisconnect();
	nodeReport();
}
