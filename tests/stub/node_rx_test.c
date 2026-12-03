/*
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 The freebsd-rpi-bt authors
 *
 * ng_h4_data.c, receive side ("tty" hook): bytes in any granularity are
 * framed into packets and delivered in order to "hook"; what cannot be
 * delivered is counted and freed.
 */

#include "nodetest.h"

static const uint8_t evt[] = { 0x04, 0x0e, 0x04, 0x01, 0x03, 0x0c, 0x00 };
static const uint8_t sco[] = { 0x03, 0x01, 0x00, 0x03, 0xaa, 0xbb, 0xcc };

/* Build an ACL packet with n payload bytes (a counting pattern). */
static size_t
makeAcl(uint8_t *out, size_t n)
{
	size_t i;

	out[0] = 0x02;
	out[1] = 0x01;
	out[2] = 0x20;
	out[3] = (uint8_t)(n & 0xff);
	out[4] = (uint8_t)(n >> 8);
	for (i = 0; i < n; i++)
		out[5 + i] = (uint8_t)(i * 7 + 1);
	return (5 + n);
}

/* One packet in one mbuf. */
static void
testOnePacket(void)
{
	struct fixture f;
	struct ngH4Stat st;
	struct mbuf *m;

	fixtureUp(&f, 1);
	CHECK_EQ(shimDeliver(f.tty, shimMbufChain(evt, sizeof(evt), 0)), 0);
	CHECK_EQ(f.hci->peer->recvCount, 1);
	CHECK_EQ(f.hci->peer->lastFlags, NG_QUEUE);
	m = f.hci->peer->recvHead;
	CHECK(m->m_len > 0 && m->m_len >= 3);	/* header in the first mbuf */
	CHECK(takeEquals(f.hci, evt, sizeof(evt)));
	getStat(f.node, &st);
	CHECK_EQ(st.bytesRecv, sizeof(evt));
	CHECK_EQ(st.pcktsRecv, 1);
	CHECK_EQ(f.hci->refs, 1);
	CHECK_EQ(f.tty->refs, 1);
	shimNodeRemove(f.node);
	endTest("one packet");
}

/* The tty delivers a byte per mbuf: three packets come out whole, in order. */
static void
testByteAtATime(void)
{
	static uint8_t acl[5 + 300], all[sizeof(evt) + sizeof(acl) + sizeof(sco)];
	struct fixture f;
	struct ngH4Stat st;
	size_t i, n, aclLen = makeAcl(acl, 300);
	int mode;

	memcpy(all, evt, sizeof(evt));
	memcpy(all + sizeof(evt), acl, aclLen);
	memcpy(all + sizeof(evt) + aclLen, sco, sizeof(sco));
	n = sizeof(evt) + aclLen + sizeof(sco);
	for (mode = 0; mode < 2; mode++) {
		fixtureUp(&f, mode);
		if (mode == 0) {	/* a separate rcvdata per byte */
			for (i = 0; i < n; i++)
				CHECK_EQ(shimDeliver(f.tty,
				    shimMbufChain(all + i, 1, 1)), 0);
		} else {		/* one chain of one-byte mbufs */
			CHECK_EQ(shimDeliver(f.tty, shimMbufChain(all, n, 1)), 0);
		}
		CHECK_EQ(f.hci->peer->recvCount, 3);
		CHECK(takeEquals(f.hci, evt, sizeof(evt)));
		CHECK(takeEquals(f.hci, acl, aclLen));
		CHECK(takeEquals(f.hci, sco, sizeof(sco)));
		CHECK(shimTake(f.hci) == NULL);
		getStat(f.node, &st);
		CHECK_EQ(st.bytesRecv, n);
		CHECK_EQ(st.pcktsRecv, 3);
		CHECK_EQ(st.dropsIn, 0);
		shimNodeRemove(f.node);
		endTest("byte at a time");
	}
}

/* Several packets in one piece, and a packet split across pieces. */
static void
testSplitAndMerged(void)
{
	uint8_t two[sizeof(evt) + sizeof(sco)];
	struct fixture f;

	fixtureUp(&f, 1);
	memcpy(two, evt, sizeof(evt));
	memcpy(two + sizeof(evt), sco, sizeof(sco));
	CHECK_EQ(shimDeliver(f.tty, shimMbufChain(two, sizeof(two), 0)), 0);
	CHECK(takeEquals(f.hci, evt, sizeof(evt)));
	CHECK(takeEquals(f.hci, sco, sizeof(sco)));
	CHECK_EQ(shimDeliver(f.tty, shimMbufChain(evt, 2, 0)), 0);
	CHECK(shimTake(f.hci) == NULL);
	CHECK_EQ(shimDeliver(f.tty, shimMbufChain(evt + 2, sizeof(evt) - 2, 0)), 0);
	CHECK(takeEquals(f.hci, evt, sizeof(evt)));
	shimNodeRemove(f.node);
	endTest("split and merged");
}

