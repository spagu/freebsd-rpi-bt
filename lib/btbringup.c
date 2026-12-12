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
 * The bring-up sequence of docs/chip.md section 3 over btuart: prepare,
 * download, restart.  The patch file reader is btpatchfile.c, the optional
 * tail (address, sleep, speed) btbringuptail.c.
 */

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "btaddr.h"
#include "btbringupint.h"
#include "bthci.h"
#include "btplan.h"
#include "btuart.h"
#include "hcd.h"

#define PATH_MAX_LEN		1024

/* Run one command in the named stage with the standard timeout. */
int
bringCmd(struct bringCtx *c, const char *stage, uint16_t opcode,
    const uint8_t *params, size_t paramLen, uint8_t *ret, size_t retSize,
    size_t *retLen, int timeoutMs)
{
	c->r->stage = stage;
	return (btUartCommand(c->u, opcode, params, paramLen, ret, retSize,
	    retLen, timeoutMs));
}

/* HCI_Reset and the wait after it (step 3, 11). */
int
bringReset(struct bringCtx *c, const char *stage)
{
	int rc;

	rc = bringCmd(c, stage, BT_HCI_RESET, NULL, 0, NULL, 0, NULL,
	    TIMEOUT_CMD_MS);
	if (rc == BT_OK)
		btSleepMs(c->waits.resetMs);
	return (rc);
}

/* Read_Local_Version into v (step 4, 11). */
int
bringVersion(struct bringCtx *c, const char *stage, struct btHciVersion *v)
{
	uint8_t ret[16];
	size_t retLen = 0;
	int rc;

	rc = bringCmd(c, stage, BT_HCI_READ_LOCAL_VERSION, NULL, 0, ret,
	    sizeof(ret), &retLen, TIMEOUT_CMD_MS);
	if (rc != BT_OK)
		return (rc);
	return (btHciVersionDecode(ret, retLen, v) == 0 ? BT_OK : BT_ERR_PROTO);
}

/* Read_BD_ADDR into a (step 11, 12). */
int
bringReadAddr(struct bringCtx *c, const char *stage, struct btAddr *a)
{
	uint8_t ret[16];
	size_t retLen = 0;
	int rc;

	rc = bringCmd(c, stage, BT_HCI_READ_BD_ADDR, NULL, 0, ret, sizeof(ret),
	    &retLen, TIMEOUT_CMD_MS);
	if (rc != BT_OK)
		return (rc);
	if (retLen < sizeof(a->b))
		return (BT_ERR_PROTO);
	memcpy(a->b, ret, sizeof(a->b));
	return (BT_OK);
}

/* Choose, read and validate the patch file before anything is sent (step 5, 6). */
static int
stepLoadPatch(struct bringCtx *c)
{
	char path[PATH_MAX_LEN];
	struct hcdInfo info;
	int rc;

	c->r->stage = "patch-file";
	rc = btPlanFile(c->o->patchPath, c->o->patchDir,
	    c->r->before.lmpSubversion, path, sizeof(path));
	if (rc != BT_PLAN_OK)
		return (BT_ERR_ARG);
	rc = btPatchRead(path, &c->data, &c->size);
	if (rc != BT_OK)
		return (rc);
	c->r->stage = "patch-validate";
	if (hcdValidate(c->data, c->size, &info) != HCD_OK)
		return (BT_ERR_PROTO);
	return (BT_OK);
}

/* Send every record, each answered before the next (step 9, 10). */
static int
stepSendRecords(struct bringCtx *c)
{
	struct hcdRecord rec;
	size_t off = 0, n = 0;
	int rc;

	while (hcdNext(c->data, c->size, &off, &rec) == 1) {
		n++;
		rc = bringCmd(c, rec.opcode == BT_BCM_LAUNCH_RAM ?
		    "launch" : "patch-record", rec.opcode, rec.payload,
		    rec.len, NULL, 0, NULL, TIMEOUT_RECORD_MS);
		if (rc != BT_OK) {
			c->r->failedRecord = n;
			return (rc);
		}
		c->r->recordsSent = n;
	}
	return (BT_OK);
}

/* Download Minidriver, the wait, the records, the wait after launch (step 8 to 10). */
static int
stepDownload(struct bringCtx *c)
{
	int rc;

	rc = bringCmd(c, "minidriver", BT_BCM_DOWNLOAD_MINIDRIVER, NULL, 0,
	    NULL, 0, NULL, TIMEOUT_CMD_MS);
	if (rc != BT_OK)
		return (rc);
	btSleepMs(c->waits.minidriverMs);
	rc = stepSendRecords(c);
	if (rc != BT_OK)
		return (rc);
	btSleepMs(c->waits.launchMs);
	return (BT_OK);
}

/* Steps 3 and 4 and the file choice: everything before the download. */
static int
stepPrepare(struct bringCtx *c)
{
	int rc;

	rc = bringReset(c, "reset");
	if (rc == BT_OK)
		rc = bringVersion(c, "version", &c->r->before);
	if (rc == BT_OK)
		rc = bringReadAddr(c, "address-read", &c->r->addr);
	if (rc == BT_OK)
		rc = stepLoadPatch(c);
	return (rc);
}

/* Steps 10 and 11: back to 115200, reset, version again, address. */
static int
stepRestart(struct bringCtx *c)
{
	int rc;

	c->r->stage = "host-speed";
	rc = btUartSetSpeed(c->u, LINE_SPEED_DEFAULT);
	if (rc == BT_OK)
		rc = bringReset(c, "reset-after");
	if (rc == BT_OK)
		rc = bringVersion(c, "version-after", &c->r->after);
	if (rc == BT_OK)
		rc = bringAddress(c);
	return (rc);
}

/* Set w to the defaults of btwait.h. */
void
btBringupWaitsDefault(struct btBringupWaits *w)
{
	w->resetMs = BT_WAIT_RESET_MS;
	w->minidriverMs = BT_WAIT_MINIDRIVER_MS;
	w->launchMs = BT_WAIT_LAUNCH_MS;
}

/* Bring the radio up, see btbringup.h. */
int
btBringup(struct btUart *u, const struct btBringupOpts *o,
    struct btBringupResult *r)
{
	struct bringCtx c;
	int rc;

	if (u == NULL || o == NULL || r == NULL)
		return (BT_ERR_ARG);
	memset(r, 0, sizeof(*r));
	r->stage = "start";
	memset(&c, 0, sizeof(c));
	c.u = u;
	c.o = o;
	c.r = r;
	if (o->waits != NULL)
		c.waits = *o->waits;
	else
		btBringupWaitsDefault(&c.waits);
	u->trace = o->trace;
	rc = stepPrepare(&c);
	if (rc == BT_OK)
		rc = stepDownload(&c);
	free(c.data);
	if (rc == BT_OK)
		rc = stepRestart(&c);
	if (rc == BT_OK)
		rc = bringOptional(&c);
	if (rc == BT_OK)
		r->stage = "done";
	return (rc);
}
