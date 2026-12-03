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
 * The optional last steps of the bring-up: the address (12), the sleep
 * setting (14) and the line speed (13).  Shared helpers: btbringupint.h.
 */

#include <stdint.h>
#include <string.h>

#include "btaddr.h"
#include "btbringupint.h"
#include "bthci.h"
#include "btplan.h"
#include "btuart.h"

#define UART_CLOCK_LIMIT	3000000	/* step 13: Write UART Clock only above this */

/* Set Sleep Mode with sleep mode 0 and the rest as the default set of chip.md section 7. */
static const uint8_t sleepOffParams[12] = {
	0x00, 0x02, 0x02, 0x01, 0x00, 0x01, 0x01, 0x00, 0x00, 0x00, 0x00, 0x01
};

/* Write_BD_ADDR, reset, and check that the radio now reports it (step 12). */
static int
stepWriteAddr(struct bringCtx *c, const struct btAddr *want)
{
	struct btAddr got;
	int rc;

	rc = bringCmd(c, "address-write", BT_BCM_WRITE_BD_ADDR, want->b,
	    sizeof(want->b), NULL, 0, NULL, TIMEOUT_CMD_MS);
	if (rc == BT_OK)
		rc = bringReset(c, "address-reset");
	if (rc == BT_OK)
		rc = bringReadAddr(c, "address-check", &got);
	if (rc != BT_OK)
		return (rc);
	c->r->addr = got;
	return (memcmp(got.b, want->b, sizeof(got.b)) == 0 ? BT_OK :
	    BT_ERR_PROTO);
}

/* Decide on and write the address if needed (step 12). */
int
bringAddress(struct bringCtx *c)
{
	struct btAddr want;
	int rc;

	rc = bringReadAddr(c, "address-read", &c->r->addr);
	if (rc != BT_OK)
		return (rc);
	rc = btPlanAddress(c->o->addr, c->o->serial, &c->r->addr, &want);
	if (rc < 0) {
		c->r->stage = "address-serial";
		return (BT_ERR_ARG);
	}
	return (rc == 1 ? stepWriteAddr(c, &want) : BT_OK);
}

/* Update Baud, host switch, and a check at the new speed (step 13). */
static int
stepSpeed(struct bringCtx *c)
{
	uint8_t params[6];
	struct btHciVersion v;
	uint32_t speed = c->o->speed;
	int rc;

	if (speed > UART_CLOCK_LIMIT) {
		rc = bringCmd(c, "speed-clock", BT_BCM_WRITE_UART_CLOCK,
		    (const uint8_t[]){ 0x01 }, 1, NULL, 0, NULL,
		    TIMEOUT_CMD_MS);
		if (rc != BT_OK)
			return (rc);
	}
	(void)btHciBaudParams(params, speed);
	rc = bringCmd(c, "speed-baud", BT_BCM_UPDATE_BAUD, params,
	    sizeof(params), NULL, 0, NULL, TIMEOUT_CMD_MS);
	if (rc != BT_OK)
		return (rc);
	c->r->stage = "speed-host";
	rc = btUartSetSpeed(c->u, speed);
	if (rc != BT_OK)
		return (rc);
	return (bringVersion(c, "speed-check", &v));
}

/* Optional steps: sleep off (14) and final speed (13). */
int
bringOptional(struct bringCtx *c)
{
	int rc = BT_OK;

	if (c->o->setSleepOff)
		rc = bringCmd(c, "sleep", BT_BCM_SET_SLEEP, sleepOffParams,
		    sizeof(sleepOffParams), NULL, 0, NULL, TIMEOUT_CMD_MS);
	if (rc == BT_OK && c->o->speed != 0 &&
	    c->o->speed != LINE_SPEED_DEFAULT)
		rc = stepSpeed(c);
	return (rc);
}
