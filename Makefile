# SPDX-License-Identifier: BSD-2-Clause
#
# Copyright (c) 2026 The freebsd-rpi-bt authors
#
# Top-level targets (BSD make).  `module`, `tools`, `load`, `unload`
# and `status` need FreeBSD; `install` stages into DESTDIR anywhere the
# programs can be built.

PREFIX?=	/usr/local
DESTDIR?=
MODDIR?=	/boot/modules
MANDIR?=	${PREFIX}/share/man
INSTALL?=	install

FWDIR=		${DESTDIR}${PREFIX}/share/rpibt/firmware
TESTDIR=	${DESTDIR}${PREFIX}/share/rpibt
TESTTOOLS=	bt-test-lib.sh radio-test-lib.sh radio-test.sh fw-test.sh stack-test.sh \
		link-test.sh le-test.sh coex-test.sh
MAN4=		ng_h4.4 rpi5bt.4 rpibtaux.4 rpibtmu.4 rpibtuart.4
MAN8=		rpibt.8 rpibtatt.8 rpibtattach.8 rpibtfw.8 rpibtpower.8 rpibtprobe.8

help:
	@echo "make module     build driver/ng_h4.ko and driver/rpibtaux/rpibtaux.ko"
	@echo "                (FreeBSD, kernel sources in /usr/src/sys)"
	@echo "make module-pi5 build driver/rpi5bt/rpi5bt.ko, Pi 5 UART and BT_ON (FreeBSD arm64)"
	@echo "make module-mu  build driver/rpibtmu/rpibtmu.ko, uart_mu with patches/uart_dev_mu.diff"
	@echo "                (FreeBSD, test of the patch on GENERIC; not installed)"
	@echo "make module-uart build driver/rpibtuart/rpibtuart.ko, PL011 register and firmware"
	@echo "                power probe (FreeBSD, diagnostic; not installed)"
	@echo "make tools      build rpibtprobe, rpibtfw, rpibtpower, rpibtattach,"
	@echo "                rpibtatt (FreeBSD)"
	@echo "make firmware   fetch and verify the patch files into firmware/"
	@echo "make install    modules to MODDIR, programs to PREFIX/sbin, rc.d/rpibt to"
	@echo "                PREFIX/etc/rc.d, firmware to PREFIX/share/rpibt/firmware,"
	@echo "                radio-test.sh, fw-test.sh, stack-test.sh, link-test.sh, le-test.sh,"
	@echo "                coex-test.sh (on-board tests) and their libraries to PREFIX/share/rpibt,"
	@echo "                manual pages to MANDIR (root)"
	@echo "make install-man    install man/*.4 and man/*.8 as .gz into MANDIR/man4, man8"
	@echo "make uninstall  remove modules, programs, rc script, on-board test scripts and manual pages (firmware stays)"
	@echo "make uninstall-man  remove the manual pages"
	@echo "                DESTDIR, PREFIX (/usr/local), MODDIR (/boot/modules) and"
	@echo "                MANDIR (PREFIX/share/man) move the targets"
	@echo "make load       load the built module (FreeBSD, root)"
	@echo "make install-pi5 / uninstall-pi5   rpi5bt.ko to / from MODDIR (root)"
	@echo "make unload     unload ng_h4 (FreeBSD, root)"
	@echo "make status     loaded modules and netgraph nodes (FreeBSD)"
	@echo "make test       host tests of the kernel-independent code (no coverage)"
	@echo "make coverage   host tests with per-file coverage (GCC and gcov)"
	@echo "make clean      remove build output"

module:
	cd driver && ${MAKE}
	cd driver/rpibtaux && ${MAKE}

module-pi5:
	cd driver/rpi5bt && ${MAKE}

module-mu:
	cd driver/rpibtmu && ${MAKE}

module-uart:
	cd driver/rpibtuart && ${MAKE}

install-pi5: module-pi5
	${INSTALL} -d ${DESTDIR}${MODDIR}
	${INSTALL} -m 0555 driver/rpi5bt/rpi5bt.ko ${DESTDIR}${MODDIR}/rpi5bt.ko
	@if [ -z "${DESTDIR}" ]; then kldxref ${MODDIR}; fi

