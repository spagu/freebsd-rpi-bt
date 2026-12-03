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


#ifndef BTPLAN_H
#define BTPLAN_H

#include <stddef.h>
#include <stdint.h>

#include "btaddr.h"

/*
 * Pure decisions of the bring-up, kept apart from the I/O so that they can
 * be tested alone: which patch file, and whether and what address to write.
 */

enum btPlanResult {
	BT_PLAN_OK = 0,
	BT_PLAN_NO_FILE = -1,		/* no path given and the subversion is unknown */
	BT_PLAN_TOO_LONG = -2,		/* the path does not fit the buffer */
	BT_PLAN_BAD_SERIAL = -3		/* the board serial is unusable */
};

/*
 * Choose the patch file: patchPath if not NULL or empty, else patchDir
 * (NULL or empty means ".") + "/" + the file of the LMP subversion.
 * Copies it to out; BT_PLAN_OK or a negative btPlanResult.
 */
int btPlanFile(const char *patchPath, const char *patchDir,
    uint16_t lmpSubversion, char *out, size_t outSize);

/*
 * Decide the address to write. want is the address asked for (or NULL),
 * serial the board serial (or NULL), current the radio's address.
 * Returns 1 and fills out when it must be written, 0 when nothing is to be
 * written (nothing asked, already the same, or the radio has its own
 * address and none was asked for), BT_PLAN_BAD_SERIAL when it would be
 * derived from an unusable serial.
 */
int btPlanAddress(const struct btAddr *want, const char *serial,
    const struct btAddr *current, struct btAddr *out);

#endif /* BTPLAN_H */
