# Out-of-tree build of ng_h4.ko.  Usage: make [SYSDIR=/usr/src/sys] [clean|install]
# Modelled on sys/modules/netgraph/bluetooth/ubt/Makefile.

SYSDIR?=	/usr/src/sys

KMOD=		ng_h4
SRCS=		h4frame.c ng_h4.c ng_h4_data.c ng_h4_msg.c
CFLAGS+=	-I${.CURDIR}

.include <bsd.kmod.mk>