/* Garbage, unaccepted indicators and oversize packets keep the framing. */
static void
testResync(void)
{
	static uint8_t big[5 + 5000];
	const uint8_t junk[] = { 0x77, 0x00 };
	const uint8_t cmd[] = { 0x01, 0x03, 0x0c, 0x01, 0x00 };
	struct fixture f;
	struct ngH4Stat st;

	fixtureUp(&f, 1);
	CHECK_EQ(shimDeliver(f.tty, shimMbufChain(junk, 2, 0)), 0);
	CHECK_EQ(shimDeliver(f.tty, shimMbufChain(cmd, sizeof(cmd), 0)), 0);
	big[0] = 0x02;
	big[3] = 5000 & 0xff;
	big[4] = 5000 >> 8;
	CHECK_EQ(shimDeliver(f.tty, shimMbufChain(big, sizeof(big), 0)), 0);
	CHECK_EQ(shimDeliver(f.tty, shimMbufChain(evt, sizeof(evt), 0)), 0);
	CHECK(takeEquals(f.hci, evt, sizeof(evt)));
	CHECK(shimTake(f.hci) == NULL);
	getStat(f.node, &st);
	CHECK_EQ(st.badIndicator, 2);		/* 0x77 and the 0x00 */
	CHECK_EQ(st.skipped, 1);		/* the command packet */
	CHECK_EQ(st.oversize, 1);
	CHECK_EQ(st.pcktsRecv, 1);
	shimNodeRemove(f.node);
	endTest("resync");
}

/* A packet stalled for more than a second is dropped. */
static void
testIdle(void)
{
	struct fixture f;
	struct ngH4Stat st;

	fixtureUp(&f, 1);
	CHECK_EQ(shimDeliver(f.tty, shimMbufChain(evt, 2, 0)), 0);
	shim.nowMs += 1500;
	CHECK_EQ(shimDeliver(f.tty, shimMbufChain(evt, sizeof(evt), 0)), 0);
	CHECK(takeEquals(f.hci, evt, sizeof(evt)));
	getStat(f.node, &st);
	CHECK_EQ(st.idleResets, 1);
	shimNodeRemove(f.node);
	endTest("idle");
}

/* Nothing to deliver to, allocation failure, send failure: dropsIn. */
static void
testDrops(void)
{
	struct fixture f;
	struct ngH4Stat st;
	int err;

	fixtureUp(&f, 1);
	shim.failDevget = shim.nDevget + 1;
	CHECK_EQ(shimDeliver(f.tty, shimMbufChain(evt, sizeof(evt), 0)), 0);
	CHECK(shimTake(f.hci) == NULL);
	CHECK_EQ(shimDeliver(f.tty, shimMbufChain(sco, sizeof(sco), 0)), 0);
	CHECK(takeEquals(f.hci, sco, sizeof(sco)));
	f.hci->sendErr = ENOBUFS;
	CHECK_EQ(shimDeliver(f.tty, shimMbufChain(evt, sizeof(evt), 0)), 0);
	f.hci->sendErr = 0;
	getStat(f.node, &st);
	CHECK_EQ(st.dropsIn, 2);
	CHECK_EQ(st.pcktsRecv, 3);
	shimHookDisconnect(f.hci);		/* no "hook": count and drop */
	CHECK_EQ(shimDeliver(f.tty, shimMbufChain(evt, sizeof(evt), 0)), 0);
	getStat(f.node, &st);
	CHECK_EQ(st.dropsIn, 3);
	f.hci = shimHookNew(f.node, NG_H4_HOOK_HCI, &err);
	CHECK_EQ(shimDeliver(f.tty, shimMbufChain(evt, sizeof(evt), 0)), 0);
	CHECK(takeEquals(f.hci, evt, sizeof(evt)));
	shimNodeRemove(f.node);
	endTest("drops");
}

/* A partial packet does not survive losing and regaining the tty hook. */
static void
testTtyReset(void)
{
	struct fixture f;
	struct ngH4Stat st;
	int err;

	fixtureUp(&f, 1);
	CHECK_EQ(shimDeliver(f.tty, shimMbufChain(evt, 3, 0)), 0);
	shimHookDisconnect(f.tty);
	f.tty = shimHookNew(f.node, NG_H4_HOOK_TTY, &err);
	CHECK_EQ(err, 0);
	CHECK_EQ(shimHookConnect(f.tty), 0);
	CHECK_EQ(shimDeliver(f.tty, shimMbufChain(evt + 3, sizeof(evt) - 3, 0)), 0);
	CHECK(shimTake(f.hci) == NULL);
	getStat(f.node, &st);
	CHECK_EQ(st.pcktsRecv, 0);
	shimNodeRemove(f.node);
	endTest("tty reset");
}

/* Entry point of the receive tests. */
void
testNodeRx(void)
{

	testOnePacket();
	testByteAtATime();
	testSplitAndMerged();
	testResync();
	testIdle();
	testDrops();
	testTtyReset();
	nodeReport();
}
