/*
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 The freebsd-rpi-bt authors
 *
 * tools/rpibtatt.c (main renamed to rpibtattMain) in a child process with
 * socket(2), connect(2), send(2), recv(2) and poll(2) replaced by a
 * scripted peer: the socket address, the PDUs sent, answers, ATT errors,
 * PDUs of the peer in between, malformed PDUs, timeouts, failures of every
 * call, command line errors.
 */

#include <sys/types.h>
#include <sys/socket.h>

#include <errno.h>
#include <stdarg.h>
#include <fcntl.h>
#include <poll.h>
#include <sysexits.h>

#include "../testlib.h"
#include "stubrun.h"

#define L2CAP_SOCKET_CHECKED
#include "inc/bluetooth.h"

int rpibtattMain(int argc, char **argv);

enum rxKind { RX_PDU, RX_TIMEOUT, RX_EOF, RX_ERR };

/* What the peer does, one entry per poll/recv; copied into the child. */
static struct {
	int		failSocket;	/* errno of socket(), 0 none */
	int		failConnect;	/* errno of connect(), 0 none */
	int		failSendAt;	/* the n-th send fails, 0 never */
	int		failPoll;	/* poll() returns -1 */
	int		sends;
	int		n;
	int		pos;
	struct {
		enum rxKind	kind;
		uint8_t		b[16];
		size_t		len;
	} rx[8];
} peer;

static struct runResult r;

/* Log the bytes as hex after a prefix. */
static void
logBytes(const char *what, const uint8_t *b, size_t n)
{
	char text[64];
	size_t i;

	text[0] = '\0';
	for (i = 0; i < n && i < 30; i++)
		snprintf(text + 2 * i, 3, "%02x", b[i]);
	stubLog("%s %s", what, text);
}

int
socket(int domain, int type, int proto)
{

	stubLog("socket %d %d %d", domain == PF_BLUETOOTH, type ==
	    SOCK_SEQPACKET, proto);
	if (peer.failSocket != 0) {
		errno = peer.failSocket;
		return (-1);
	}
	return (open("/dev/null", O_RDWR));
}

int
connect(int fd, const struct sockaddr *a, socklen_t len)
{
	const struct sockaddr_l2cap *sa = (const struct sockaddr_l2cap *)a;

	(void)fd;
	stubLog("connect len %u/%u family %d psm %u cid %u type %u", len,
	    sa->l2cap_len, sa->l2cap_family == AF_BLUETOOTH, sa->l2cap_psm,
	    sa->l2cap_cid, sa->l2cap_bdaddr_type);
	logBytes("addr", sa->l2cap_bdaddr.b, 6);
	if (peer.failConnect != 0) {
		errno = peer.failConnect;
		return (-1);
	}
	return (0);
}

ssize_t
send(int fd, const void *buf, size_t len, int flags)
{

	(void)fd;
	(void)flags;
	logBytes("send", buf, len);
	if (++peer.sends == peer.failSendAt) {
		errno = EPIPE;
		return (-1);
	}
	return ((ssize_t)len);
}

int
poll(struct pollfd *p, nfds_t n, int ms)
{

	(void)n;
	if (peer.failPoll) {
		errno = EINVAL;
		return (-1);
	}
	if (peer.pos >= peer.n || peer.rx[peer.pos].kind == RX_TIMEOUT) {
		stubLog("poll timeout %d", ms);
		peer.pos++;
		return (0);
	}
	p->revents = POLLIN;
	return (1);
}

ssize_t
recv(int fd, void *buf, size_t len, int flags)
{
	int i = peer.pos++;

	(void)fd;
	(void)flags;
	if (peer.rx[i].kind == RX_EOF)
		return (0);
	if (peer.rx[i].kind == RX_ERR) {
		errno = ECONNRESET;
		return (-1);
	}
	CHECK(len >= peer.rx[i].len);
	memcpy(buf, peer.rx[i].b, peer.rx[i].len);
	return ((ssize_t)peer.rx[i].len);
}

