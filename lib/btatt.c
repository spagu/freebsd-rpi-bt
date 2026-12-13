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
 * Pure ATT PDU encoding and decoding (lib/btatt.h).  Multi-octet fields
 * are little endian.  Formats: Error Response opcode, request opcode,
 * handle, code (5 octets); Exchange MTU Request and Response opcode, MTU
 * (3 octets); Read By Type Request opcode, start, end, 16-bit type
 * (7 octets); Read By Type Response opcode, length of one entry, then
 * entries of handle and value.
 */

#include <string.h>

#include "btatt.h"

/* Read a little-endian 16-bit value. */
static uint16_t
getLe16(const uint8_t *p)
{
	return ((uint16_t)(p[0] | (p[1] << 8)));
}

/* Write a little-endian 16-bit value. */
static void
putLe16(uint8_t *p, uint16_t v)
{
	p[0] = (uint8_t)(v & 0xff);
	p[1] = (uint8_t)(v >> 8);
}

size_t
btAttMtuRequest(uint8_t *out, size_t outSize, uint16_t mtu)
{
	if (out == NULL || outSize < 3)
		return (0);
	out[0] = BT_ATT_MTU_REQ;
	putLe16(out + 1, mtu);
	return (3);
}

size_t
btAttReadByTypeRequest(uint8_t *out, size_t outSize, uint16_t start,
    uint16_t end, uint16_t uuid16)
{
	if (out == NULL || outSize < 7)
		return (0);
	out[0] = BT_ATT_READ_BY_TYPE_REQ;
	putLe16(out + 1, start);
	putLe16(out + 3, end);
	putLe16(out + 5, uuid16);
	return (7);
}

size_t
btAttErrorResponse(uint8_t *out, size_t outSize, uint8_t reqOpcode,
    uint16_t handle, uint8_t code)
{
	if (out == NULL || outSize < 5)
		return (0);
	out[0] = BT_ATT_ERROR_RSP;
	out[1] = reqOpcode;
	putLe16(out + 2, handle);
	out[4] = code;
	return (5);
}

size_t
btAttMtuResponse(uint8_t *out, size_t outSize, uint16_t mtu)
{
	if (out == NULL || outSize < 3)
		return (0);
	out[0] = BT_ATT_MTU_RSP;
	putLe16(out + 1, mtu);
	return (3);
}

size_t
btAttConfirmation(uint8_t *out, size_t outSize)
{
	if (out == NULL || outSize < 1)
		return (0);
	out[0] = BT_ATT_CONFIRM;
	return (1);
}

int
btAttMtuResponseDecode(const uint8_t *pdu, size_t len, uint16_t *mtu)
{
	if (pdu == NULL || mtu == NULL || len != 3 ||
	    pdu[0] != BT_ATT_MTU_RSP)
		return (-1);
	*mtu = getLe16(pdu + 1);
	return (0);
}

int
btAttErrorDecode(const uint8_t *pdu, size_t len, struct btAttError *e)
{
	if (pdu == NULL || e == NULL || len != 5 ||
	    pdu[0] != BT_ATT_ERROR_RSP)
		return (-1);
	e->reqOpcode = pdu[1];
	e->handle = getLe16(pdu + 2);
	e->code = pdu[4];
	return (0);
}

int
btAttReadByTypeDecode(const uint8_t *pdu, size_t len,
    struct btAttReadByType *r)
{
	size_t entry, list;

	if (pdu == NULL || r == NULL || len < 2 ||
	    pdu[0] != BT_ATT_READ_BY_TYPE_RSP)
		return (-1);
	entry = pdu[1];
	list = len - 2;
	/* At least one entry, each a handle plus a value, list whole. */
	if (entry < 2 || list < entry || list % entry != 0)
		return (-1);
	r->handle = getLe16(pdu + 2);
	r->value = pdu + 4;
	r->valueLen = entry - 2;
	r->entries = list / entry;
	return (0);
}

/* 1 for the response opcodes of the specification, 0 otherwise. */
static int
isResponse(uint8_t op)
{
	switch (op) {
	case 0x03: case 0x05: case 0x07: case 0x09: case 0x0b: case 0x0d:
	case 0x0f: case 0x11: case 0x13: case 0x17: case 0x19: case 0x21:
	case BT_ATT_CONFIRM:
		return (1);
	default:
		return (0);
	}
}

enum btAttKind
btAttClassify(const uint8_t *pdu, size_t len, uint8_t reqOpcode,
    uint8_t rspOpcode)
{
	uint8_t op;

	if (pdu == NULL || len == 0)
		return (BT_ATT_BAD);
	op = pdu[0];
	if (op == rspOpcode)
		return (BT_ATT_ANSWER);
	if (op == BT_ATT_ERROR_RSP)
		return (len >= 2 && pdu[1] == reqOpcode ? BT_ATT_ERROR :
		    BT_ATT_BAD);
	if ((op & BT_ATT_CMD_FLAG) != 0 || op == BT_ATT_NOTIFY ||
	    op == BT_ATT_MULTI_NOTIFY)
		return (BT_ATT_IGNORE);
	if (op == BT_ATT_INDICATE)
		return (BT_ATT_INDICATION);
	if (isResponse(op))
		return (BT_ATT_BAD);
	/* Known or unknown request: a server answers Request Not Supported. */
	return (BT_ATT_REQUEST);
}

