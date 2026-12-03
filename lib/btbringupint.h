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

/* Internal to the bring-up (btbringup.c, btbringuptail.c); not an interface. */

#ifndef BTBRINGUPINT_H
#define BTBRINGUPINT_H

#include <stddef.h>
#include <stdint.h>

#include "btaddr.h"
#include "btbringup.h"
#include "bthci.h"
#include "btuart.h"

/*
 * Waits after the commands that need one: this project's choices, as in
 * docs/chip.md section 3 (steps 3, 8, 10, 11).  The chip's minimums are not
 * stated in any source read [U]; docs/chip.md names the figures other
 * implementations use.
 */
#define WAIT_AFTER_RESET_MS	100	/* step 3 and 11: after each HCI_Reset */
#define WAIT_AFTER_MINIDRIVER_MS 50	/* step 8: after Download Minidriver */
#define WAIT_AFTER_LAUNCH_MS	250	/* step 10: after Launch RAM */

/* Command timeouts: this project's choice, well above the chip's answer time. */
#define TIMEOUT_CMD_MS		1000
#define TIMEOUT_RECORD_MS	2000	/* Write RAM and Launch RAM */

#define LINE_SPEED_DEFAULT	115200	/* step 2 and 10 */

/* State shared by the steps. */
struct bringCtx {
	struct btUart *u;
	const struct btBringupOpts *o;
	struct btBringupResult *r;
	uint8_t *data;			/* the patch file */
	size_t size;
};

/* Run one command in the named stage with the standard timeout. */
int bringCmd(struct bringCtx *c, const char *stage, uint16_t opcode,
    const uint8_t *params, size_t paramLen, uint8_t *ret, size_t retSize,
    size_t *retLen, int timeoutMs);

/* HCI_Reset and the wait after it. */
int bringReset(struct bringCtx *c, const char *stage);

/* Read_Local_Version into v. */
int bringVersion(struct bringCtx *c, const char *stage,
    struct btHciVersion *v);

/* Read_BD_ADDR into a. */
int bringReadAddr(struct bringCtx *c, const char *stage, struct btAddr *a);

/* Step 12: decide on and write the address if needed. */
int bringAddress(struct bringCtx *c);

/* Steps 14 and 13: sleep off and the final speed, when asked for. */
int bringOptional(struct bringCtx *c);

#endif /* BTBRINGUPINT_H */
