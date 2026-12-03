/*
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 The freebsd-rpi-bt authors
 *
 * Host stand-in for FreeBSD's <bluetooth.h>: the L2CAP socket address and
 * the constants rpibtatt uses, laid out as in FreeBSD 15.1
 * (sys/netgraph/bluetooth/include/ng_btsocket.h:43 and 231-239,
 * ng_bluetooth.h:228-230, ng_l2cap.h:78, ng_hci.h:445-447).
 * AF_BLUETOOTH and PF_BLUETOOTH come from the host's <sys/socket.h>.
 */

#ifndef _BLUETOOTH_H_
#define _BLUETOOTH_H_

#include <sys/types.h>
#include <sys/socket.h>

#ifndef L2CAP_SOCKET_CHECKED
#error "the caller must define L2CAP_SOCKET_CHECKED, as on FreeBSD"
#endif

typedef struct {
	u_int8_t	b[6];
} __attribute__((packed)) bdaddr_t;

#define BLUETOOTH_PROTO_L2CAP	135
#define NG_L2CAP_ATT_CID	0x0004
#define BDADDR_BREDR		0
#define BDADDR_LE_PUBLIC	1
#define BDADDR_LE_RANDOM	2

struct sockaddr_l2cap {
	u_char		l2cap_len;
	u_char		l2cap_family;
	u_int16_t	l2cap_psm;
	bdaddr_t	l2cap_bdaddr;
	u_int16_t	l2cap_cid;
	u_int8_t	l2cap_bdaddr_type;
};

#endif
