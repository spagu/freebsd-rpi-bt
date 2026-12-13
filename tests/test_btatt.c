/*
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 The freebsd-rpi-bt authors
 *
 * Host tests of lib/btatt.c: ATT request encoding, response and error
 * decoding, the sorting of PDUs a peer sends, error names.
 */

#include "btatt.h"
#include "testlib.h"

/* The four encoders: bytes, length, refusal of a short buffer. */
static void
testEncode(void)
{
	static const uint8_t mtu[] = { 0x02, 0x17, 0x00 };
	static const uint8_t rbt[] = { 0x08, 0x01, 0x00, 0xff, 0xff, 0x00,
	    0x2a };
	static const uint8_t err[] = { 0x01, 0x10, 0x34, 0x12, 0x06 };
	uint8_t b[8];

	CHECK_EQ(btAttMtuRequest(b, sizeof(b), BT_ATT_MTU_MIN), 3);
	CHECK_MEM(b, mtu, sizeof(mtu));
	CHECK_EQ(btAttMtuRequest(b, sizeof(b), 0x0201), 3);
	CHECK_EQ(b[1], 0x01);
	CHECK_EQ(b[2], 0x02);
	CHECK_EQ(btAttMtuRequest(b, 2, 23), 0);
	CHECK_EQ(btAttMtuRequest(NULL, 8, 23), 0);

	CHECK_EQ(btAttReadByTypeRequest(b, sizeof(b), 0x0001, 0xffff,
	    BT_ATT_UUID_DEVICE_NAME), 7);
	CHECK_MEM(b, rbt, sizeof(rbt));
	CHECK_EQ(btAttReadByTypeRequest(b, 6, 1, 2, 3), 0);
	CHECK_EQ(btAttReadByTypeRequest(NULL, 8, 1, 2, 3), 0);

	CHECK_EQ(btAttErrorResponse(b, sizeof(b), 0x10, 0x1234,
	    BT_ATT_ERR_NOT_SUPPORTED), 5);
	CHECK_MEM(b, err, sizeof(err));
	CHECK_EQ(btAttErrorResponse(b, 4, 1, 2, 3), 0);
	CHECK_EQ(btAttErrorResponse(NULL, 8, 1, 2, 3), 0);

	CHECK_EQ(btAttConfirmation(b, sizeof(b)), 1);
	CHECK_EQ(b[0], 0x1e);
	CHECK_EQ(btAttConfirmation(b, 0), 0);
	CHECK_EQ(btAttConfirmation(NULL, 1), 0);
}

/* Exchange MTU Response and Error Response. */
static void
testDecodeSimple(void)
{
	static const uint8_t mtu[] = { 0x03, 0xf7, 0x00 };
	static const uint8_t err[] = { 0x01, 0x08, 0x01, 0x00, 0x0a };
	struct btAttError e;
	uint16_t m = 0;

	CHECK_EQ(btAttMtuResponseDecode(mtu, sizeof(mtu), &m), 0);
	CHECK_EQ(m, 247);
	CHECK_EQ(btAttMtuResponseDecode(mtu, 2, &m), -1);
	CHECK_EQ(btAttMtuResponseDecode(mtu, 4, &m), -1);
	CHECK_EQ(btAttMtuResponseDecode(err, 3, &m), -1);
	CHECK_EQ(btAttMtuResponseDecode(NULL, 3, &m), -1);
	CHECK_EQ(btAttMtuResponseDecode(mtu, 3, NULL), -1);

	CHECK_EQ(btAttErrorDecode(err, sizeof(err), &e), 0);
	CHECK_EQ(e.reqOpcode, 0x08);
	CHECK_EQ(e.handle, 0x0001);
	CHECK_EQ(e.code, 0x0a);
	CHECK_EQ(btAttErrorDecode(err, 4, &e), -1);
	CHECK_EQ(btAttErrorDecode(err, 6, &e), -1);
	CHECK_EQ(btAttErrorDecode(mtu, 3, &e), -1);
	{
		static const uint8_t notErr[] = { 0x03, 1, 2, 3, 4 };

		CHECK_EQ(btAttErrorDecode(notErr, 5, &e), -1);
	}
	CHECK_EQ(btAttErrorDecode(NULL, 5, &e), -1);
	CHECK_EQ(btAttErrorDecode(err, 5, NULL), -1);
}

