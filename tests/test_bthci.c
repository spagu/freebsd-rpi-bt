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

/* Host tests of lib/bthci.c against the test vectors of docs/chip.md. */

#include "bthci.h"
#include "testlib.h"

/* Command encoding: exact bytes, limits, NULL parameter handling. */
static void
testEncode(void)
{
	uint8_t out[BT_HCI_CMD_MAX + 4];
	uint8_t params[255];
	static const uint8_t reset[] = { 0x01, 0x03, 0x0c, 0x00 };
	static const uint8_t version[] = { 0x01, 0x01, 0x10, 0x00 };
	static const uint8_t addr[] = { 0x01, 0x09, 0x10, 0x00 };
	static const uint8_t name[] = { 0x01, 0x14, 0x0c, 0x00 };
	static const uint8_t mini[] = { 0x01, 0x2e, 0xfc, 0x00 };
	static const uint8_t launch[] = { 0x01, 0x4e, 0xfc, 0x04, 0xff, 0xff,
	    0xff, 0xff };
	static const uint8_t clock[] = { 0x01, 0x45, 0xfc, 0x01, 0x01 };
	static const uint8_t bdaddr[] = { 0x01, 0x01, 0xfc, 0x06, 0x56, 0x34,
	    0x12, 0xeb, 0x27, 0xb8 };
	static const uint8_t wr[] = { 0x56, 0x34, 0x12, 0xeb, 0x27, 0xb8 };
	static const uint8_t ff[] = { 0xff, 0xff, 0xff, 0xff };
	static const uint8_t one[] = { 0x01 };
	size_t i;

	CHECK_EQ(btHciCmdEncode(out, sizeof(out), BT_HCI_RESET, NULL, 0), 4);
	CHECK_MEM(out, reset, 4);
	CHECK_EQ(btHciCmdEncode(out, sizeof(out), BT_HCI_READ_LOCAL_VERSION,
	    NULL, 0), 4);
	CHECK_MEM(out, version, 4);
	CHECK_EQ(btHciCmdEncode(out, sizeof(out), BT_HCI_READ_BD_ADDR, NULL, 0),
	    4);
	CHECK_MEM(out, addr, 4);
	CHECK_EQ(btHciCmdEncode(out, sizeof(out), BT_HCI_READ_LOCAL_NAME, NULL,
	    0), 4);
	CHECK_MEM(out, name, 4);
	CHECK_EQ(btHciCmdEncode(out, sizeof(out), BT_BCM_DOWNLOAD_MINIDRIVER,
	    NULL, 0), 4);
	CHECK_MEM(out, mini, 4);
	CHECK_EQ(btHciCmdEncode(out, sizeof(out), BT_BCM_LAUNCH_RAM, ff, 4), 8);
	CHECK_MEM(out, launch, 8);
	CHECK_EQ(btHciCmdEncode(out, sizeof(out), BT_BCM_WRITE_UART_CLOCK, one,
	    1), 5);
	CHECK_MEM(out, clock, 5);
	CHECK_EQ(btHciCmdEncode(out, sizeof(out), BT_BCM_WRITE_BD_ADDR, wr, 6),
	    10);
	CHECK_MEM(out, bdaddr, 10);
	/* Parameters promised but not given are zero filled. */
	memset(out, 0x77, sizeof(out));
	CHECK_EQ(btHciCmdEncode(out, sizeof(out), BT_BCM_SET_SLEEP, NULL, 3),
	    7);
	CHECK_EQ(out[3], 3);
	CHECK(out[4] == 0 && out[5] == 0 && out[6] == 0 && out[7] == 0x77);
	/* Largest parameter block fits exactly; one byte less room does not. */
	for (i = 0; i < sizeof(params); i++)
		params[i] = (uint8_t)i;
	CHECK_EQ(btHciCmdEncode(out, BT_HCI_CMD_MAX, BT_BCM_WRITE_RAM, params,
	    255), BT_HCI_CMD_MAX);
	CHECK_EQ(out[3], 255);
	CHECK_MEM(out + 4, params, 255);
	CHECK_EQ(btHciCmdEncode(out, BT_HCI_CMD_MAX - 1, BT_BCM_WRITE_RAM,
	    params, 255), 0);
	CHECK_EQ(btHciCmdEncode(out, sizeof(out), BT_BCM_WRITE_RAM, params,
	    256), 0);
	CHECK_EQ(btHciCmdEncode(NULL, sizeof(out), BT_HCI_RESET, NULL, 0), 0);
	CHECK_EQ(btHciCmdEncode(out, 3, BT_HCI_RESET, NULL, 0), 0);
}

