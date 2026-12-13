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

#ifndef BTATT_H
#define BTATT_H

#include <stddef.h>
#include <stdint.h>

/*
 * Attribute Protocol (ATT) PDUs used by rpibtatt(8): the client side
 * (Exchange MTU, Read By Type, Error Response, Handle Value Confirmation,
 * the sorting of what a peer sends while a request is outstanding) and a
 * minimal server that answers Exchange MTU and the Device Name read.
 * Bluetooth Core Specification Vol 3 Part F section 3.4 (section numbers
 * unverified, docs/low-energy.md mark [S]).  Pure code: no OS dependency.
 */

#define BT_ATT_MTU_MIN		23	/* LE default ATT_MTU */
#define BT_ATT_UUID_DEVICE_NAME	0x2a00	/* GAP Device Name characteristic */

/* Opcodes. */
#define BT_ATT_ERROR_RSP	0x01
#define BT_ATT_MTU_REQ		0x02
#define BT_ATT_MTU_RSP		0x03
#define BT_ATT_READ_BY_TYPE_REQ	0x08
#define BT_ATT_READ_BY_TYPE_RSP	0x09
#define BT_ATT_NOTIFY		0x1b
#define BT_ATT_INDICATE		0x1d
#define BT_ATT_CONFIRM		0x1e
#define BT_ATT_MULTI_NOTIFY	0x23
#define BT_ATT_CMD_FLAG		0x40	/* bit 6: a command, never answered */

/* Error codes this side sends. */
#define BT_ATT_ERR_INVALID_HANDLE	0x01
#define BT_ATT_ERR_INVALID_PDU		0x04
#define BT_ATT_ERR_NOT_SUPPORTED	0x06
#define BT_ATT_ERR_NOT_FOUND		0x0a

#define BT_ATT_NAME_HANDLE	0x0003	/* the server's Device Name value */
#define BT_ATT_RBT_VALUE_MAX	253	/* one Read By Type entry: 255 - 2 */

/* What a received PDU means for a client waiting for one answer. */
enum btAttKind {
	BT_ATT_BAD,		/* empty, malformed or an unrelated response */
	BT_ATT_ANSWER,		/* the response that was asked for */
	BT_ATT_ERROR,		/* an Error Response to the request */
	BT_ATT_IGNORE,		/* notification or command: no reply */
	BT_ATT_INDICATION,	/* reply with a Handle Value Confirmation */
	BT_ATT_REQUEST		/* peer request: reply Request Not Supported */
};

/* Decoded Error Response. */
struct btAttError {
	uint8_t		reqOpcode;	/* request in error */
	uint16_t	handle;		/* attribute handle in error */
	uint8_t		code;		/* error code */
};

/* First entry of a decoded Read By Type Response. */
struct btAttReadByType {
	uint16_t	handle;		/* attribute handle */
	const uint8_t	*value;		/* points into the PDU */
	size_t		valueLen;	/* octets of value */
	size_t		entries;	/* entries in the attribute data list */
};

/*
 * State of the minimal server: one attribute, the Device Name, at
 * BT_ATT_NAME_HANDLE.  The caller sets name, nameLen, rxMtu and attMtu
 * (BT_ATT_MTU_MIN); btAttServe updates the rest.
 */
struct btAttServer {
	const uint8_t	*name;		/* Device Name value, not NUL-ended */
	size_t		nameLen;	/* octets of name */
	uint16_t	rxMtu;		/* the server's receive MTU */
	uint16_t	clientMtu;	/* from the last Exchange MTU, 0 none */
	uint16_t	attMtu;		/* ATT_MTU in use */
	unsigned	requests;	/* requests answered */
	unsigned	nameReads;	/* Read By Type requests answered */
};

/* Exchange MTU Request with the client's receive MTU; length or 0. */
size_t btAttMtuRequest(uint8_t *out, size_t outSize, uint16_t mtu);

/* Read By Type Request for a 16-bit type over start..end; length or 0. */
size_t btAttReadByTypeRequest(uint8_t *out, size_t outSize, uint16_t start,
    uint16_t end, uint16_t uuid16);

/* Error Response to a request of the peer; length or 0. */
size_t btAttErrorResponse(uint8_t *out, size_t outSize, uint8_t reqOpcode,
    uint16_t handle, uint8_t code);

/* Exchange MTU Response with the server's receive MTU; length or 0. */
size_t btAttMtuResponse(uint8_t *out, size_t outSize, uint16_t mtu);

/*
 * The server's answer to one PDU of the client: an Exchange MTU Response,
 * a Read By Type Response with the Device Name (value cut to ATT_MTU - 4,
 * to 253 octets and to outSize) or an Error Response; length or 0 for a
 * PDU that gets no answer (command, notification, indication, response)
 * or an answer that does not fit outSize.
 */
size_t btAttServe(struct btAttServer *s, const uint8_t *pdu, size_t len,
    uint8_t *out, size_t outSize);

/* Handle Value Confirmation; length or 0. */
size_t btAttConfirmation(uint8_t *out, size_t outSize);

/* Exchange MTU Response: the server's receive MTU; 0 ok, -1 malformed. */
int btAttMtuResponseDecode(const uint8_t *pdu, size_t len, uint16_t *mtu);

/* Error Response; 0 ok, -1 malformed. */
int btAttErrorDecode(const uint8_t *pdu, size_t len, struct btAttError *e);

/* Read By Type Response, first entry; 0 ok, -1 malformed. */
int btAttReadByTypeDecode(const uint8_t *pdu, size_t len,
    struct btAttReadByType *r);

/*
 * Sort a PDU received while a request with opcode reqOpcode waits for the
 * response opcode rspOpcode.
 */
enum btAttKind btAttClassify(const uint8_t *pdu, size_t len,
    uint8_t reqOpcode, uint8_t rspOpcode);

/* ATT_MTU in use: the smaller of both, never below BT_ATT_MTU_MIN. */
uint16_t btAttMtuUsed(uint16_t client, uint16_t server);

/* Name of an error code; "Application Error", "Profile Error", "Reserved". */
const char *btAttErrorText(uint8_t code);

#endif /* BTATT_H */