/* Read By Type Response: one entry, several, every malformed shape. */
static void
testReadByType(void)
{
	static const uint8_t one[] = { 0x09, 0x07, 0x03, 0x00, 'r', 'p',
	    'i', 'b', 't' };
	static const uint8_t two[] = { 0x09, 0x04, 0x03, 0x00, 'a', 'b',
	    0x05, 0x00, 'c', 'd' };
	static const uint8_t empty[] = { 0x09, 0x02, 0x07, 0x00 };
	static const uint8_t ragged[] = { 0x09, 0x04, 0x03, 0x00, 'a', 'b',
	    0x05 };
	static const uint8_t shortEntry[] = { 0x09, 0x01, 0x03 };
	static const uint8_t noList[] = { 0x09, 0x04 };
	static const uint8_t wrongOp[] = { 0x0b, 0x04, 0x03, 0x00, 'a', 'b' };
	struct btAttReadByType r;

	CHECK_EQ(btAttReadByTypeDecode(one, sizeof(one), &r), 0);
	CHECK_EQ(r.handle, 3);
	CHECK_EQ(r.valueLen, 5);
	CHECK_MEM(r.value, "rpibt", 5);
	CHECK_EQ(r.entries, 1);
	CHECK_EQ(btAttReadByTypeDecode(two, sizeof(two), &r), 0);
	CHECK_EQ(r.entries, 2);
	CHECK_EQ(r.valueLen, 2);
	CHECK_MEM(r.value, "ab", 2);
	CHECK_EQ(btAttReadByTypeDecode(empty, sizeof(empty), &r), 0);
	CHECK_EQ(r.valueLen, 0);
	CHECK_EQ(r.handle, 7);
	CHECK_EQ(btAttReadByTypeDecode(ragged, sizeof(ragged), &r), -1);
	CHECK_EQ(btAttReadByTypeDecode(shortEntry, sizeof(shortEntry), &r),
	    -1);
	CHECK_EQ(btAttReadByTypeDecode(noList, sizeof(noList), &r), -1);
	CHECK_EQ(btAttReadByTypeDecode(wrongOp, sizeof(wrongOp), &r), -1);
	CHECK_EQ(btAttReadByTypeDecode(one, 1, &r), -1);
	CHECK_EQ(btAttReadByTypeDecode(NULL, 9, &r), -1);
	CHECK_EQ(btAttReadByTypeDecode(one, sizeof(one), NULL), -1);
}

/* Sorting while Exchange MTU waits. */
static void
testClassify(void)
{
	static const uint8_t rsp[] = { 0x03, 0x17, 0x00 };
	static const uint8_t errOurs[] = { 0x01, 0x02, 0x00, 0x00, 0x06 };
	static const uint8_t errOther[] = { 0x01, 0x08, 0x00, 0x00, 0x06 };
	static const uint8_t errShort[] = { 0x01 };
	static const uint8_t notify[] = { 0x1b, 0x03, 0x00, 0x01 };
	static const uint8_t multi[] = { 0x23 };
	static const uint8_t writeCmd[] = { 0x52, 0x03, 0x00, 0x01 };
	static const uint8_t signedCmd[] = { 0xd2 };
	static const uint8_t indicate[] = { 0x1d, 0x03, 0x00, 0x01 };
	static const uint8_t peerMtu[] = { 0x02, 0x17, 0x00 };
	static const uint8_t peerRead[] = { 0x10, 0x01, 0x00, 0xff, 0xff,
	    0x00, 0x28 };
	static const uint8_t unknown[] = { 0x3f };
	static const uint8_t rsps[] = { 0x05, 0x07, 0x09, 0x0b, 0x0d, 0x0f,
	    0x11, 0x13, 0x17, 0x19, 0x21, 0x1e };
	size_t i;

#define KIND(p, n)	btAttClassify((p), (n), BT_ATT_MTU_REQ, BT_ATT_MTU_RSP)
	CHECK_EQ(KIND(rsp, sizeof(rsp)), BT_ATT_ANSWER);
	CHECK_EQ(KIND(errOurs, sizeof(errOurs)), BT_ATT_ERROR);
	CHECK_EQ(KIND(errOther, sizeof(errOther)), BT_ATT_BAD);
	CHECK_EQ(KIND(errShort, sizeof(errShort)), BT_ATT_BAD);
	CHECK_EQ(KIND(notify, sizeof(notify)), BT_ATT_IGNORE);
	CHECK_EQ(KIND(multi, sizeof(multi)), BT_ATT_IGNORE);
	CHECK_EQ(KIND(writeCmd, sizeof(writeCmd)), BT_ATT_IGNORE);
	CHECK_EQ(KIND(signedCmd, sizeof(signedCmd)), BT_ATT_IGNORE);
	CHECK_EQ(KIND(indicate, sizeof(indicate)), BT_ATT_INDICATION);
	CHECK_EQ(KIND(peerMtu, sizeof(peerMtu)), BT_ATT_REQUEST);
	CHECK_EQ(KIND(peerRead, sizeof(peerRead)), BT_ATT_REQUEST);
	CHECK_EQ(KIND(unknown, sizeof(unknown)), BT_ATT_REQUEST);
	for (i = 0; i < sizeof(rsps); i++)
		CHECK_EQ(KIND(&rsps[i], 1), BT_ATT_BAD);
	CHECK_EQ(KIND(rsp, 0), BT_ATT_BAD);
	CHECK_EQ(KIND(NULL, 3), BT_ATT_BAD);
#undef KIND
	/* The same response opcode is the answer when it was asked for. */
	CHECK_EQ(btAttClassify(&rsps[2], 1, BT_ATT_READ_BY_TYPE_REQ,
	    BT_ATT_READ_BY_TYPE_RSP), BT_ATT_ANSWER);
}

