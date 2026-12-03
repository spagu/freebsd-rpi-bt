/*
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 The freebsd-rpi-bt authors
 *
 * Test program of rpibtlink.c and rpibtattach.c.
 */

#include "nglog.h"
#include "ngstub.h"

int ngTotalAsserts, ngTotalFails;

int
main(void)
{

	stubInit();
	ngStubInit();
	testLink();
	testAttach();
	testAttachDaemon();
	testAsserts = ngTotalAsserts;
	testFails = ngTotalFails;
	return (testDone("rpibtlink+rpibtattach"));
}
