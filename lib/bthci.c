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
 * Pure HCI packet encoding and decoding (docs/chip.md sections 2 and 3).
 * No OS dependency, so host tests can cover every line.
 */

#include <string.h>

#include "bthci.h"

#define H4_EVT		0x04
#define H4_CMD		0x01
#define CMD_HDR		3	/* opcode LE16 and length */
#define EVT_HDR		3	/* indicator, code, length */

/* Read a little-endian 16-bit value. */
static uint16_t
getLe16(const uint8_t *p)
{
	return ((uint16_t)(p[0] | (p[1] << 8)));
}

size_t
btHciCmdEncode(uint8_t *out, size_t outSize, uint16_t opcode,
    const uint8_t *params, size_t paramLen)
{
	size_t total;

	if (paramLen > 255)
		return (0);
	total = 1 + CMD_HDR + paramLen;
	if (out == NULL || outSize < total)
		return (0);
	out[0] = H4_CMD;
	out[1] = (uint8_t)(opcode & 0xff);
	out[2] = (uint8_t)(opcode >> 8);
	out[3] = (uint8_t)paramLen;
	if (paramLen > 0 && params != NULL)
		memcpy(out + 4, params, paramLen);
	else if (paramLen > 0)
		memset(out + 4, 0, paramLen);
	return (total);
}

int
btHciEventDecode(const uint8_t *pkt, size_t len, struct btHciEvent *ev)
{
	if (pkt == NULL || ev == NULL || len < EVT_HDR || pkt[0] != H4_EVT)
		return (-1);
	if (len != EVT_HDR + (size_t)pkt[2])
		return (-1);
	ev->code = pkt[1];
	ev->paramLen = pkt[2];
	ev->params = pkt + EVT_HDR;
	return (0);
}

int
btHciCmdResultDecode(const struct btHciEvent *ev, struct btHciCmdResult *res)
{
	if (ev == NULL || res == NULL)
		return (-1);
	if (ev->code == BT_HCI_EVT_CMD_COMPLETE) {
		/* Num_HCI_Command_Packets, opcode, status, return params. */
		if (ev->paramLen < 4)
			return (-1);
		res->opcode = getLe16(ev->params + 1);
		res->status = ev->params[3];
		res->ret = ev->params + 4;
		res->retLen = (size_t)ev->paramLen - 4;
		return (0);
	}
	if (ev->code == BT_HCI_EVT_CMD_STATUS) {
		/* Status, Num_HCI_Command_Packets, opcode. */
		if (ev->paramLen < 4)
			return (-1);
		res->status = ev->params[0];
		res->opcode = getLe16(ev->params + 2);
		res->ret = ev->params + 4;
		res->retLen = 0;
		return (0);
	}
	return (-1);
}

int
btHciVersionDecode(const uint8_t *ret, size_t retLen, struct btHciVersion *v)
{
	if (ret == NULL || v == NULL || retLen < 8)
		return (-1);
	v->hciVersion = ret[0];
	v->hciRevision = getLe16(ret + 1);
	v->lmpVersion = ret[3];
	v->manufacturer = getLe16(ret + 4);
	v->lmpSubversion = getLe16(ret + 6);
	return (0);
}

size_t
btHciBaudParams(uint8_t out[6], uint32_t speed)
{
	out[0] = 0;
	out[1] = 0;
	out[2] = (uint8_t)(speed & 0xff);
	out[3] = (uint8_t)((speed >> 8) & 0xff);
	out[4] = (uint8_t)((speed >> 16) & 0xff);
	out[5] = (uint8_t)((speed >> 24) & 0xff);
	return (6);
}