/* ATT_MTU in use and error names. */
static void
testMtuAndNames(void)
{

	CHECK_EQ(btAttMtuUsed(23, 247), 23);
	CHECK_EQ(btAttMtuUsed(247, 185), 185);
	CHECK_EQ(btAttMtuUsed(100, 5), BT_ATT_MTU_MIN);
	CHECK_EQ(btAttMtuUsed(0, 0), BT_ATT_MTU_MIN);
	CHECK_STR(btAttErrorText(0x01), "Invalid Handle");
	CHECK_STR(btAttErrorText(0x05), "Insufficient Authentication");
	CHECK_STR(btAttErrorText(0x06), "Request Not Supported");
	CHECK_STR(btAttErrorText(0x0a), "Attribute Not Found");
	CHECK_STR(btAttErrorText(0x0f), "Insufficient Encryption");
	CHECK_STR(btAttErrorText(0x13), "Value Not Allowed");
	CHECK_STR(btAttErrorText(0x00), "Reserved");
	CHECK_STR(btAttErrorText(0x14), "Reserved");
	CHECK_STR(btAttErrorText(0x7f), "Reserved");
	CHECK_STR(btAttErrorText(0x80), "Application Error");
	CHECK_STR(btAttErrorText(0x9f), "Application Error");
	CHECK_STR(btAttErrorText(0xa0), "Reserved");
	CHECK_STR(btAttErrorText(0xdf), "Reserved");
	CHECK_STR(btAttErrorText(0xe0), "Profile Error");
	CHECK_STR(btAttErrorText(0xff), "Profile Error");
}

