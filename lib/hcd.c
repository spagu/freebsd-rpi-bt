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

#include "bthci.h"
#include "hcd.h"

#define HCD_HEADER_LEN		3	/* opcode LE16 and the length byte */
#define HCD_WRITE_RAM_MIN	4	/* the target address */
#define HCD_LAUNCH_RAM_LEN	4	/* FF FF FF FF */

/* Subversion to patch file; keep in step with tools/firmware.list. */
static const struct {
	uint16_t subversion;
	const char *file;
} hcdTable[] = {
	{ 0x410c, "BCM43430B0.hcd" },
	{ 0x2209, "BCM43430A1.hcd" },
	{ 0x6119, "BCM4345C0.hcd" },
};

/* Next record of the data, see hcd.h. */
int
hcdNext(const uint8_t *data, size_t size, size_t *offset,
    struct hcdRecord *rec)
{
	size_t off = *offset;
	size_t len;

	if (off >= size)
		return (0);
	if (size - off < HCD_HEADER_LEN)
		return (-1);
	len = data[off + 2];
	if (size - off - HCD_HEADER_LEN < len)
		return (-1);
	rec->opcode = (uint16_t)(data[off] | (data[off + 1] << 8));
	rec->len = (uint8_t)len;
	rec->payload = data + off + HCD_HEADER_LEN;
	*offset = off + HCD_HEADER_LEN + len;
	return (1);
}

/* Is this record acceptable in its position (last or not)? */
static int
hcdCheckRecord(const struct hcdRecord *rec, int last)
{
	if (last) {
		if (rec->opcode != BT_BCM_LAUNCH_RAM)
			return (HCD_ERR_NO_LAUNCH);
		if (rec->len != HCD_LAUNCH_RAM_LEN)
			return (HCD_ERR_BAD_LENGTH);
		return (HCD_OK);
	}
	if (rec->opcode != BT_BCM_WRITE_RAM)
		return (HCD_ERR_NOT_WRITE_RAM);
	if (rec->len < HCD_WRITE_RAM_MIN)
		return (HCD_ERR_BAD_LENGTH);
	return (HCD_OK);
}

/* Validate a whole file, see hcd.h. */
int
hcdValidate(const uint8_t *data, size_t size, struct hcdInfo *info)
{
	struct hcdRecord rec, next;
	size_t off = 0;
	size_t count = 0;
	int rc, more;

	if (data == NULL || info == NULL)
		return (HCD_ERR_ARG);
	info->records = 0;
	info->bytes = 0;
	rc = hcdNext(data, size, &off, &rec);
	if (rc < 0)
		return (HCD_ERR_TRUNCATED);
	if (rc == 0)
		return (HCD_ERR_EMPTY);
	for (;;) {
		more = hcdNext(data, size, &off, &next);
		if (more < 0)
			return (HCD_ERR_TRUNCATED);
		count++;
		rc = hcdCheckRecord(&rec, more == 0);
		if (rc != HCD_OK)
			return (rc);
		if (more == 0)
			break;
		rec = next;
	}
	info->records = count;
	info->bytes = size;
	return (HCD_OK);
}

/* Text for a validation result. */
const char *
hcdReasonText(int reason)
{
	switch (reason) {
	case HCD_OK:
		return ("ok");
	case HCD_ERR_ARG:
		return ("bad argument");
	case HCD_ERR_EMPTY:
		return ("patch file is empty");
	case HCD_ERR_TRUNCATED:
		return ("patch file is truncated");
	case HCD_ERR_NOT_WRITE_RAM:
		return ("record before the last is not Write RAM");
	case HCD_ERR_NO_LAUNCH:
		return ("last record is not Launch RAM");
	case HCD_ERR_BAD_LENGTH:
		return ("record has an impossible length");
	default:
		return ("unknown reason");
	}
}

/* File name for an LMP subversion, see hcd.h. */
const char *
hcdFileForSubversion(uint16_t lmpSubversion)
{
	size_t i;

	for (i = 0; i < sizeof(hcdTable) / sizeof(hcdTable[0]); i++)
		if (hcdTable[i].subversion == lmpSubversion)
			return (hcdTable[i].file);
	return (NULL);
}
