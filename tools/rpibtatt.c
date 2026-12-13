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
 * rpibtatt: open the ATT fixed channel (CID 4) to a Low Energy peer over
 * an L2CAP socket of FreeBSD's Bluetooth stack, exchange the ATT MTU and,
 * with -n, read the GAP Device Name with Read By Type.  The stack opens
 * the LE link itself if none exists (docs/low-energy.md sections 2 and 3).
 * Exit 0 when every request got an answer, an ATT Error Response included.
 *
 * With -R the program is the other end: FreeBSD has no ATT server and an
 * LE socket cannot listen, but connect(2) to a peer that already holds an
 * LE link to this host opens the ATT channel on that link without a new
 * connection (ng_l2cap_l2ca_con_req finds it by address).  The program
 * then answers Exchange MTU and the Device Name read (-N) until the
 * channel closes or nothing arrives for -w seconds.  ATT PDUs that arrive
 * before the channel is open are dropped by L2CAP, so the client side
 * waits -d milliseconds before its first request.
 */

#include <sys/types.h>
#include <sys/socket.h>

#define L2CAP_SOCKET_CHECKED	/* every sockaddr_l2cap field is set */
#include <bluetooth.h>
#include <ctype.h>
#include <err.h>
#include <errno.h>
#include <poll.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sysexits.h>
#include <unistd.h>

#include "btaddr.h"
#include "btatt.h"

#define WAIT_DEFAULT	30	/* s: the ATT transaction timeout */
#define MTU_MAX		672	/* socket receive MTU, NG_L2CAP_MTU_DEFAULT */
#define PDU_MAX		(MTU_MAX + 1)

static void usage(void) __attribute__((noreturn));

static int quiet;		/* -q: key=value lines instead of prose */
static int waitMs;		/* -w in milliseconds */
static int otherPdus;		/* peer PDUs answered or ignored meanwhile */

#define DELAY_MAX	60000	/* ms: -d */
#define NAME_DEFAULT	"rpibt"

/* Print the option summary and leave with EX_USAGE. */
static void
usage(void)
{
	fprintf(stderr, "usage: rpibtatt -a address [-t public|random] "
	    "[-m mtu] [-n] [-d ms] [-w seconds] [-q]\n"
	    "       rpibtatt -R -a address [-t public|random] [-m mtu] "
	    "[-N name] [-w seconds] [-q]\n");
	exit(EX_USAGE);
}

/* Parse a decimal number in lo..hi; exits with usage on garbage. */
static long
parseNumber(const char *s, long lo, long hi, char opt)
{
	char *end;
	long v;

	v = strtol(s, &end, 10);
	if (*s == '\0' || *end != '\0' || v < lo || v > hi)
		errx(EX_USAGE, "-%c: not a number in %ld..%ld: %s", opt, lo,
		    hi, s);
	return (v);
}

/* Socket and connect to CID 4 of peer; the descriptor, exits on failure. */
static int
attOpen(const struct btAddr *peer, int randomAddr)
{
	struct sockaddr_l2cap sa;
	int fd;

	fd = socket(PF_BLUETOOTH, SOCK_SEQPACKET, BLUETOOTH_PROTO_L2CAP);
	if (fd < 0) {
		if (quiet)
			printf("connect=failed\n");
		err(EX_OSERR, "socket (is ng_btsocket loaded?)");
	}
	memset(&sa, 0, sizeof(sa));
	sa.l2cap_len = sizeof(sa);
	sa.l2cap_family = AF_BLUETOOTH;
	sa.l2cap_psm = 0;
	memcpy(&sa.l2cap_bdaddr, peer->b, sizeof(peer->b));
	/* Compared in host order by ng_btsocket_l2cap_connect. */
	sa.l2cap_cid = NG_L2CAP_ATT_CID;
	sa.l2cap_bdaddr_type = randomAddr ? BDADDR_LE_RANDOM :
	    BDADDR_LE_PUBLIC;
	if (connect(fd, (struct sockaddr *)&sa, sizeof(sa)) != 0) {
		if (quiet)
			printf("connect=failed\n");
		err(EX_UNAVAILABLE, "connect");
	}
	printf(quiet ? "connect=ok\n" : "channel:    ATT (CID 4) open\n");
	return (fd);
}

/* Send one PDU; 0 or an exit code. */
static int
attSend(int fd, const uint8_t *pdu, size_t len)
{
	if (send(fd, pdu, len, 0) != (ssize_t)len) {
		warn("send");
		return (EX_IOERR);
	}
	return (0);
}

/*
 * Send a request and wait for its response (opcode rspOpcode) or an Error
 * Response to it; meanwhile confirm indications, refuse requests of the
 * peer, skip notifications and commands.  The answer goes to pdu/len and
 * its kind to kind.  0 or an exit code.
 */
