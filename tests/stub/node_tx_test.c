/*
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 The freebsd-rpi-bt authors
 *
 * ng_h4_data.c, transmit side ("hook" hook): well-formed H4 packets go to
 * "tty" unchanged, anything else is refused and counted.
 */

#include "nodetest.h"

static const uint8_t cmdReset[] = { 0x01, 0x03, 0x0c, 0x00 };

/* A valid command, as one mbuf and as a chain with a byte per mbuf. */
static void
testValid(void)
{
	static uint8_t acl[5 + 1000];
	struct fixture f;
	struct ngH4Stat st;
	size_t i;

	fixtureUp(&f, 1);
	CHECK_EQ(shimDeliver(f.hci, shimMbufChain(cmdReset, sizeof(cmdReset), 0)), 0);
	CHECK_EQ(f.tty->peer->recvCount, 1);
	CHECK_EQ(f.tty->peer->lastFlags, NG_NOFLAGS);
	CHECK(takeEquals(f.tty, cmdReset, sizeof(cmdReset)));
	CHECK_EQ(shimDeliver(f.hci, shimMbufChain(cmdReset, sizeof(cmdReset), 1)), 0);
	CHECK(takeEquals(f.tty, cmdReset, sizeof(cmdReset)));
	acl[0] = 0x02;
	acl[3] = 1000 & 0xff;
	acl[4] = 1000 >> 8;
	for (i = 5; i < sizeof(acl); i++)
		acl[i] = (uint8_t)i;
	CHECK_EQ(shimDeliver(f.hci, shimMbufChain(acl, sizeof(acl), 1)), 0);
	CHECK(takeEquals(f.tty, acl, sizeof(acl)));
	getStat(f.node, &st);
	CHECK_EQ(st.pcktsSent, 3);
	CHECK_EQ(st.bytesSent, 2 * sizeof(cmdReset) + sizeof(acl));
	CHECK_EQ(st.errorsOut + st.dropsOut, 0);
	CHECK_EQ(f.tty->refs, 1);
	shimNodeRemove(f.node);
	endTest("tx valid");
}

/* Malformed packets: EINVAL, errorsOut, nothing reaches the tty. */
static void
testInvalid(void)
{
	static const uint8_t badInd[] = { 0x00, 0x03, 0x0c, 0x00 };
	static const uint8_t shortLen[] = { 0x01, 0x03, 0x0c, 0x01 };
	static const uint8_t longLen[] = { 0x01, 0x03, 0x0c, 0x00, 0x99 };
	static const uint8_t oneByte[] = { 0x01 };
	struct fixture f;
	struct ngH4Stat st;

	fixtureUp(&f, 0);
	CHECK_EQ(shimDeliver(f.hci, shimMbufChain(badInd, sizeof(badInd), 0)), EINVAL);
	CHECK_EQ(shimDeliver(f.hci, shimMbufChain(shortLen, sizeof(shortLen), 1)), EINVAL);
	CHECK_EQ(shimDeliver(f.hci, shimMbufChain(longLen, sizeof(longLen), 0)), EINVAL);
	CHECK_EQ(shimDeliver(f.hci, shimMbufChain(oneByte, sizeof(oneByte), 0)), EINVAL);
	CHECK_EQ(shimDeliver(f.hci, shimMbufChain(NULL, 0, 0)), EINVAL);
	CHECK(shimTake(f.tty) == NULL);
	getStat(f.node, &st);
	CHECK_EQ(st.errorsOut, 5);
	CHECK_EQ(st.pcktsSent + st.bytesSent + st.dropsOut, 0);
	shimNodeRemove(f.node);
	endTest("tx invalid");
}

/* No tty hook, or the tty queue full: dropsOut, the mbuf is freed. */
static void
testDrops(void)
{
	struct fixture f;
	struct ngH4Stat st;

	fixtureUp(&f, 1);
	f.tty->sendErr = ENOBUFS;		/* ng_tty's 50-mbuf queue */
	CHECK_EQ(shimDeliver(f.hci, shimMbufChain(cmdReset, sizeof(cmdReset), 0)),
	    ENOBUFS);
	f.tty->sendErr = 0;
	getStat(f.node, &st);
	CHECK_EQ(st.dropsOut, 1);
	CHECK_EQ(st.pcktsSent, 0);
	shimHookDisconnect(f.tty);
	CHECK_EQ(shimDeliver(f.hci, shimMbufChain(cmdReset, sizeof(cmdReset), 0)),
	    ENOTCONN);
	getStat(f.node, &st);
	CHECK_EQ(st.dropsOut, 2);
	CHECK_EQ(st.errorsOut, 0);
	CHECK_EQ(f.hci->refs, 1);
	shimNodeRemove(f.node);
	endTest("tx drops");
}

/* Entry point of the transmit tests. */
void
testNodeTx(void)
{

	testValid();
	testInvalid();
	testDrops();
	nodeReport();
}
