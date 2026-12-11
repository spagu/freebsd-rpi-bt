# Out-of-tree build of rpibtmu.ko: the kernel's mini UART driver with
# patches/uart_dev_mu.diff, as a module (rpibtmu(4)).
# Usage: make [SYSDIR=/usr/src/sys] [clean]
# The patched copy of SYSDIR/dev/uart/uart_dev_mu.c is generated here and
# included by rpibtmu.c; the patch is applied as it is in patches/, then
# the two writes that turn the UART on get the test bits of hw.rpibtmu.flow
# and the transmit-idle test in uart_mu_bus_ipend() reads hw.rpibtmu.txdone
# (the build stops if the sites are not found exactly).

SYSDIR?=	/usr/src/sys

KMOD=		rpibtmu
SRCS=		rpibtmu.c opt_acpi.h opt_platform.h uart_if.h ofw_bus_if.h bus_if.h device_if.h
CFLAGS+=	-I${.OBJDIR}
CLEANFILES+=	uart_dev_mu_patched.c

rpibtmu.o: uart_dev_mu_patched.c

uart_dev_mu_patched.c: ${SYSDIR}/dev/uart/uart_dev_mu.c ${.CURDIR}/../../patches/uart_dev_mu.diff
	patch -s -o ${.TARGET}.tmp ${SYSDIR}/dev/uart/uart_dev_mu.c \
	    < ${.CURDIR}/../../patches/uart_dev_mu.diff
	sed -e 's/CNTL_RXENAB|CNTL_TXENAB)/CNTL_RXENAB|CNTL_TXENAB|rpibtmuFlow)/' \
	    -e 's/AUX_MU_STAT_REG) & STAT_TX_EMPTY)/AUX_MU_STAT_REG) \& rpibtmuTxIdle)/' \
	    ${.TARGET}.tmp > ${.TARGET}
	test $$(grep -c 'rpibtmuFlow)' ${.TARGET}) -eq 2
	test $$(grep -c 'rpibtmuTxIdle)' ${.TARGET}) -eq 1
	rm -f ${.TARGET}.tmp

.include <bsd.kmod.mk>
