# Out-of-tree build of rpibtuart.ko, the PL011 diagnostic module.
# Usage: make [SYSDIR=/usr/src/sys] [clean]
# The sources live one directory up, next to those of ng_h4.

SYSDIR?=	/usr/src/sys

.PATH:		${.CURDIR}/..

KMOD=		rpibtuart
SRCS=		rpibtuart.c pl011regs.c bus_if.h device_if.h
CFLAGS+=	-I${.CURDIR}/..

.include <bsd.kmod.mk>
