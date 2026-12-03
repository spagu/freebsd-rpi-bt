# Out-of-tree build of rpibtaux.ko, the mini UART boot quirk (rpibtaux(4)).
# Usage: make [SYSDIR=/usr/src/sys] [clean|install]
# The pure part, auxmu.c, lives in driver/ next to ng_h4 and is shared
# with the tools (lib/btboard.c) and the host tests.

SYSDIR?=	/usr/src/sys

.PATH:		${.CURDIR}/..

KMOD=		rpibtaux
SRCS=		rpibtaux.c auxmu.c ofw_bus_if.h bus_if.h device_if.h
CFLAGS+=	-I${.CURDIR}/..

.include <bsd.kmod.mk>
