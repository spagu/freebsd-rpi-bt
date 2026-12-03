/*
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 The freebsd-rpi-bt authors
 *
 * Test program of driver/ng_h4.c, ng_h4_data.c and ng_h4_msg.c against the
 * kernel shim (kern/kshim.h: logic only, not kernel correctness).
 */

#include "nodetest.h"

int nodeTotalAsserts, nodeTotalFails;

int
main(void)
{

	testNodeLife();
	testNodeMsg();
	testNodeRx();
	testNodeTx();
	testAsserts = nodeTotalAsserts;
	testFails = nodeTotalFails;
	return (testDone("ng_h4"));
}