/* Opcode constants against the values of docs/chip.md. */
static void
testOpcodes(void)
{
	CHECK_EQ(BT_HCI_OPCODE(0x3f, 0x02e), 0xfc2e);
	CHECK_EQ(BT_HCI_RESET, 0x0c03);
	CHECK_EQ(BT_HCI_READ_LOCAL_VERSION, 0x1001);
	CHECK_EQ(BT_HCI_READ_BD_ADDR, 0x1009);
	CHECK_EQ(BT_HCI_READ_LOCAL_NAME, 0x0c14);
	CHECK_EQ(BT_BCM_WRITE_BD_ADDR, 0xfc01);
	CHECK_EQ(BT_BCM_UPDATE_BAUD, 0xfc18);
	CHECK_EQ(BT_BCM_SET_SLEEP, 0xfc27);
	CHECK_EQ(BT_BCM_DOWNLOAD_MINIDRIVER, 0xfc2e);
	CHECK_EQ(BT_BCM_WRITE_UART_CLOCK, 0xfc45);
	CHECK_EQ(BT_BCM_WRITE_RAM, 0xfc4c);
	CHECK_EQ(BT_BCM_LAUNCH_RAM, 0xfc4e);
	CHECK_EQ(BT_BCM_READ_VERBOSE, 0xfc79);
}

/* Event decoding and its refusals. */
static void
testEvent(void)
{
	static const uint8_t done[] = { 0x04, 0x0e, 0x04, 0x01, 0x03, 0x0c,
	    0x00 };
	uint8_t longer[8], shorter[6];
	struct btHciEvent ev;

	memset(&ev, 0, sizeof(ev));
	CHECK_EQ(btHciEventDecode(done, sizeof(done), &ev), 0);
	CHECK_EQ(ev.code, 0x0e);
	CHECK_EQ(ev.paramLen, 4);
	CHECK(ev.params == done + 3);
	memcpy(longer, done, 7);
	longer[7] = 0;
	CHECK_EQ(btHciEventDecode(longer, 8, &ev), -1);
	memcpy(shorter, done, 6);
	CHECK_EQ(btHciEventDecode(shorter, 6, &ev), -1);
	CHECK_EQ(btHciEventDecode(done, 2, &ev), -1);
	CHECK_EQ(btHciEventDecode(done, 0, &ev), -1);
	CHECK_EQ(btHciEventDecode(NULL, 7, &ev), -1);
	CHECK_EQ(btHciEventDecode(done, 7, NULL), -1);
	longer[0] = 0x02;			/* ACL, not an event */
	CHECK_EQ(btHciEventDecode(longer, 7, &ev), -1);
	/* An event without parameters is fine. */
	{
		static const uint8_t empty[] = { 0x04, 0x13, 0x00 };

		CHECK_EQ(btHciEventDecode(empty, 3, &ev), 0);
		CHECK_EQ(ev.paramLen, 0);
	}
}

