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

#ifndef BTHCI_H
#define BTHCI_H

#include <stddef.h>
#include <stdint.h>

/* HCI opcode from OGF and OCF (docs/chip.md section 2). */
#define BT_HCI_OPCODE(ogf, ocf)	((uint16_t)(((ogf) << 10) | (ocf)))

/* Standard commands. */
#define BT_HCI_RESET			BT_HCI_OPCODE(0x03, 0x003)	/* 0x0C03 */
#define BT_HCI_READ_LOCAL_VERSION	BT_HCI_OPCODE(0x04, 0x001)	/* 0x1001 */
#define BT_HCI_READ_BD_ADDR		BT_HCI_OPCODE(0x04, 0x009)	/* 0x1009 */
#define BT_HCI_READ_LOCAL_NAME		BT_HCI_OPCODE(0x03, 0x014)	/* 0x0C14 */

/* Vendor commands of the radio (OGF 0x3F). */
#define BT_BCM_WRITE_BD_ADDR		BT_HCI_OPCODE(0x3F, 0x001)	/* 0xFC01 */
#define BT_BCM_UPDATE_BAUD		BT_HCI_OPCODE(0x3F, 0x018)	/* 0xFC18 */
#define BT_BCM_SET_SLEEP		BT_HCI_OPCODE(0x3F, 0x027)	/* 0xFC27 */
#define BT_BCM_DOWNLOAD_MINIDRIVER	BT_HCI_OPCODE(0x3F, 0x02E)	/* 0xFC2E */
#define BT_BCM_WRITE_UART_CLOCK		BT_HCI_OPCODE(0x3F, 0x045)	/* 0xFC45 */
#define BT_BCM_WRITE_RAM		BT_HCI_OPCODE(0x3F, 0x04C)	/* 0xFC4C */
#define BT_BCM_LAUNCH_RAM		BT_HCI_OPCODE(0x3F, 0x04E)	/* 0xFC4E */
#define BT_BCM_READ_VERBOSE		BT_HCI_OPCODE(0x3F, 0x079)	/* 0xFC79 */

#define BT_HCI_EVT_CMD_COMPLETE	0x0E
#define BT_HCI_EVT_CMD_STATUS	0x0F
#define BT_HCI_CMD_MAX		(1 + 3 + 255)	/* indicator, header, parameters */

/* Encode one command with the H4 indicator first; 0 = does not fit. */
size_t btHciCmdEncode(uint8_t *out, size_t outSize, uint16_t opcode,
    const uint8_t *params, size_t paramLen);

struct btHciEvent {
	uint8_t code;
	uint8_t paramLen;
	const uint8_t *params;		/* points into the decoded packet */
};

/* Decode an event packet that starts with 0x04; -1 if malformed. */
int btHciEventDecode(const uint8_t *pkt, size_t len, struct btHciEvent *ev);

struct btHciCmdResult {
	uint16_t opcode;
	uint8_t status;
	const uint8_t *ret;		/* return parameters after the status */
	size_t retLen;
};

/* Command Complete or Command Status to a result; -1 if neither. */
int btHciCmdResultDecode(const struct btHciEvent *ev,
    struct btHciCmdResult *res);

struct btHciVersion {
	uint8_t hciVersion;
	uint16_t hciRevision;
	uint8_t lmpVersion;
	uint16_t manufacturer;
	uint16_t lmpSubversion;
};

/* Decode the 8 bytes after the status of Read_Local_Version; -1 if short. */
int btHciVersionDecode(const uint8_t *ret, size_t retLen,
    struct btHciVersion *v);

/* Parameters of BT_BCM_UPDATE_BAUD: two zero bytes, speed LE32; returns 6. */
size_t btHciBaudParams(uint8_t out[6], uint32_t speed);

#endif /* BTHCI_H */