/* Fresh peer with no answers queued. */
static void
peerReset(void)
{

	memset(&peer, 0, sizeof(peer));
}

/* Queue one entry; for RX_PDU the octets follow as ints, ended by -1. */
static void
peerAdd(enum rxKind kind, ...)
{
	va_list ap;
	int v;

	peer.rx[peer.n].kind = kind;
	va_start(ap, kind);
	while ((v = va_arg(ap, int)) >= 0)
		peer.rx[peer.n].b[peer.rx[peer.n].len++] = (uint8_t)v;
	va_end(ap);
	peer.n++;
}

#define PDU(...)	peerAdd(RX_PDU, __VA_ARGS__, -1)

/* Run a command line in a child against the queued peer. */
static void
run(const char *line)
{

	stubLogReset();
	CHECK(stubRunLine(rpibtattMain, line, &r) == 0);
}

/* The child's stdout must equal want; print both when not. */
#define OUT(want)	outIs(want, __LINE__)

static void
outIs(const char *want, int line)
{

	testAsserts++;
	if (strcmp(want, r.out) != 0) {
		printf("FAIL line %d: stdout\n--- want\n%s--- got\n%s", line,
		    want, r.out);
		testFails++;
	}
}

/* Exit status and a text on stderr. */
static void
failsWith(int status, const char *text)
{

	CHECK_EQ(r.status, status);
	CHECK(strstr(r.err, text) != NULL);
	if (strstr(r.err, text) == NULL)
		printf("  stderr: %s\n", r.err);
}

#define ADDR	"-a b8:27:eb:aa:bb:cc"

/* Exchange MTU only: socket address, request, prose. */
static void
testMtu(void)
{

	peerReset();
	PDU(0x03, 0xf7, 0x00);
	run(ADDR);
	CHECK_EQ(r.status, 0);
	CHECK_STR(r.err, "");
	CHECK_STR(stubLogText(),
	    "socket 1 1 135\n"
	    "connect len 14/14 family 1 psm 0 cid 4 type 1\n"
	    "addr ccbbaaeb27b8\n"
	    "send 021700\n");
	OUT("peer:       b8:27:eb:aa:bb:cc public\n"
	    "channel:    ATT (CID 4) open\n"
	    "mtu:        client 23, server 247, in use 23\n");

	peerReset();
	PDU(0x03, 0x17, 0x00);
	run(ADDR " -q -t random -m 517");
	CHECK_EQ(r.status, 0);
	CHECK(strstr(stubLogText(), "type 2\n") != NULL);
	CHECK(strstr(stubLogText(), "send 020502\n") != NULL);
	OUT("connect=ok\nmtu=ok\nclientMtu=517\nserverMtu=23\nattMtu=23\n"
	    "otherPdus=0\n");
}

/* Exchange MTU and the Device Name. */
static void
testName(void)
{

	peerReset();
	PDU(0x03, 0xb9, 0x00);
	PDU(0x09, 0x07, 0x03, 0x00, 'r', 'p', 'i', 'b', 't');
	run(ADDR " -n -m 247 -q");
	CHECK_EQ(r.status, 0);
	CHECK(strstr(stubLogText(), "send 080100ffff002a\n") != NULL);
	OUT("connect=ok\nmtu=ok\nclientMtu=247\nserverMtu=185\nattMtu=185\n"
	    "name=ok\nnameHandle=0x0003\ndeviceName=rpibt\notherPdus=0\n");

	/* Control bytes become '?', UTF-8 stays, a NUL ends the text. */
	peerReset();
	PDU(0x03, 0x17, 0x00);
	PDU(0x09, 0x08, 0x2a, 0x00, 'a', 0x01, 0xc3, 0xa9, 0x00, 'z');
	run(ADDR " -n");
	CHECK_EQ(r.status, 0);
	CHECK(strstr(r.out, "name:       handle 0x002a, \"a?\xc3\xa9\"\n") !=
	    NULL);

	peerReset();
	PDU(0x03, 0x17, 0x00);
	PDU(0x01, 0x08, 0x01, 0x00, 0x05);
	run(ADDR " -n");
	CHECK_EQ(r.status, 0);
	CHECK(strstr(r.out, "name:       error Insufficient Authentication "
	    "(0x05), handle 0x0001\n") != NULL);

	peerReset();
	PDU(0x03, 0x17, 0x00);
	PDU(0x01, 0x08, 0x01, 0x00, 0x0a);
	run(ADDR " -n -q");
	CHECK_EQ(r.status, 0);
	CHECK(strstr(r.out, "name=error\nnameError=0x0a\n"
	    "nameErrorHandle=0x0001\notherPdus=0\n") != NULL);

	/* Without -n no second request. */
	peerReset();
	PDU(0x03, 0x17, 0x00);
	run(ADDR);
	CHECK_EQ(stubLogCount("send"), 1);
}

