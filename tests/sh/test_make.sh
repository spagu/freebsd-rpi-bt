#!/bin/sh
# SPDX-License-Identifier: BSD-2-Clause
#
# Copyright (c) 2026 The freebsd-rpi-bt authors
#
# The top-level Makefile and tools/Makefile under BSD make, dry run only
# (-n): `install` and `uninstall` name every installed file in the right
# place, with the default prefix and with DESTDIR/PREFIX/MODDIR moved.
# With GNU make (GMAKE=path, gmake or make on PATH) it checks that the root
# GNUmakefile delegates the host targets to tests/ and refuses the rest.
# The BSD part needs BSD make: BMAKE=path (with BMAKE_ARGS for its options), bmake on
# PATH, or make on FreeBSD; skipped otherwise.
#   sh tests/sh/test_make.sh

NAME=make
. "$(dirname "$0")/lib.sh"
MKARGS=${BMAKE_ARGS:-}
if [ -z "${BMAKE:-}" ]; then
	BMAKE=$(command -v bmake || true)
	# On FreeBSD the system make is BSD make.
	if [ -z "$BMAKE" ] && [ "$(uname -s)" = FreeBSD ]; then
		BMAKE=$(command -v make || true)
	fi
fi
mktmp

# GNU make: the root GNUmakefile (read by GNU make only) serves the host targets.
GMAKE=${GMAKE:-}
if [ -z "$GMAKE" ]; then
	for _g in gmake make; do
		if command -v "$_g" >/dev/null 2>&1 && "$_g" --version 2>/dev/null | grep -q 'GNU Make'; then
			GMAKE=$_g
			break
		fi
	done
fi
if [ -n "$GMAKE" ]; then
	gdry() {
		(cd "$REPO" && $GMAKE -n "$@") > "$WORK/out" 2>&1
		rc=$?
	}
	for _t in test coverage; do
		gdry $_t
		expectStatus "gnu $_t" 0 "$rc"
		expectIn "gnu $_t runs tests/" "$WORK/out" "-C tests $_t"
	done
	(cd "$REPO" && $GMAKE module) > "$WORK/out" 2>&1
	rc=$?
	if [ "$rc" -ne 0 ]; then check ok "gnu module refused"; else check fail "gnu module refused"; fi
	expectIn "gnu module says BSD make" "$WORK/out" "BSD make"
	gdry help
	expectStatus "gnu help" 0 "$rc"
	expectIn "gnu help lists test" "$WORK/out" "make test"
else
	echo "note: no GNU make, GNUmakefile not checked"
fi
if [ -z "$BMAKE" ]; then
	echo "skipped: no bmake"
	finish
fi

# dry DIR args...: bmake -n in DIR; output in $WORK/out, status in rc.
dry() {
	_dir=$1
	shift
	(cd "$REPO/$_dir" && $BMAKE $MKARGS -n "$@") > "$WORK/out" 2>&1
	rc=$?
}

# expectLines description text...: every text is a line (anchored) of the output.
expectLines() {
	_what=$1
	shift
	for _l in "$@"; do
		if grep -qxF -- "$_l" "$WORK/out"; then check ok "$_what: $_l"; else
			check fail "$_what: missing line: $_l"
		fi
	done
}

SBIN="rpibtprobe rpibtfw rpibtpower rpibtattach rpibtatt"
TESTTOOLS="bt-test-lib.sh radio-test-lib.sh radio-test.sh fw-test.sh stack-test.sh link-test.sh le-test.sh coex-test.sh"
MAN8="rpibt.8 rpibtatt.8 rpibtattach.8 rpibtfw.8 rpibtpower.8 rpibtprobe.8"

dry tools install DESTDIR=/stage
expectStatus "tools install" 0 "$rc"
expectLines "tools install" "install -d /stage/usr/local/sbin"
for p in $SBIN; do
	expectLines "tools install" "install -m 0555 $p /stage/usr/local/sbin/$p"
done
expectIn "tools install links libgpio" "$WORK/out" "-lgpio"
expectIn "tools install links netgraph" "$WORK/out" "-lnetgraph -lutil"

dry tools install DESTDIR=/s PREFIX=/opt/x
expectLines "tools prefix" "install -d /s/opt/x/sbin"
expectLines "tools prefix" "install -m 0555 rpibtfw /s/opt/x/sbin/rpibtfw"

dry . install DESTDIR=/stage
expectStatus "top install" 0 "$rc"
expectLines "top install" \
    "install -d /stage/boot/modules" \
    "install -m 0555 driver/ng_h4.ko /stage/boot/modules/ng_h4.ko" \
    "install -m 0555 driver/rpibtaux/rpibtaux.ko /stage/boot/modules/rpibtaux.ko" \
    "install -d /stage/usr/local/etc/rc.d" \
    "install -m 0555 rc.d/rpibt /stage/usr/local/etc/rc.d/rpibt" \
    "install -d /stage/usr/local/share/rpibt" \
    "sh tools/fetch-firmware.sh -i -d /stage/usr/local/share/rpibt/firmware" \
    "install -d /stage/usr/local/share/man/man4 /stage/usr/local/share/man/man8" \
    "gzip -cn9 man/ng_h4.4 > /stage/usr/local/share/man/man4/ng_h4.4.gz" \
    "chmod 0444 /stage/usr/local/share/man/man4/ng_h4.4.gz" \
    "gzip -cn9 man/rpibtaux.4 > /stage/usr/local/share/man/man4/rpibtaux.4.gz" \
    "chmod 0444 /stage/usr/local/share/man/man4/rpibtaux.4.gz"
