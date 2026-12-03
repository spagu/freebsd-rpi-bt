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


#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "btplan.h"
#include "hcd.h"

/* Copy text to out at *pos if it fits, keeping room for the final NUL. */
static int
btPlanAppend(char *out, size_t outSize, size_t *pos, const char *text)
{
	size_t n = strlen(text);

	if (*pos + n + 1 > outSize)
		return (BT_PLAN_TOO_LONG);
	memcpy(out + *pos, text, n + 1);
	*pos += n;
	return (BT_PLAN_OK);
}

/* Choose the patch file, see btplan.h. */
int
btPlanFile(const char *patchPath, const char *patchDir,
    uint16_t lmpSubversion, char *out, size_t outSize)
{
	const char *file;
	size_t pos = 0;
	int rc;

	if (patchPath != NULL && patchPath[0] != '\0')
		return (btPlanAppend(out, outSize, &pos, patchPath));
	file = hcdFileForSubversion(lmpSubversion);
	if (file == NULL)
		return (BT_PLAN_NO_FILE);
	if (patchDir == NULL || patchDir[0] == '\0')
		patchDir = ".";
	rc = btPlanAppend(out, outSize, &pos, patchDir);
	if (rc == BT_PLAN_OK)
		rc = btPlanAppend(out, outSize, &pos, "/");
	if (rc == BT_PLAN_OK)
		rc = btPlanAppend(out, outSize, &pos, file);
	return (rc);
}

/* Decide the address to write, see btplan.h. */
int
btPlanAddress(const struct btAddr *want, const char *serial,
    const struct btAddr *current, struct btAddr *out)
{
	struct btAddr derived;

	if (want == NULL) {
		if (serial == NULL || !btAddrIsDefault(current))
			return (0);
		if (btAddrFromSerial(serial, &derived) != 0)
			return (BT_PLAN_BAD_SERIAL);
		want = &derived;
	}
	if (memcmp(want->b, current->b, sizeof(want->b)) == 0)
		return (0);
	*out = *want;
	return (1);
}
