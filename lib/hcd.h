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


#ifndef HCD_H
#define HCD_H

#include <stddef.h>
#include <stdint.h>

/*
 * Parser and validator of the .hcd patch files (docs/chip.md section 4):
 * records of opcode LE16, length byte, payload; no H4 indicator.
 */

struct hcdRecord {
	uint16_t opcode;
	uint8_t len;
	const uint8_t *payload;		/* points into the file data */
};

struct hcdInfo {
	size_t records;
	size_t bytes;
};

/* Reasons returned (negated values of the enum are the return codes). */
enum hcdReason {
	HCD_OK = 0,
	HCD_ERR_ARG = -1,		/* NULL pointer */
	HCD_ERR_EMPTY = -2,		/* no record at all */
	HCD_ERR_TRUNCATED = -3,		/* a record runs past the end */
	HCD_ERR_NOT_WRITE_RAM = -4,	/* a record before the last is not Write RAM */
	HCD_ERR_NO_LAUNCH = -5,		/* the last record is not Launch RAM */
	HCD_ERR_BAD_LENGTH = -6		/* Write RAM shorter than an address, Launch RAM not 4 bytes */
};

/*
 * Next record at *offset: 1 = record returned and *offset advanced,
 * 0 = clean end of the data, -1 = truncated (fewer than 3 bytes left or
 * the payload runs past the end; *offset is left alone).
 */
int hcdNext(const uint8_t *data, size_t size, size_t *offset,
    struct hcdRecord *rec);

/*
 * Check a whole file: every record is Write RAM except the last, which is
 * Launch RAM; nothing truncated, not empty. 0 and info filled when ok,
 * else a negative hcdReason (info is zeroed).
 */
int hcdValidate(const uint8_t *data, size_t size, struct hcdInfo *info);

/* One-line text for a value returned by hcdValidate. */
const char *hcdReasonText(int reason);

/*
 * File name (with .hcd, no directory) for an LMP subversion, from the table
 * of tools/firmware.list; NULL when the subversion is not known.
 */
const char *hcdFileForSubversion(uint16_t lmpSubversion);

#endif /* HCD_H */