/* An Error Response to Exchange MTU: ATT_MTU stays 23, the name follows. */
static void
testMtuError(void)
{

	peerReset();
	PDU(0x01, 0x02, 0x00, 0x00, 0x06);
	PDU(0x09, 0x04, 0x03, 0x00, 'x', 'y');
	run(ADDR " -q -n");
	CHECK_EQ(r.status, 0);
	OUT("connect=ok\nmtu=error\nmtuError=0x06\nmtuErrorHandle=0x0000\n"
	    "attMtu=23\nname=ok\nnameHandle=0x0003\ndeviceName=xy\n"
	    "otherPdus=0\n");

	peerReset();
	PDU(0x01, 0x02, 0x00, 0x00, 0x06);
	run(ADDR);
	CHECK_EQ(r.status, 0);
	CHECK(strstr(r.out, "mtu:        error Request Not Supported (0x06), "
	    "handle 0x0000\n            in use 23\n") != NULL);
}

/* PDUs of the peer while a request waits. */
static void
testPeerTraffic(void)
{

	peerReset();
	PDU(0x1d, 0x03, 0x00, 0x01);			/* indication */
	PDU(0x1b, 0x03, 0x00, 0x02);			/* notification */
	PDU(0x10, 0x01, 0x00, 0xff, 0xff, 0x00, 0x28);	/* its request */
	PDU(0x52, 0x03, 0x00, 0x01);			/* write command */
	PDU(0x03, 0x17, 0x00);
	run(ADDR);
	CHECK_EQ(r.status, 0);
	CHECK_STR(stubLogText(),
	    "socket 1 1 135\n"
	    "connect len 14/14 family 1 psm 0 cid 4 type 1\n"
	    "addr ccbbaaeb27b8\n"
	    "send 021700\n"
	    "send 1e\n"
	    "send 0110000006\n");
	CHECK(strstr(r.out, "other:      4 PDUs of the peer confirmed, "
	    "refused or skipped\n") != NULL);

	peerReset();
	PDU(0x1d, 0x03, 0x00, 0x01);
	PDU(0x03, 0x17, 0x00);
	run(ADDR " -q");
	CHECK(strstr(r.out, "otherPdus=1\n") != NULL);

	/* Confirmation or refusal cannot be sent. */
	peerReset();
	peer.failSendAt = 2;
	PDU(0x1d, 0x03, 0x00, 0x01);
	run(ADDR);
	failsWith(EX_IOERR, "send");
	peerReset();
	peer.failSendAt = 2;
	PDU(0x04, 0x01, 0x00, 0xff, 0xff);
	run(ADDR);
	failsWith(EX_IOERR, "send");
}

