# Draft: FreeBSD bug report, an RFCOMM listener never accepts a connection

Status: **draft, not filed.** To be filed by the owner on bugs.freebsd.org. No patch is attached: the fix is described, and a module with it builds on releng/15.1 but has not been loaded. The measurements are in [testing.md](testing.md) section 2i.

What was and was not verified:

- Seen on a Raspberry Pi Zero 2 W, FreeBSD 15.1-RELEASE-p7, a phone as the client **[R]**.
- The cause is read in the source, not traced on the board **[F]**. Source lines below are from `releng/15.1`, checked again on 2026-12-11. `main` has the same two lines (`soupcall_set(l2so, SO_RCV, ...)` at 1290, `solisten(s->l2so, 10, td)` at 1344).
- The analysis was done with the help of an LLM and checked line by line against the source. The report says so.

## Duplicate search

Bugzilla REST `quicksearch` with the `ALL` prefix (2026-12-11): `rfcomm`, `ng_btsocket_rfcomm`, `rfcomm_sppd`. None of the six results is about a listener. The rfcomm_sppd server mode was added in 102523 (2006).

Not searched: Phabricator, mailing lists.

## Fields

```
Product:   Base System
Component: kern
Version:   15.1-RELEASE
Hardware:  Any
Summary:   ng_btsocket_rfcomm: listening session loses its receive upcall
           in solisten_proto(), incoming RFCOMM connections never accepted
```

## Description (paste)

```
System:
  FreeBSD 15.1-RELEASE-p7 GENERIC arm64, Raspberry Pi Zero 2 W,
  on-board radio over HCI H4, sdpd running. Peer: a phone.

Steps:
  1. rfcomm_sppd -S -c 3
  2. Connect from the phone to the Serial Port service (it finds
     the SDP record).

Expected: the connection is accepted.
Actual: every attempt fails. btsockstat -p l2cap shows one L2CAP
  socket on PSM 3 per attempt, each with 4 bytes in Recv-Q (an
  RFCOMM SABM on DLCI 0); btsockstat -p rfcomm shows the listener
  with no session.

Cause, read in releng/15.1:
  ng_btsocket_rfcomm_session_create()
  (sys/netgraph/bluetooth/socket/ng_btsocket_rfcomm.c) sets the
  receive upcall on the L2CAP socket,
    1290: soupcall_set(l2so, SO_RCV, ng_btsocket_rfcomm_upcall, NULL);
  and then, for a listening session, calls
    1344: error = solisten(s->l2so, 10, td);
  solisten_proto() (sys/kern/uipc_socket.c:1489) turns the socket
  into a listener, whose receive buffer shares a union with the
  listen fields (sys/sys/socketvar.h), and sets
    1547: so->sol_upcall = NULL;
  So no upcall runs when a connection arrives, and the RFCOMM task,
  which runs only on upcalls, never calls
  ng_btsocket_rfcomm_session_accept(). The same union is why
  btsockstat prints a nonsense Recv-Q for the listening socket.

Suggested fix (builds, not loaded; see below): for a listening session, call
solisten_upcall_set() (uipc_socket.c:4974) after solisten() instead
of soupcall_set(SO_RCV), and do not soupcall_clear(SO_RCV) on a
listening socket (ng_btsocket_rfcomm.c:1052 and :1376); clear the listen upcall instead.

The client side (rfcomm_sppd -a) does not use the listener and works.

Also seen between two FreeBSD hosts: a Raspberry Pi 5 and a Raspberry
Pi 3 Model B, both 15.1-RELEASE-p7 GENERIC, paired through hcsecd.
"rfcomm_sppd -S -c 3" on one and "rfcomm_sppd -a <server> -c 3" on the
other: the client gets no connection in 30 s. On the server, btsockstat
-p rfcomm shows the listener with no session, btsockstat -p l2cap an
L2CAP socket on PSM 3 in state CLOSED with 4 bytes in Recv-Q and the
listening PSM 3 socket with Recv-Q -1436502400. So no stock FreeBSD host
can be the RFCOMM server for another.

A module built from releng/15.1 with that fix compiles without a
warning: solisten_upcall_set() under SOLISTEN_LOCK
right after solisten() in ng_btsocket_rfcomm_session_create(), and in
the session close path and the error path of session_create() the listen
upcall cleared for a listening socket (SOLISTENING) and the two buffer
upcalls otherwise. It has not been loaded.

This analysis was done with the help of an AI assistant and checked
against the source by hand.
```
