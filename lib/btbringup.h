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


#ifndef BTBRINGUP_H
#define BTBRINGUP_H

#include <stddef.h>
#include <stdint.h>

#include "btaddr.h"
#include "bthci.h"
#include "btuart.h"
#include "btwait.h"

/*
 * The bring-up of the radio in the numbered order of docs/chip.md section 3:
 * reset, version, patch download, launch, reset, address, optional sleep
 * setting and speed change.
 */

/* The waits after the commands that need one, in milliseconds (btwait.h). */
struct btBringupWaits {
	unsigned resetMs;		/* after each HCI_Reset */
	unsigned minidriverMs;		/* after Download Minidriver */
	unsigned launchMs;		/* after Launch RAM */
};

/* Set w to the defaults of btwait.h. */
void btBringupWaitsDefault(struct btBringupWaits *w);

struct btBringupOpts {
	const char *patchPath;		/* the file to load; wins over patchDir */
	const char *patchDir;		/* directory of the files, chosen by LMP subversion */
	const struct btAddr *addr;	/* address to set, or NULL */
	const char *serial;		/* board serial for the address rule, or NULL */
	uint32_t speed;			/* final speed; 0 or 115200: no change */
	int setSleepOff;		/* send Set Sleep Mode with mode 0 */
	int trace;			/* hex of every packet to stderr */
	const struct btBringupWaits *waits;	/* NULL: the defaults */
};

struct btBringupResult {
	struct btHciVersion before, after;
	struct btAddr addr;		/* the radio's address at the end */
	size_t recordsSent;
	const char *stage;		/* the step running, or that failed */
	size_t failedRecord;		/* 1-based number of the failed record, else 0 */
};

/*
 * Read a whole patch file into memory (malloc, free by the caller). Files of
 * 1 MiB or more are refused. 0 or BT_ERR_IO (errno set: EFBIG when too
 * large, EIO on a read error, ENOMEM).
 */
int btPatchRead(const char *path, uint8_t **data, size_t *size);

/*
 * Bring the radio up on an open, powered, freshly reset line at 115200.
 * The patch file is read and validated completely before anything is sent.
 * 0 or the btErr of the failed step; r->stage names the step.
 */
int btBringup(struct btUart *u, const struct btBringupOpts *o,
    struct btBringupResult *r);

#endif /* BTBRINGUP_H */
