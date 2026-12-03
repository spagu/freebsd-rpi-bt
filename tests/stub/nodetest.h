/*
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 The freebsd-rpi-bt authors
 *
 * Fixture and helpers of the ng_h4 node tests.  The kernel shim behind
 * them proves the node's logic, not kernel correctness (kern/kshim.h).
 */

#ifndef NODETEST_H
#define NODETEST_H

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../testlib.h"
#include "kern/kshimapi.h"
#include "ng_h4.h"

/* A node with its two hooks. */
struct fixture {
	node_p	node;
	hook_p	tty, hci;
};

/* Counters of this file go to the program totals (testlib is per file). */
extern int nodeTotalAsserts, nodeTotalFails;

/* Move this file's counters into the program totals. */
static inline void
nodeReport(void)
{

	nodeTotalAsserts += testAsserts;
	nodeTotalFails += testFails;
	testAsserts = testFails = 0;
}

/* End of one test: the shim must see no leak and no violation. */
static inline void
endTest(const char *name)
{

	testAsserts++;
	if (shimLeaks(name) != 0)
		testFails++;
	shimReset();
}

/* Node plus both hooks, connected in the given order. */
static inline void
fixtureUp(struct fixture *f, int ttyFirst)
{
	int err;

	shimReset();
	f->node = shimNodeNew(&err);
	CHECK_EQ(err, 0);
	if (ttyFirst) {
		f->tty = shimHookNew(f->node, NG_H4_HOOK_TTY, &err);
		CHECK_EQ(err, 0);
		f->hci = shimHookNew(f->node, NG_H4_HOOK_HCI, &err);
	} else {
		f->hci = shimHookNew(f->node, NG_H4_HOOK_HCI, &err);
		CHECK_EQ(err, 0);
		f->tty = shimHookNew(f->node, NG_H4_HOOK_TTY, &err);
	}
	CHECK_EQ(err, 0);
	if (ttyFirst) {
		CHECK_EQ(shimHookConnect(f->tty), 0);
		CHECK_EQ(shimHookConnect(f->hci), 0);
	} else {
		CHECK_EQ(shimHookConnect(f->hci), 0);
		CHECK_EQ(shimHookConnect(f->tty), 0);
	}
}

/* Read the counters through get_stat. */
static inline void
getStat(node_p node, struct ngH4Stat *st)
{
	struct ng_mesg *resp = NULL;

	CHECK_EQ(shimMessage(node, NGM_H4_COOKIE, NGM_H4_GET_STAT, NULL, 0,
	    &resp), 0);
	CHECK(resp != NULL);
	if (resp == NULL) {
		memset(st, 0, sizeof(*st));
		return;
	}
	CHECK_EQ(resp->header.arglen, sizeof(*st));
	memcpy(st, resp->data, sizeof(*st));
	shimFreeMsg(resp);
}

/* Compare the head of hook's output with the bytes; frees it. */
static inline int
takeEquals(hook_p hook, const uint8_t *want, size_t len)
{
	uint8_t got[8192];
	struct mbuf *m = shimTake(hook);
	size_t n;
	int ok;

	if (m == NULL)
		return (0);
	n = shimMbufBytes(m, got, sizeof(got));
	ok = n == len && memcmp(got, want, len) == 0 &&
	    m->m_pkthdr.len == (int)len && m->m_len > 0;
	m_freem(m);
	return (ok);
}

void testNodeLife(void);
void testNodeMsg(void);
void testNodeRx(void);
void testNodeTx(void);

#endif /* NODETEST_H */