static int
attTransact(int fd, const uint8_t *req, size_t reqLen, uint8_t rspOpcode,
    uint8_t *pdu, size_t *len, enum btAttKind *kind)
{
	struct pollfd p;
	uint8_t reply[8];
	ssize_t got;
	int r;

	if ((r = attSend(fd, req, reqLen)) != 0)
		return (r);
	for (;;) {
		p.fd = fd;
		p.events = POLLIN;
		p.revents = 0;
		r = poll(&p, 1, waitMs);
		if (r < 0) {
			warn("poll");
			return (EX_IOERR);
		}
		if (r == 0) {
			warnx("no answer to opcode 0x%02x within %d s", req[0],
			    waitMs / 1000);
			return (EX_UNAVAILABLE);
		}
		got = recv(fd, pdu, PDU_MAX, 0);
		if (got < 0) {
			warn("recv");
			return (EX_IOERR);
		}
		if (got == 0) {
			warnx("channel closed");
			return (EX_UNAVAILABLE);
		}
		*len = (size_t)got;
		*kind = btAttClassify(pdu, *len, req[0], rspOpcode);
		switch (*kind) {
		case BT_ATT_ANSWER:
		case BT_ATT_ERROR:
			return (0);
		case BT_ATT_BAD:
			warnx("unexpected PDU: opcode 0x%02x, %zu octets",
			    pdu[0], *len);
			return (EX_PROTOCOL);
		case BT_ATT_INDICATION:
			r = attSend(fd, reply, btAttConfirmation(reply,
			    sizeof(reply)));
			break;
		case BT_ATT_REQUEST:
			r = attSend(fd, reply, btAttErrorResponse(reply,
			    sizeof(reply), pdu[0], 0,
			    BT_ATT_ERR_NOT_SUPPORTED));
			break;
		default:
			r = 0;
			break;
		}
		if (r != 0)
			return (r);
		otherPdus++;
	}
}

/* Report an Error Response under key (quiet) or label (prose). */
static int
showError(const char *key, const char *label, const uint8_t *pdu,
    size_t len)
{
	struct btAttError e;

	if (btAttErrorDecode(pdu, len, &e) != 0) {
		warnx("%s: malformed Error Response, %zu octets", key, len);
		return (EX_PROTOCOL);
	}
	if (quiet)
		printf("%s=error\n%sError=0x%02x\n%sErrorHandle=0x%04x\n", key,
		    key, e.code, key, e.handle);
	else
		printf("%-11s error %s (0x%02x), handle 0x%04x\n", label,
		    btAttErrorText(e.code), e.code, e.handle);
	return (0);
}

/* Exchange MTU and print the ATT_MTU in use.  0 or an exit code. */
static int
attMtu(int fd, uint16_t clientMtu)
{
	uint8_t req[8], pdu[PDU_MAX];
	size_t len;
	enum btAttKind kind;
	uint16_t serverMtu;
	int r;

	r = attTransact(fd, req, btAttMtuRequest(req, sizeof(req), clientMtu),
	    BT_ATT_MTU_RSP, pdu, &len, &kind);
	if (r != 0)
		return (r);
	if (kind == BT_ATT_ERROR) {
		r = showError("mtu", "mtu:", pdu, len);
		if (r == 0)
			printf(quiet ? "attMtu=%u\n" :
			    "            in use %u\n", BT_ATT_MTU_MIN);
		return (r);
	}
	if (btAttMtuResponseDecode(pdu, len, &serverMtu) != 0) {
		warnx("mtu: malformed Exchange MTU Response, %zu octets", len);
		return (EX_PROTOCOL);
	}
	if (quiet)
		printf("mtu=ok\nclientMtu=%u\nserverMtu=%u\nattMtu=%u\n",
		    clientMtu, serverMtu, btAttMtuUsed(clientMtu, serverMtu));
	else
		printf("mtu:        client %u, server %u, in use %u\n",
		    clientMtu, serverMtu, btAttMtuUsed(clientMtu, serverMtu));
	return (0);
}

/* Read By Type of the Device Name over the whole handle range. */
static int
attName(int fd)
{
	uint8_t req[8], pdu[PDU_MAX];
	size_t len, i;
	enum btAttKind kind;
	struct btAttReadByType rbt;
	int r;

	r = attTransact(fd, req, btAttReadByTypeRequest(req, sizeof(req),
	    0x0001, 0xffff, BT_ATT_UUID_DEVICE_NAME), BT_ATT_READ_BY_TYPE_RSP,
	    pdu, &len, &kind);
	if (r != 0)
		return (r);
	if (kind == BT_ATT_ERROR)
		return (showError("name", "name:", pdu, len));
	if (btAttReadByTypeDecode(pdu, len, &rbt) != 0) {
		warnx("name: malformed Read By Type Response, %zu octets", len);
		return (EX_PROTOCOL);
	}
	printf(quiet ? "name=ok\nnameHandle=0x%04x\ndeviceName=" :
	    "name:       handle 0x%04x, \"", rbt.handle);
	/* Text as sent; control bytes become '?'; a NUL ends it. */
	for (i = 0; i < rbt.valueLen && rbt.value[i] != '\0'; i++)
		putchar(rbt.value[i] >= 0x80 || isprint(rbt.value[i]) ?
		    rbt.value[i] : '?');
	printf(quiet ? "\n" : "\"\n");
	return (0);
}

