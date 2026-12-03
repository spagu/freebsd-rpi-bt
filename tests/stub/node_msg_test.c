/*
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 The freebsd-rpi-bt authors
 *
 * ng_h4_msg.c: the command list and get_stat, reset_stat and reset.
 */

#include "nodetest.h"

extern const struct ng_cmdlist ngH4CmdList[];

static const uint8_t evtOk[] = { 0x04, 0x0e, 0x04, 0x01, 0x03, 0x0c, 0x00 };

/* The command list ngctl uses to print the reply. */
static void
testCmdList(void)
{
	const struct ng_cmdlist *c = ngH4CmdList;
	const struct ng_parse_struct_field *fields;
	int n;

	CHECK_STR(c[0].name, "get_stat");
	CHECK_EQ(c[0].cmd, NGM_H4_GET_STAT);
	CHECK_EQ(c[0].cookie, NGM_H4_COOKIE);
	CHECK(c[0].mesgType == NULL && c[0].respType != NULL);
	CHECK_STR(c[1].name, "reset_stat");
	CHECK_EQ(c[1].cmd, NGM_H4_RESET_STAT);
	CHECK_STR(c[2].name, "reset");
	CHECK_EQ(c[2].cmd, NGM_H4_RESET);
	CHECK_EQ(c[3].cookie, 0);
	CHECK(c[0].respType->supertype == &ng_parse_struct_type);
	fields = c[0].respType->info;
	for (n = 0; fields[n].name != NULL; n++)
		CHECK(fields[n].type == &ng_parse_uint32_type);
	CHECK_EQ(n, (int)(sizeof(struct ngH4Stat) / sizeof(uint32_t)));
	CHECK_STR(fields[0].name, "bytesRecv");
	CHECK_STR(fields[n - 1].name, "errorsOut");
}

/* Counters from the framer and from the node, then reset_stat. */
static void
testStats(void)
{
	struct fixture f;
	struct ngH4Stat st;
	struct ng_mesg *resp;

	fixtureUp(&f, 1);
	getStat(f.node, &st);
	CHECK_EQ(st.bytesRecv + st.pcktsRecv + st.dropsIn + st.errorsOut, 0);
	CHECK_EQ(shimDeliver(f.tty, shimMbufChain(evtOk, sizeof(evtOk), 0)), 0);
	getStat(f.node, &st);
	CHECK_EQ(st.bytesRecv, sizeof(evtOk));
	CHECK_EQ(st.pcktsRecv, 1);
	f.hci->sendErr = ENOBUFS;
	CHECK_EQ(shimDeliver(f.tty, shimMbufChain(evtOk, sizeof(evtOk), 0)), 0);
	f.hci->sendErr = 0;
	CHECK_EQ(shimDeliver(f.hci, shimMbufChain((const uint8_t *)"\x00", 1, 0)),
	    EINVAL);
	getStat(f.node, &st);
	CHECK_EQ(st.dropsIn, 1);
	CHECK_EQ(st.errorsOut, 1);
	CHECK_EQ(shimMessage(f.node, NGM_H4_COOKIE, NGM_H4_RESET_STAT, NULL, 0,
	    &resp), 0);
	CHECK(resp == NULL);
	getStat(f.node, &st);
	CHECK_EQ(st.bytesRecv + st.pcktsRecv + st.dropsIn + st.errorsOut, 0);
	CHECK(takeEquals(f.hci, evtOk, sizeof(evtOk)));
	shimNodeRemove(f.node);
	endTest("stats");
}

/* reset: a half packet is forgotten, the next packet is framed afresh. */
static void
testReset(void)
{
	struct fixture f;
	struct ng_mesg *resp;
	struct ngH4Stat st;

	fixtureUp(&f, 0);
	CHECK_EQ(shimDeliver(f.tty, shimMbufChain(evtOk, 4, 0)), 0);
	CHECK_EQ(shimMessage(f.node, NGM_H4_COOKIE, NGM_H4_RESET, NULL, 0,
	    &resp), 0);
	CHECK(resp == NULL);
	CHECK_EQ(shimDeliver(f.tty, shimMbufChain(evtOk, sizeof(evtOk), 0)), 0);
	CHECK(takeEquals(f.hci, evtOk, sizeof(evtOk)));
	CHECK(shimTake(f.hci) == NULL);
	getStat(f.node, &st);
	CHECK_EQ(st.pcktsRecv, 1);
	shimNodeRemove(f.node);
	endTest("reset");
}

/* Messages the node does not know, and allocation failure. */
static void
testBadMessages(void)
{
	struct fixture f;
	struct ng_mesg *resp = NULL;

	fixtureUp(&f, 1);
	CHECK_EQ(shimMessage(f.node, NGM_H4_COOKIE, 99, NULL, 0, &resp), EINVAL);
	CHECK(resp == NULL);
	CHECK_EQ(shimMessage(f.node, 12345, NGM_H4_GET_STAT, NULL, 0, &resp),
	    EINVAL);
	CHECK(resp == NULL);
	shim.failResp = 1;
	CHECK_EQ(shimMessage(f.node, NGM_H4_COOKIE, NGM_H4_GET_STAT, NULL, 0,
	    &resp), ENOMEM);
	CHECK(resp == NULL);
	shimNodeRemove(f.node);
	endTest("bad messages");
}

/* Entry point of the message tests. */
void
testNodeMsg(void)
{

	testCmdList();
	testStats();
	testReset();
	testBadMessages();
	nodeReport();
}
