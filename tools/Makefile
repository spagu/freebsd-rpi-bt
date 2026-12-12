# SPDX-License-Identifier: BSD-2-Clause
#
# Copyright (c) 2026 The freebsd-rpi-bt authors
#
# The five programs, built from tools/*.c, lib/*.c, driver/h4frame.c and
# driver/auxmu.c.
# BSD make, FreeBSD cc.  Targets: all, clean, install.
#   make install [DESTDIR=/stage] [PREFIX=/usr/local]   -> ${PREFIX}/sbin

PREFIX?=	/usr/local
DESTDIR?=
BINDIR?=	${PREFIX}/sbin
INSTALL?=	install

CC?=		cc
CFLAGS?=	-O2 -pipe
WARNS=		-Wall -Wextra -Werror
INCS=		-I${.CURDIR}/../lib -I${.CURDIR}/../driver

LIBDIR=		${.CURDIR}/../lib
DRVDIR=		${.CURDIR}/../driver

PROGS=		rpibtprobe rpibtfw rpibtpower rpibtattach rpibtatt

# What each program really needs.
COMMON=		bthci.c btuart.c btuartline.c btuartutil.c h4frame.c
PROBE_SRCS=	rpibtprobe.c btaddr.c btwait.c hcd.c ${COMMON}
FW_SRCS=	rpibtfw.c auxmu.c btaddr.c btboard.c btbringup.c btbringuptail.c \
		btpatchfile.c \
		btplan.c btwait.c hcd.c ${COMMON}
POWER_SRCS=	rpibtpower.c btgpio.c btboard.c btwait.c auxmu.c
ATTACH_SRCS=	rpibtattach.c rpibtlink.c ${COMMON}
ATT_SRCS=	rpibtatt.c btaddr.c btatt.c

PROBE_OBJS=	${PROBE_SRCS:.c=.o}
FW_OBJS=	${FW_SRCS:.c=.o}
POWER_OBJS=	${POWER_SRCS:.c=.o}
ATTACH_OBJS=	${ATTACH_SRCS:.c=.o}
ATT_OBJS=	${ATT_SRCS:.c=.o}
ALL_OBJS=	${PROBE_OBJS} ${FW_OBJS} ${POWER_OBJS} ${ATTACH_OBJS} \
		${ATT_OBJS}

LIB_SRCS=	bthci.c btaddr.c btboard.c btgpio.c btuart.c btuartline.c btuartutil.c \
		btbringup.c btbringuptail.c btpatchfile.c btplan.c btwait.c hcd.c btatt.c
TOOL_SRCS=	rpibtprobe.c rpibtfw.c rpibtpower.c rpibtattach.c rpibtlink.c \
		rpibtatt.c

HDRS=		${LIBDIR}/bthci.h ${LIBDIR}/btaddr.h ${LIBDIR}/btboard.h ${LIBDIR}/btgpio.h \
		${LIBDIR}/btuart.h \
		${LIBDIR}/btuartint.h ${LIBDIR}/btbringup.h \
		${LIBDIR}/btbringupint.h ${LIBDIR}/btplan.h ${LIBDIR}/btwait.h ${LIBDIR}/hcd.h \
		${LIBDIR}/btatt.h \
		${DRVDIR}/auxmu.h ${DRVDIR}/h4frame.h ${DRVDIR}/ng_h4.h \
		${.CURDIR}/rpibtlink.h
COMPILE=	${CC} ${CFLAGS} ${WARNS} ${INCS} -c

all: ${PROGS}

# Explicit rules, no .PATH: the kernel builds leave their own h4frame.o in
# driver/ and auxmu.o in driver/rpibtaux/, and those objects must never be
# picked up here.
.for s in ${LIB_SRCS}
${s:.c=.o}: ${LIBDIR}/${s} ${HDRS}
	${COMPILE} ${LIBDIR}/${s} -o ${.TARGET}
.endfor
.for s in ${TOOL_SRCS}
${s:.c=.o}: ${.CURDIR}/${s} ${HDRS}
	${COMPILE} ${.CURDIR}/${s} -o ${.TARGET}
.endfor
h4frame.o: ${DRVDIR}/h4frame.c ${HDRS}
	${COMPILE} ${DRVDIR}/h4frame.c -o ${.TARGET}
auxmu.o: ${DRVDIR}/auxmu.c ${HDRS}
	${COMPILE} ${DRVDIR}/auxmu.c -o ${.TARGET}

rpibtprobe: ${PROBE_OBJS}
	${CC} ${LDFLAGS} -o ${.TARGET} ${PROBE_OBJS}

rpibtfw: ${FW_OBJS}
	${CC} ${LDFLAGS} -o ${.TARGET} ${FW_OBJS}

rpibtpower: ${POWER_OBJS}
	${CC} ${LDFLAGS} -o ${.TARGET} ${POWER_OBJS} -lgpio

rpibtattach: ${ATTACH_OBJS}
	${CC} ${LDFLAGS} -o ${.TARGET} ${ATTACH_OBJS} -lnetgraph -lutil

rpibtatt: ${ATT_OBJS}
	${CC} ${LDFLAGS} -o ${.TARGET} ${ATT_OBJS}

install: all
	${INSTALL} -d ${DESTDIR}${BINDIR}
.for p in ${PROGS}
	${INSTALL} -m 0555 ${p} ${DESTDIR}${BINDIR}/${p}
.endfor

clean:
	rm -f ${PROGS} ${ALL_OBJS}

.PHONY: all install clean