/*
 * Server side (-R): answer every request until the channel closes or no
 * PDU arrives for waitMs.  0 when at least one request was answered,
 * EX_IOERR when an answer could not be sent.
 */
static int
attServe(int fd, struct btAttServer *s)
{
	struct pollfd p;
	uint8_t pdu[PDU_MAX], rsp[PDU_MAX];
	const char *end;
	ssize_t got;
	size_t n;
	int r, rc = 0;

	for (;;) {
		p.fd = fd;
		p.events = POLLIN;
		p.revents = 0;
		r = poll(&p, 1, waitMs);
		if (r < 0) {
			warn("poll");
			end = "error";
			break;
		}
		if (r == 0) {
			end = "idle";
			break;
		}
		got = recv(fd, pdu, sizeof(pdu), 0);
		if (got <= 0) {
			/* The link went away: a normal end for a server. */
			end = got == 0 ? "closed" : "error";
			if (got < 0 && !quiet)
				warn("recv");
			break;
		}
		n = btAttServe(s, pdu, (size_t)got, rsp, sizeof(rsp));
		if (n == 0) {
			otherPdus++;
			continue;
		}
		if ((rc = attSend(fd, rsp, n)) != 0) {
			end = "error";
			break;
		}
	}
	if (quiet)
		printf("end=%s\nrequests=%u\nnameReads=%u\nclientMtu=%u\n"
		    "attMtu=%u\n", end, s->requests, s->nameReads, s->clientMtu,
		    s->attMtu);
	else
		printf("served:     %u requests, %u name reads, client MTU %u, "
		    "in use %u; %s\n", s->requests, s->nameReads, s->clientMtu,
		    s->attMtu, end);
	if (rc != 0)
		return (rc);
	return (s->requests > 0 ? 0 : EX_UNAVAILABLE);
}

int
main(int argc, char **argv)
{
	struct btAddr peer;
	struct btAttServer srv;
	char text[18];
	const char *name = NAME_DEFAULT;
	uint16_t clientMtu = BT_ATT_MTU_MIN;
	int haveAddr = 0, randomAddr = 0, readName = 0, serve = 0, ch, fd, r;
	long delayMs = 0;

	waitMs = WAIT_DEFAULT * 1000;
	while ((ch = getopt(argc, argv, "a:d:m:N:nqRt:w:")) != -1) {
		switch (ch) {
		case 'a':
			if (btAddrParse(optarg, &peer) != 0)
				errx(EX_USAGE, "-a: not an address: %s",
				    optarg);
			haveAddr = 1;
			break;
		case 'd':
			delayMs = parseNumber(optarg, 0, DELAY_MAX, 'd');
			break;
		case 'N':
			name = optarg;
			break;
		case 'R':
			serve = 1;
			break;
		case 'm':
			clientMtu = (uint16_t)parseNumber(optarg,
			    BT_ATT_MTU_MIN, MTU_MAX, 'm');
			break;
		case 'n':
			readName = 1;
			break;
		case 'q':
			quiet = 1;
			break;
		case 't':
			if (strcmp(optarg, "random") == 0)
				randomAddr = 1;
			else if (strcmp(optarg, "public") != 0)
				usage();
			break;
		case 'w':
			waitMs = (int)parseNumber(optarg, 1, 600, 'w') * 1000;
			break;
		default:
			usage();
		}
	}
	if (!haveAddr || optind != argc)
		usage();
	if (!quiet) {
		btAddrFormat(&peer, text);
		printf("peer:       %s %s%s\n", text, randomAddr ? "random" :
		    "public", serve ? ", answering as server" : "");
	}
	fd = attOpen(&peer, randomAddr);
	if (serve) {
		memset(&srv, 0, sizeof(srv));
		srv.name = (const uint8_t *)name;
		srv.nameLen = strlen(name);
		srv.rxMtu = clientMtu;
		srv.attMtu = BT_ATT_MTU_MIN;
		r = attServe(fd, &srv);
		if (quiet)
			printf("otherPdus=%d\n", otherPdus);
		close(fd);
		return (r);
	}
	if (delayMs > 0)
		usleep((useconds_t)delayMs * 1000);
	r = attMtu(fd, clientMtu);
	if (r == 0 && readName)
		r = attName(fd);
	if (quiet)
		printf("otherPdus=%d\n", otherPdus);
	else if (otherPdus > 0)
		printf("other:      %d PDUs of the peer confirmed, refused or "
		    "skipped\n", otherPdus);
	close(fd);
	return (r);
}
