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


#ifndef BTWAIT_H
#define BTWAIT_H

/*
 * The waits of the bring-up that the tools let the user change: each is a
 * number of milliseconds from 0 to BT_WAIT_MAX_MS.  The defaults are this
 * project's choices, as in docs/chip.md section 3; the chip's minimums are
 * not stated in any source read [U].
 */
#define BT_WAIT_RESET_MS	100	/* after each HCI_Reset */
#define BT_WAIT_MINIDRIVER_MS	50	/* after Download Minidriver */
#define BT_WAIT_LAUNCH_MS	250	/* after Launch RAM */
#define BT_WAIT_POWER_MS	150	/* after the power line goes high */
#define BT_WAIT_MAX_MS		10000	/* longest wait a tool accepts */

/*
 * Parse a wait given on the command line: decimal digits only, no sign,
 * 0 to BT_WAIT_MAX_MS.  0 and *ms set, or -1 and *ms untouched.
 */
int btParseWaitMs(const char *text, unsigned *ms);

#endif /* BTWAIT_H */
