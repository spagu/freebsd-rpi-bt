# Out-of-tree build of rpibtmu.ko: the kernel's mini UART driver with
# patches/uart_dev_mu.diff, as a module (rpibtmu(4)).
# Usage: make [SYSDIR=/usr/src/sys] [clean]
# The patched copy of SYSDIR/dev/uart/uart_dev_mu.c is generated here and
# included by rpibtmu.c; the patch is applied as it is in patches/.

SYSDIR?=	/usr/src/sys

KMOD=		rpibtmu
SRCS=		rpibtmu.c opt_acpi.h opt_platform.h uart_if.h ofw_bus_if.h bus_if.h device_if.h
CFLAGS+=	-I${.OBJDIR}
CLEANFILES+=	uart_dev_mu_patched.c

rpibtmu.o: uart_dev_mu_patched.c

uart_dev_mu_patched.c: ${SYSDIR}/dev/uart/uart_dev_mu.c ${.CURDIR}/../../patches/uart_dev_mu.diff
	patch -s -o ${.TARGET} ${SYSDIR}/dev/uart/uart_dev_mu.c \
	    < ${.CURDIR}/../../patches/uart_dev_mu.diff

.include <bsd.kmod.mk>
