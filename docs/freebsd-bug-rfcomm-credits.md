# Draft: FreeBSD bug report, RFCOMM sockets drop frames the peer had credits for

Status: **draft, not filed.** To be filed by the owner on bugs.freebsd.org with [patches/ng_btsocket_rfcomm_credits.diff](../patches/ng_btsocket_rfcomm_credits.diff). The measurements are in [testing.md](testing.md) section 2l.

What was and was not verified:

- The loss was measured on a Raspberry Pi Zero 2 W, FreeBSD 15.1-RELEASE-p7, three runs with the same result **[R]**.
- Source lines below are from `releng/15.1`, checked again on 2026-12-11 **[F]**. `main` has the same code (`ng_btsocket_rfcomm.c` last changed in `41356c80179c`, 2026-10-19; `credits = sbspace(...) / pcb->mtu` at line 3183).
- The patch builds against `releng/15.1` without warnings and ran on the Zero 2 W: `l2ping` 20 of 20 twice, OBEX CONNECT and DISCONNECT 5 of 5, no dropped frame **[R]**. **The duplex run the patch is for has not run yet**; do it before filing, or file without the patch claim.
- Not built against `main`.
- The analysis and the patch were done with the help of an LLM and checked line by line against the source. The report says so.

## Duplicate search

Bugzilla REST `quicksearch` with the `ALL` prefix (2026-12-11): `rfcomm`, `ng_btsocket_rfcomm`, `rfcomm_sppd`. Six results, none about credits or dropped frames: 67906, 102523, 111320, 184597, 194691 (closed, 2004 to 2014) and 195126 (rfcomm_sppd pty output, open since 2014).

Not searched: Phabricator, mailing lists.

## Fields

```
Product:   Base System
Component: kern
Version:   15.1-RELEASE
Hardware:  Any
Summary:   ng_btsocket_rfcomm: credits offered without those the peer holds,
           none returned on read; full receive queue drops UIH frames
```

## Description (paste)

```
System:
  FreeBSD 15.1-RELEASE-p7 GENERIC arm64, Raspberry Pi Zero 2 W,
  on-board radio over HCI H4. Peer: a phone sending over RFCOMM.

Steps:
  1. rfcomm_sppd -a <phone> -c <channel> < 1MB.random > rx.bin
  2. The phone sends 1 MB to the board at the same time.

Expected: both files arrive intact (RFCOMM credit flow control
  should make the peer wait).
Actual: the board receives 505786 of 1048576 bytes, the same
  bytes in 3 of 3 runs. 815 whole frames of 666 bytes are missing
  (542790 bytes, every missing byte). HCI and L2CAP carry the whole
  megabyte (queue_drops 0). The kernel logs
    ng_btsocket_rfcomm_receive_uih: Not enough space in socket
    receive queue. Dropping UIH ...
  81 times per run, rate limited by ppsratecheck().

Cause, read in releng/15.1, sys/netgraph/bluetooth/socket/:
  1. rfcomm_sppd does not read the socket while its write blocks, so
     the receive queue (53360 bytes) fills. One direction at a time
     works.
  2. ng_btsocket_rfcomm_send_credits() (ng_btsocket_rfcomm.c
     :3186-3189) offers sbspace(&so->so_rcv) / mtu new credits,
     capped at RFCOMM_MAX_CREDITS in total, without subtracting the
     credits the peer still holds (rx_cred). It runs when a frame
     arrives and rx_cred falls to 20 or less (:2332-2333). The peer
     can then hold credits for more frames than the queue has room
     for, and those are dropped at :2349.
  3. The RFCOMM protosw (ng_btsocket.c) has no pr_rcvd, so reading
     from the socket returns no credits; only an arriving frame does.
     Fixing (2) alone could stall a link whose peer runs out of
     credits while the queue is full.

Patch attached (against releng/15.1): offer sbspace / mtu - rx_cred;
queue the frame before deciding on credits; add PR_WANTRCVD and a
pr_rcvd that wakes the RFCOMM task to send credits when the peer
holds 20 or fewer. Built without warnings and run with l2ping and an
OBEX exchange; <duplex result here once run>.

Side note: in stdin/stdout mode rfcomm_sppd prints the tty name to
stdout (rfcomm_sppd.c:293-295), which is NULL there, so "(null)" and
a newline end the received data.

This analysis and the patch were done with the help of an AI
assistant and checked against the source by hand.
```