/* Malformed or unrelated answers: EX_PROTOCOL. */
static void
testMalformed(void)
{

	peerReset();
	PDU(0x05, 0x01, 0x01, 0x00, 0x00, 0x28);
	run(ADDR);
	failsWith(EX_PROTOCOL, "unexpected PDU: opcode 0x05, 6 octets");
	peerReset();
	PDU(0x01, 0x08, 0x00, 0x00, 0x06);	/* error for another request */
	run(ADDR);
	failsWith(EX_PROTOCOL, "unexpected PDU: opcode 0x01");
	peerReset();
	PDU(0x03, 0x17);
	run(ADDR);
	failsWith(EX_PROTOCOL, "malformed Exchange MTU Response, 2 octets");
	peerReset();
	PDU(0x01, 0x02, 0x00);
	run(ADDR " -q");
	failsWith(EX_PROTOCOL, "mtu: malformed Error Response, 3 octets");
	CHECK(strstr(r.out, "otherPdus=0\n") != NULL);
	peerReset();
	PDU(0x03, 0x17, 0x00);
	PDU(0x09, 0x04, 0x03);
	run(ADDR " -n");
	failsWith(EX_PROTOCOL, "malformed Read By Type Response, 3 octets");
}

/* Silence, a closed channel, failed calls. */
static void
testFailures(void)
{

	peerReset();
	run(ADDR);
	failsWith(EX_UNAVAILABLE, "no answer to opcode 0x02 within 30 s");
	CHECK(strstr(stubLogText(), "poll timeout 30000\n") != NULL);
	peerReset();
	PDU(0x03, 0x17, 0x00);
	peerAdd(RX_TIMEOUT, -1);
	run(ADDR " -n -w 5");
	failsWith(EX_UNAVAILABLE, "no answer to opcode 0x08 within 5 s");
	peerReset();
	peerAdd(RX_EOF, -1);
	run(ADDR);
	failsWith(EX_UNAVAILABLE, "channel closed");
	peerReset();
	peerAdd(RX_ERR, -1);
	run(ADDR);
	failsWith(EX_IOERR, "recv");
	peerReset();
	peer.failPoll = 1;
	run(ADDR);
	failsWith(EX_IOERR, "poll");
	peerReset();
	peer.failSendAt = 1;
	run(ADDR);
	failsWith(EX_IOERR, "send");

	peerReset();
	peer.failSocket = EPROTONOSUPPORT;
	run(ADDR);
	failsWith(EX_OSERR, "socket (is ng_btsocket loaded?)");
	CHECK_EQ(stubLogCount("connect"), 0);
	run(ADDR " -q");
	CHECK_STR(r.out, "connect=failed\n");
	peerReset();
	peer.failConnect = ETIMEDOUT;
	run(ADDR);
	failsWith(EX_UNAVAILABLE, "connect");
	CHECK_EQ(stubLogCount("send"), 0);
	run(ADDR " -q");
	CHECK_STR(r.out, "connect=failed\n");
}