/* The responder: Exchange MTU, the name read, refusals, silence. */
static void
testServe(void)
{
	static const uint8_t mtuReq[] = { 0x02, 0xf7, 0x00 };
	static const uint8_t mtuBad[] = { 0x02, 0xf7 };
	static const uint8_t rbtName[] = { 0x08, 0x01, 0x00, 0xff, 0xff,
	    0x00, 0x2a };
	static const uint8_t rbtOther[] = { 0x08, 0x01, 0x00, 0xff, 0xff,
	    0x03, 0x28 };
	static const uint8_t rbtAbove[] = { 0x08, 0x04, 0x00, 0xff, 0xff,
	    0x00, 0x2a };
	static const uint8_t rbtZero[] = { 0x08, 0x00, 0x00, 0xff, 0xff,
	    0x00, 0x2a };
	static const uint8_t rbtBackwards[] = { 0x08, 0x05, 0x00, 0x02, 0x00,
	    0x00, 0x2a };
	static const uint8_t rbtShort[] = { 0x08, 0x01, 0x00 };
	uint8_t rbt128[21] = { 0x08, 0x01, 0x00, 0xff, 0xff };
	static const uint8_t findInfo[] = { 0x04, 0x01, 0x00, 0xff, 0xff };
	static const uint8_t quiet[] = { 0x52, 0x1b, 0x1d, 0x23, 0x01, 0x03,
	    0x1e };
	static const uint8_t mtuRsp[] = { 0x03, 0x00, 0x02 };
	static const uint8_t nameRsp[] = { 0x09, 0x07, 0x03, 0x00, 'r', 'p',
	    'i', 'b', 't' };
	uint8_t name[300], b[600];
	struct btAttServer s;
	size_t i, n;

	memset(&s, 0, sizeof(s));
	s.name = (const uint8_t *)"rpibt";
	s.nameLen = 5;
	s.rxMtu = 512;
	s.attMtu = BT_ATT_MTU_MIN;
	CHECK_EQ(btAttServe(&s, mtuReq, sizeof(mtuReq), b, sizeof(b)), 3);
	CHECK_MEM(b, mtuRsp, sizeof(mtuRsp));
	CHECK_EQ(s.attMtu, 247);
	CHECK_EQ(s.clientMtu, 247);
	CHECK_EQ(btAttServe(&s, rbtName, sizeof(rbtName), b, sizeof(b)), 9);
	CHECK_MEM(b, nameRsp, sizeof(nameRsp));
	CHECK_EQ(s.nameReads, 1);
	CHECK_EQ(s.requests, 2);

	/* The value is cut to ATT_MTU - 4, to 253 and to the buffer. */
	memset(name, 'x', sizeof(name));
	s.name = name;
	s.nameLen = sizeof(name);
	s.attMtu = BT_ATT_MTU_MIN;
	CHECK_EQ(btAttServe(&s, rbtName, sizeof(rbtName), b, sizeof(b)), 23);
	CHECK_EQ(b[1], 21);
	s.attMtu = 512;
	CHECK_EQ(btAttServe(&s, rbtName, sizeof(rbtName), b, sizeof(b)), 257);
	CHECK_EQ(b[1], 255);
	CHECK_EQ(btAttServe(&s, rbtName, sizeof(rbtName), b, 30), 30);
	CHECK_EQ(b[1], 28);
	CHECK_EQ(btAttServe(&s, rbtName, sizeof(rbtName), b, 3), 0);

	/* Error Responses: wrong type, range, malformed, unknown request. */
	CHECK_EQ(btAttServe(&s, rbtOther, sizeof(rbtOther), b, sizeof(b)), 5);
	CHECK_EQ(b[0], BT_ATT_ERROR_RSP);
	CHECK_EQ(b[1], BT_ATT_READ_BY_TYPE_REQ);
	CHECK_EQ(b[2], 0x01);
	CHECK_EQ(b[4], BT_ATT_ERR_NOT_FOUND);
	CHECK_EQ(btAttServe(&s, rbtAbove, sizeof(rbtAbove), b, sizeof(b)), 5);
	CHECK_EQ(b[2], 0x04);
	CHECK_EQ(b[4], BT_ATT_ERR_NOT_FOUND);
	CHECK_EQ(btAttServe(&s, rbtZero, sizeof(rbtZero), b, sizeof(b)), 5);
	CHECK_EQ(b[4], BT_ATT_ERR_INVALID_HANDLE);
	CHECK_EQ(btAttServe(&s, rbtBackwards, sizeof(rbtBackwards), b,
	    sizeof(b)), 5);
	CHECK_EQ(b[2], 0x05);
	CHECK_EQ(b[4], BT_ATT_ERR_INVALID_HANDLE);
	CHECK_EQ(btAttServe(&s, rbtShort, sizeof(rbtShort), b, sizeof(b)), 5);
	CHECK_EQ(b[4], BT_ATT_ERR_INVALID_PDU);
	CHECK_EQ(btAttServe(&s, rbt128, sizeof(rbt128), b, sizeof(b)), 5);
	CHECK_EQ(b[4], BT_ATT_ERR_NOT_FOUND);
	CHECK_EQ(btAttServe(&s, mtuBad, sizeof(mtuBad), b, sizeof(b)), 5);
	CHECK_EQ(b[1], BT_ATT_MTU_REQ);
	CHECK_EQ(b[4], BT_ATT_ERR_INVALID_PDU);
	CHECK_EQ(btAttServe(&s, findInfo, sizeof(findInfo), b, sizeof(b)), 5);
	CHECK_EQ(b[1], 0x04);
	CHECK_EQ(b[4], BT_ATT_ERR_NOT_SUPPORTED);
	CHECK_EQ(s.nameReads, 4);
	CHECK_EQ(s.requests, 13);

	/* Commands, notifications, indications, responses: no reply. */
	for (i = 0; i < sizeof(quiet); i++)
		CHECK_EQ(btAttServe(&s, &quiet[i], 1, b, sizeof(b)), 0);
	CHECK_EQ(s.requests, 13);
	CHECK_EQ(btAttServe(&s, mtuReq, 0, b, sizeof(b)), 0);
	CHECK_EQ(btAttServe(&s, NULL, 3, b, sizeof(b)), 0);
	CHECK_EQ(btAttServe(NULL, mtuReq, 3, b, sizeof(b)), 0);
	CHECK_EQ(btAttServe(&s, mtuReq, 3, NULL, sizeof(b)), 0);
	n = btAttServe(&s, mtuReq, 3, b, 2);
	CHECK_EQ(n, 0);

	/* A client MTU below the minimum still gives 23. */
	{
		static const uint8_t tiny[] = { 0x02, 0x05, 0x00 };

		CHECK_EQ(btAttServe(&s, tiny, sizeof(tiny), b, sizeof(b)), 3);
		CHECK_EQ(s.attMtu, BT_ATT_MTU_MIN);
	}
	CHECK_EQ(btAttMtuResponse(b, sizeof(b), 0x0102), 3);
	CHECK_EQ(b[0], BT_ATT_MTU_RSP);
	CHECK_EQ(b[1], 0x02);
	CHECK_EQ(btAttMtuResponse(b, 2, 23), 0);
	CHECK_EQ(btAttMtuResponse(NULL, 3, 23), 0);
}

int
main(void)
{

	testEncode();
	testDecodeSimple();
	testReadByType();
	testClassify();
	testMtuAndNames();
	testServe();
	return (testDone("test_btatt"));
}