for t in $TESTTOOLS; do
	expectLines "top install on-board scripts" \
	    "install -m 0555 tools/$t /stage/usr/local/share/rpibt/$t"
done
for p in $MAN8; do
	expectLines "top install man" \
	    "gzip -cn9 man/$p > /stage/usr/local/share/man/man8/$p.gz" \
	    "chmod 0444 /stage/usr/local/share/man/man8/$p.gz"
done
expectIn "top install installs the programs through tools/" "$WORK/out" \
    "DESTDIR=/stage PREFIX=/usr/local install"

# `test` runs without gcov (not in the FreeBSD base toolchain); `coverage` keeps it.
dry . test
expectStatus "top test" 0 "$rc"
expectIn "top test without coverage flags" "$WORK/out" "COVFLAGS= COVLIB= test"
dry . coverage
expectStatus "top coverage" 0 "$rc"
expectIn "top coverage keeps gcov" "$WORK/out" "make coverage"
if grep -q COVFLAGS "$WORK/out"; then check fail "top coverage sets no coverage flags"; else check ok "top coverage sets no coverage flags"; fi

dry . install-man DESTDIR=/s MANDIR=/m/man
expectStatus "install-man" 0 "$rc"
expectLines "install-man moved" \
    "install -d /s/m/man/man4 /s/m/man/man8" \
    "gzip -cn9 man/ng_h4.4 > /s/m/man/man4/ng_h4.4.gz" \
    "gzip -cn9 man/rpibt.8 > /s/m/man/man8/rpibt.8.gz"

dry . install DESTDIR=/s PREFIX=/opt/x MODDIR=/m
expectLines "top install moved" \
    "install -d /s/m" \
    "install -m 0555 driver/ng_h4.ko /s/m/ng_h4.ko" \
    "install -m 0555 driver/rpibtaux/rpibtaux.ko /s/m/rpibtaux.ko" \
    "install -m 0555 rc.d/rpibt /s/opt/x/etc/rc.d/rpibt" \
    "install -m 0555 tools/radio-test.sh /s/opt/x/share/rpibt/radio-test.sh" \
    "sh tools/fetch-firmware.sh -i -d /s/opt/x/share/rpibt/firmware" \
    "gzip -cn9 man/ng_h4.4 > /s/opt/x/share/man/man4/ng_h4.4.gz"

dry . install
expectLines "top install, no DESTDIR" \
    "install -m 0555 driver/ng_h4.ko /boot/modules/ng_h4.ko" \
    "install -m 0555 rc.d/rpibt /usr/local/etc/rc.d/rpibt"
expectIn "kldxref runs on a real install" "$WORK/out" 'if [ -z "" ]; then kldxref /boot/modules; fi'

dry . uninstall DESTDIR=/stage
expectStatus "top uninstall" 0 "$rc"
expectLines "top uninstall" \
    "rm -f /stage/boot/modules/ng_h4.ko /stage/boot/modules/rpibtaux.ko" \
    "rm -f /stage/usr/local/etc/rc.d/rpibt" \
    "cd /stage/usr/local/sbin && rm -f rpibtprobe rpibtfw rpibtpower rpibtattach rpibtatt" \
    "echo \"firmware left in /stage/usr/local/share/rpibt/firmware\""
for t in $TESTTOOLS; do
	expectLines "top uninstall on-board scripts" "rm -f /stage/usr/local/share/rpibt/$t"
done
expectLines "top uninstall man" \
    "rm -f /stage/usr/local/share/man/man4/ng_h4.4.gz" \
    "rm -f /stage/usr/local/share/man/man4/rpibtaux.4.gz"
for p in $MAN8; do
	expectLines "top uninstall man" "rm -f /stage/usr/local/share/man/man8/$p.gz"
done
expectNotIn "uninstall leaves the firmware" "$WORK/out" "rm -f /stage/usr/local/share/rpibt/firmware"
expectLines "top uninstall man, Pi 5 module" \
    "rm -f /stage/usr/local/share/man/man4/rpi5bt.4.gz"

# The Pi 5 module is installed on its own, never by `install`.
dry . install DESTDIR=/stage
expectNotIn "install leaves out rpi5bt.ko" "$WORK/out" "rpi5bt.ko"
expectLines "install installs the rpi5bt man page" \
    "gzip -cn9 man/rpi5bt.4 > /stage/usr/local/share/man/man4/rpi5bt.4.gz"
dry . install-pi5 DESTDIR=/stage
expectStatus "install-pi5" 0 "$rc"
expectLines "install-pi5" \
    "install -d /stage/boot/modules" \
    "install -m 0555 driver/rpi5bt/rpi5bt.ko /stage/boot/modules/rpi5bt.ko"
dry . uninstall-pi5 DESTDIR=/stage
expectStatus "uninstall-pi5" 0 "$rc"
expectLines "uninstall-pi5" "rm -f /stage/boot/modules/rpi5bt.ko"

dry . help
expectStatus "help" 0 "$rc"
expectIn "help lists install" "$WORK/out" "make install"
expectIn "help lists install-man" "$WORK/out" "make install-man"
expectIn "help lists uninstall-man" "$WORK/out" "make uninstall-man"
expectIn "help names MANDIR" "$WORK/out" "MANDIR"
expectIn "help names the on-board scripts" "$WORK/out" "coex-test.sh (on-board tests) and their libraries to PREFIX/share/rpibt"
expectIn "help names rpibtaux.ko" "$WORK/out" "driver/rpibtaux/rpibtaux.ko"
finish
