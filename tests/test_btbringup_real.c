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

/* Host tests of the bring-up with the real patch files of firmware/broadcom. */

#include "btbringup.h"
#include "hcd.h"
#include "testrig.h"

#ifndef REPO_ROOT
#define REPO_ROOT ".."
#endif

/* Bring up a fake radio of this subversion with the file found by it. */
static void
runReal(uint16_t subversion, const char *name, size_t records)
{
	char path[256];
	struct btBringupOpts o;
	struct btBringupResult res;
	struct hcdRecord rec;
	struct rig g;
	uint8_t *data = NULL;
	size_t size = 0, off = 0, i = 0;

	snprintf(path, sizeof(path), "%s/firmware/broadcom/%s", REPO_ROOT, name);
	CHECK_EQ(btPatchRead(path, &data, &size), BT_OK);
	memset(&o, 0, sizeof(o));
	o.patchDir = REPO_ROOT "/firmware/broadcom";
	rigUp(&g, 1);
	g.r.subversion = subversion;
	CHECK_EQ(btBringup(&g.u, &o, &res), BT_OK);
	CHECK_EQ(res.recordsSent, records);
	CHECK_EQ(res.before.lmpSubversion, subversion);
	CHECK_EQ(frCountOpcode(&g.r, BT_BCM_WRITE_RAM), records - 1);
	CHECK_EQ(frCountOpcode(&g.r, BT_BCM_LAUNCH_RAM), 1);
	CHECK_EQ(frLogCount(&g.r), records + 7);
	/* Every record reached the radio unchanged and in file order. */
	while (data != NULL && hcdNext(data, size, &off, &rec) == 1) {
		const struct fakeLogEntry *e = frLogAt(&g.r, 4 + i);

		CHECK(e != NULL && e->len == 4 + (size_t)rec.len &&
		    frLogOpcode(e) == rec.opcode &&
		    memcmp(e->pkt + 4, rec.payload, rec.len) == 0);
		i++;
	}
	CHECK_EQ(i, records);
	rigDown(&g);
	free(data);
}

int
main(void)
{
	runReal(0x2209, "BCM43430A1.hcd", 121);
	runReal(0x410c, "BCM43430B0.hcd", 174);
	runReal(0x6119, "BCM4345C0.hcd", 323);
	return (testDone("test_btbringup_real"));
}