uninstall-pi5:
	rm -f ${DESTDIR}${MODDIR}/rpi5bt.ko
	@if [ -z "${DESTDIR}" ]; then kldxref ${MODDIR}; fi

tools:
	cd tools && ${MAKE}

firmware:
	sh tools/fetch-firmware.sh

install: module tools install-man
	${INSTALL} -d ${DESTDIR}${MODDIR}
	${INSTALL} -m 0555 driver/ng_h4.ko ${DESTDIR}${MODDIR}/ng_h4.ko
	${INSTALL} -m 0555 driver/rpibtaux/rpibtaux.ko ${DESTDIR}${MODDIR}/rpibtaux.ko
	@if [ -z "${DESTDIR}" ]; then kldxref ${MODDIR}; fi
	cd tools && ${MAKE} DESTDIR=${DESTDIR} PREFIX=${PREFIX} install
	${INSTALL} -d ${DESTDIR}${PREFIX}/etc/rc.d
	${INSTALL} -m 0555 rc.d/rpibt ${DESTDIR}${PREFIX}/etc/rc.d/rpibt
	${INSTALL} -d ${TESTDIR}
.for t in ${TESTTOOLS}
	${INSTALL} -m 0555 tools/${t} ${TESTDIR}/${t}
.endfor
	sh tools/fetch-firmware.sh -i -d ${FWDIR}

uninstall: uninstall-man
	rm -f ${DESTDIR}${MODDIR}/ng_h4.ko ${DESTDIR}${MODDIR}/rpibtaux.ko
	@if [ -z "${DESTDIR}" ]; then kldxref ${MODDIR}; fi
	rm -f ${DESTDIR}${PREFIX}/etc/rc.d/rpibt
	cd ${DESTDIR}${PREFIX}/sbin && rm -f rpibtprobe rpibtfw rpibtpower rpibtattach rpibtatt
.for t in ${TESTTOOLS}
	rm -f ${TESTDIR}/${t}
.endfor
	@echo "firmware left in ${FWDIR}"

install-man:
	${INSTALL} -d ${DESTDIR}${MANDIR}/man4 ${DESTDIR}${MANDIR}/man8
.for p in ${MAN4}
	gzip -cn9 man/${p} > ${DESTDIR}${MANDIR}/man4/${p}.gz
	chmod 0444 ${DESTDIR}${MANDIR}/man4/${p}.gz
.endfor
.for p in ${MAN8}
	gzip -cn9 man/${p} > ${DESTDIR}${MANDIR}/man8/${p}.gz
	chmod 0444 ${DESTDIR}${MANDIR}/man8/${p}.gz
.endfor

uninstall-man:
.for p in ${MAN4}
	rm -f ${DESTDIR}${MANDIR}/man4/${p}.gz
.endfor
.for p in ${MAN8}
	rm -f ${DESTDIR}${MANDIR}/man8/${p}.gz
.endfor

load: module
	kldload ./driver/ng_h4.ko

unload:
	kldunload ng_h4

status:
	-kldstat -v | grep -E 'ng_(h4|tty|hci)|rpibtaux'
	-ngctl list

# No -lgcov in the FreeBSD base toolchain (clang, lld): run the tests
# without coverage instrumentation; `coverage` needs GCC and gcov.
test:
	cd tests && ${MAKE} COVFLAGS= COVLIB= test

coverage:
	cd tests && ${MAKE} coverage

clean:
	-cd driver && ${MAKE} clean
	-cd driver/rpi5bt && ${MAKE} clean
	-cd driver/rpibtaux && ${MAKE} clean
	-cd driver/rpibtmu && ${MAKE} clean
	-cd driver/rpibtuart && ${MAKE} clean
	-cd tools && ${MAKE} clean

.PHONY: help module module-pi5 module-mu module-uart install-pi5 uninstall-pi5 tools firmware install install-man uninstall uninstall-man load unload status test coverage clean
