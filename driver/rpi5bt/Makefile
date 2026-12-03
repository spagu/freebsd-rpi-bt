# Out-of-tree build of rpi5bt.ko (Raspberry Pi 5 only, arm64, GENERIC
# booted with ACPI).  Usage: make [SYSDIR=/usr/src/sys] [clean]
# The *_if.h and opt_*.h headers are generated from SYSDIR; the _if.c
# files are not built, their objects are in the kernel.

SYSDIR?=	/usr/src/sys

KMOD=		rpi5bt
SRCS=		rpi5bt.c rpi5bt_uart.c rpi5bt_afe.c rpi5bt_gio.c \
		rpi5bt_giopin.c rpi5btrule.c rpi5btregs.c
SRCS+=		acpi_if.h bus_if.h device_if.h gpio_if.h gpiobus_if.h \
		ofw_bus_if.h uart_if.h opt_acpi.h opt_ddb.h opt_platform.h
CFLAGS+=	-I${.CURDIR}

.include <bsd.kmod.mk>