/* -R: the server side on an existing link. */
static void
testServer(void)
{

	peerReset();
	PDU(0x02, 0xf7, 0x00);				/* Exchange MTU */
	PDU(0x52, 0x03, 0x00, 0x01);			/* write command */
	PDU(0x08, 0x01, 0x00, 0xff, 0xff, 0x00, 0x2a);	/* the name */
	PDU(0x04, 0x01, 0x00, 0xff, 0xff);		/* Find Information */
	peerAdd(RX_EOF, -1);
	run(ADDR " -R -m 100 -N board");
	CHECK_EQ(r.status, 0);
	CHECK_STR(r.err, "");
	CHECK_STR(stubLogText(),
	    "socket 1 1 135\n"
	    "connect len 14/14 family 1 psm 0 cid 4 type 1\n"
	    "addr ccbbaaeb27b8\n"
	    "send 036400\n"
	    "send 09070300626f617264\n"
	    "send 0104000006\n");
	OUT("peer:       b8:27:eb:aa:bb:cc public, answering as server\n"
	    "channel:    ATT (CID 4) open\n"
	    "served:     3 requests, 1 name reads, client MTU 247, in use 100;"
	    " closed\n");

	/* Default name and MTU, quiet keys, the end by silence. */
	peerReset();
	PDU(0x08, 0x01, 0x00, 0xff, 0xff, 0x00, 0x2a);
	run(ADDR " -R -q -w 2 -t random");
	CHECK_EQ(r.status, 0);
	CHECK(strstr(stubLogText(), "send 090703007270696274\n") != NULL);
	CHECK(strstr(stubLogText(), "poll timeout 2000\n") != NULL);
	OUT("connect=ok\nend=idle\nrequests=1\nnameReads=1\nclientMtu=0\n"
	    "attMtu=23\notherPdus=0\n");

	/* Nothing answered: EX_UNAVAILABLE. A recv error ends it too. */
	peerReset();
	PDU(0x1b, 0x03, 0x00, 0x01);
	peerAdd(RX_ERR, -1);
	run(ADDR " -R");
	CHECK_EQ(r.status, EX_UNAVAILABLE);
	CHECK(strstr(r.err, "recv") != NULL);
	CHECK(strstr(r.out, "served:     0 requests, 0 name reads, client "
	    "MTU 0, in use 23; error\n") != NULL);
	peerReset();
	peerAdd(RX_ERR, -1);
	run(ADDR " -R -q");
	CHECK_EQ(r.status, EX_UNAVAILABLE);
	CHECK_STR(r.err, "");
	CHECK(strstr(r.out, "end=error\n") != NULL);

	/* poll and send failures. */
	peerReset();
	peer.failPoll = 1;
	run(ADDR " -R -q");
	CHECK_EQ(r.status, EX_UNAVAILABLE);
	CHECK(strstr(r.err, "poll") != NULL);
	peerReset();
	peer.failSendAt = 1;
	PDU(0x02, 0x17, 0x00);
	run(ADDR " -R -q");
	CHECK_EQ(r.status, EX_IOERR);
	CHECK(strstr(r.err, "send") != NULL);
	CHECK(strstr(r.out, "end=error\n") != NULL);

	/* The client waits -d ms before its first request. */
	peerReset();
	PDU(0x03, 0x17, 0x00);
	run(ADDR " -d 1 -q");
	CHECK_EQ(r.status, 0);
	CHECK(strstr(r.out, "attMtu=23\n") != NULL);
	run(ADDR " -d 60001");
	failsWith(EX_USAGE, "-d: not a number in 0..60000: 60001");
}

/* Command line errors: EX_USAGE before any socket. */
static void
testUsage(void)
{
	static const char *const bad[] = {
		"", "-n", ADDR " extra", ADDR " -t both", ADDR " -z",
	};
	size_t i;

	peerReset();
	for (i = 0; i < sizeof(bad) / sizeof(bad[0]); i++) {
		run(bad[i]);
		failsWith(EX_USAGE, "usage: rpibtatt -a address");
		CHECK_EQ(stubLogCount("socket"), 0);
	}
	run("-a b8:27:eb:aa:bb");
	failsWith(EX_USAGE, "-a: not an address: b8:27:eb:aa:bb");
	run(ADDR " -m 22");
	failsWith(EX_USAGE, "-m: not a number in 23..672: 22");
	run(ADDR " -m 673");
	failsWith(EX_USAGE, "-m: not a number in 23..672: 673");
	run(ADDR " -m 30x");
	failsWith(EX_USAGE, "-m: not a number");
	run(ADDR " -w 0");
	failsWith(EX_USAGE, "-w: not a number in 1..600: 0");
	CHECK_EQ(stubLogCount("socket"), 0);
	{
		char *argv[] = { (char *)"prog", (char *)"-a",
		    (char *)"b8:27:eb:aa:bb:cc", (char *)"-w", (char *)"",
		    NULL };

		stubLogReset();
		CHECK(stubRun(rpibtattMain, 5, argv, &r) == 0);
		failsWith(EX_USAGE, "-w: not a number");
	}
}

int
main(void)
{

	stubInit();
	testMtu();
	testName();
	testMtuError();
	testPeerTraffic();
	testMalformed();
	testFailures();
	testServer();
	testUsage();
	return (testDone("rpibtatt"));
}