/* Answer to a Read By Type Request (pdu, len); length or 0. */
static size_t
serveReadByType(struct btAttServer *s, const uint8_t *pdu, size_t len,
    uint8_t *out, size_t outSize)
{
	uint16_t start, end;
	size_t n;

	if (len != 7 && len != 21)
		return (btAttErrorResponse(out, outSize, pdu[0], 0,
		    BT_ATT_ERR_INVALID_PDU));
	start = getLe16(pdu + 1);
	end = getLe16(pdu + 3);
	if (start == 0 || start > end)
		return (btAttErrorResponse(out, outSize, pdu[0], start,
		    BT_ATT_ERR_INVALID_HANDLE));
	/* A 128-bit type is never the Device Name here. */
	if (len != 7 || getLe16(pdu + 5) != BT_ATT_UUID_DEVICE_NAME ||
	    start > BT_ATT_NAME_HANDLE || end < BT_ATT_NAME_HANDLE)
		return (btAttErrorResponse(out, outSize, pdu[0], start,
		    BT_ATT_ERR_NOT_FOUND));
	if (outSize < 4)
		return (0);
	n = s->nameLen;
	if (n > (size_t)s->attMtu - 4)
		n = (size_t)s->attMtu - 4;
	if (n > BT_ATT_RBT_VALUE_MAX)
		n = BT_ATT_RBT_VALUE_MAX;
	if (n > outSize - 4)
		n = outSize - 4;
	out[0] = BT_ATT_READ_BY_TYPE_RSP;
	out[1] = (uint8_t)(n + 2);
	putLe16(out + 2, BT_ATT_NAME_HANDLE);
	memcpy(out + 4, s->name, n);
	s->nameReads++;
	return (n + 4);
}

size_t
btAttServe(struct btAttServer *s, const uint8_t *pdu, size_t len,
    uint8_t *out, size_t outSize)
{
	uint8_t op;
	size_t n;

	if (s == NULL || pdu == NULL || out == NULL || len == 0)
		return (0);
	op = pdu[0];
	/* Nothing a server answers: commands, server PDUs, responses. */
	if ((op & BT_ATT_CMD_FLAG) != 0 || op == BT_ATT_NOTIFY ||
	    op == BT_ATT_INDICATE || op == BT_ATT_MULTI_NOTIFY ||
	    op == BT_ATT_ERROR_RSP || isResponse(op))
		return (0);
	if (op == BT_ATT_MTU_REQ) {
		if (len != 3)
			n = btAttErrorResponse(out, outSize, op, 0,
			    BT_ATT_ERR_INVALID_PDU);
		else if ((n = btAttMtuResponse(out, outSize, s->rxMtu)) != 0) {
			s->clientMtu = getLe16(pdu + 1);
			s->attMtu = btAttMtuUsed(s->clientMtu, s->rxMtu);
		}
	} else if (op == BT_ATT_READ_BY_TYPE_REQ)
		n = serveReadByType(s, pdu, len, out, outSize);
	else
		n = btAttErrorResponse(out, outSize, op, 0,
		    BT_ATT_ERR_NOT_SUPPORTED);
	if (n != 0)
		s->requests++;
	return (n);
}

uint16_t
btAttMtuUsed(uint16_t client, uint16_t server)
{
	uint16_t m;

	m = client < server ? client : server;
	return (m < BT_ATT_MTU_MIN ? BT_ATT_MTU_MIN : m);
}

const char *
btAttErrorText(uint8_t code)
{
	static const char *const names[] = {
		NULL,
		"Invalid Handle",
		"Read Not Permitted",
		"Write Not Permitted",
		"Invalid PDU",
		"Insufficient Authentication",
		"Request Not Supported",
		"Invalid Offset",
		"Insufficient Authorization",
		"Prepare Queue Full",
		"Attribute Not Found",
		"Attribute Not Long",
		"Encryption Key Size Too Short",
		"Invalid Attribute Value Length",
		"Unlikely Error",
		"Insufficient Encryption",
		"Unsupported Group Type",
		"Insufficient Resources",
		"Database Out Of Sync",
		"Value Not Allowed",
	};

	if (code >= 1 && code < sizeof(names) / sizeof(names[0]))
		return (names[code]);
	if (code >= 0x80 && code <= 0x9f)
		return ("Application Error");
	if (code >= 0xe0)
		return ("Profile Error");
	return ("Reserved");
}