/* Command Complete and Command Status to a result. */
static void
testResult(void)
{
	static const uint8_t cc[] = { 0x04, 0x0e, 0x0a, 0x01, 0x09, 0x10,
	    0x00, 0xac, 0x1f, 0x00, 0xc0, 0x45, 0x43 };
	static const uint8_t ccBad[] = { 0x04, 0x0e, 0x04, 0x01, 0x4c, 0xfc,
	    0x12 };
	static const uint8_t st[] = { 0x04, 0x0f, 0x04, 0x00, 0x01, 0x01,
	    0xfc };
	static const uint8_t stBad[] = { 0x04, 0x0f, 0x04, 0x0c, 0x01, 0x01,
	    0xfc };
	static const uint8_t shortCc[] = { 0x04, 0x0e, 0x03, 0x01, 0x03, 0x0c };
	static const uint8_t shortSt[] = { 0x04, 0x0f, 0x03, 0x00, 0x01, 0x01 };
	static const uint8_t other[] = { 0x04, 0x05, 0x04, 0x00, 0x01, 0x00,
	    0x13 };
	struct btHciEvent ev;
	struct btHciCmdResult res;

	CHECK_EQ(btHciEventDecode(cc, sizeof(cc), &ev), 0);
	CHECK_EQ(btHciCmdResultDecode(&ev, &res), 0);
	CHECK_EQ(res.opcode, 0x1009);
	CHECK_EQ(res.status, 0);
	CHECK_EQ(res.retLen, 6);
	CHECK_MEM(res.ret, cc + 7, 6);
	CHECK_EQ(btHciEventDecode(ccBad, sizeof(ccBad), &ev), 0);
	CHECK_EQ(btHciCmdResultDecode(&ev, &res), 0);
	CHECK_EQ(res.opcode, 0xfc4c);
	CHECK_EQ(res.status, 0x12);
	CHECK_EQ(res.retLen, 0);
	CHECK_EQ(btHciEventDecode(st, sizeof(st), &ev), 0);
	CHECK_EQ(btHciCmdResultDecode(&ev, &res), 0);
	CHECK_EQ(res.opcode, 0xfc01);
	CHECK_EQ(res.status, 0);
	CHECK_EQ(res.retLen, 0);
	CHECK_EQ(btHciEventDecode(stBad, sizeof(stBad), &ev), 0);
	CHECK_EQ(btHciCmdResultDecode(&ev, &res), 0);
	CHECK_EQ(res.status, 0x0c);
	CHECK_EQ(btHciEventDecode(shortCc, sizeof(shortCc), &ev), 0);
	CHECK_EQ(btHciCmdResultDecode(&ev, &res), -1);
	CHECK_EQ(btHciEventDecode(shortSt, sizeof(shortSt), &ev), 0);
	CHECK_EQ(btHciCmdResultDecode(&ev, &res), -1);
	CHECK_EQ(btHciEventDecode(other, sizeof(other), &ev), 0);
	CHECK_EQ(btHciCmdResultDecode(&ev, &res), -1);
	CHECK_EQ(btHciCmdResultDecode(NULL, &res), -1);
	CHECK_EQ(btHciCmdResultDecode(&ev, NULL), -1);
}

/* Read_Local_Version reply of docs/chip.md and the baud parameters. */
static void
testVersionAndBaud(void)
{
	static const uint8_t ret[] = { 0x06, 0x00, 0x00, 0x06, 0x0f, 0x00,
	    0x19, 0x61 };
	static const uint8_t b3m[] = { 0x00, 0x00, 0xc0, 0xc6, 0x2d, 0x00 };
	static const uint8_t b115[] = { 0x00, 0x00, 0x00, 0xc2, 0x01, 0x00 };
	static const uint8_t b921[] = { 0x00, 0x00, 0x00, 0x10, 0x0e, 0x00 };
	struct btHciVersion v;
	uint8_t p[6];

	CHECK_EQ(btHciVersionDecode(ret, sizeof(ret), &v), 0);
	CHECK_EQ(v.hciVersion, 6);
	CHECK_EQ(v.hciRevision, 0);
	CHECK_EQ(v.lmpVersion, 6);
	CHECK_EQ(v.manufacturer, 0x000f);
	CHECK_EQ(v.lmpSubversion, 0x6119);
	CHECK_EQ(btHciVersionDecode(ret, 7, &v), -1);
	CHECK_EQ(btHciVersionDecode(NULL, 8, &v), -1);
	CHECK_EQ(btHciVersionDecode(ret, 8, NULL), -1);
	CHECK_EQ(btHciBaudParams(p, 3000000), 6);
	CHECK_MEM(p, b3m, 6);
	CHECK_EQ(btHciBaudParams(p, 115200), 6);
	CHECK_MEM(p, b115, 6);
	CHECK_EQ(btHciBaudParams(p, 921600), 6);
	CHECK_MEM(p, b921, 6);
	CHECK_EQ(btHciBaudParams(p, 0x12345678u), 6);
	CHECK(p[2] == 0x78 && p[3] == 0x56 && p[4] == 0x34 && p[5] == 0x12);
}

int
main(void)
{
	testEncode();
	testOpcodes();
	testEvent();
	testResult();
	testVersionAndBaud();
	return (testDone("test_bthci"));
}
