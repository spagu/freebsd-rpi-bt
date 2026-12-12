#!/bin/sh
# SPDX-License-Identifier: BSD-2-Clause
#
# Copyright (c) 2026 The freebsd-rpi-bt authors
#
# Host tests of the FreeBSD-only C code against stand-ins (tests/stub/):
# libgpio, libnetgraph/libutil/kldload and a small kernel shim.  Each
# program under test is compiled unmodified with gcov instrumentation.
#   sh run-stub-tests.sh             build and run every test, one line each
#   sh run-stub-tests.sh coverage    also print the per-file line coverage and
#                                    fail under COVERAGE_MIN (default 98)
set -u

here=$(cd "$(dirname "$0")" && pwd)
root=$(dirname "$here")
build=$here/build/stub
stub=$here/stub
CC=${CC:-cc}
THRESHOLD=${COVERAGE_MIN:-98}
CFLAGS="-std=gnu11 -Wall -Wextra -g -O0 --coverage"
mode=${1:-test}
status=0
mkdir -p "$build"
find "$build" -name '*.gcda' -delete

# compile DIR SRC FLAGS...: SRC (a path) to DIR/<base>.o, gcov-instrumented.
compile() {
	_d=$1 _s=$2
	shift 2
	mkdir -p "$build/$_d"
	# shellcheck disable=SC2086
	$CC $CFLAGS "$@" -c "$_s" -o "$build/$_d/$(basename "$_s" .c).o" || exit 1
}

# runTest NAME: run build/NAME/test; one result line (its summary), the
# full output only when it fails.
runTest() {
	if "$build/$1/test" > "$build/$1/out" 2>&1; then
		echo "ok   stub: $1: $(tail -n 1 "$build/$1/out")"
	else
		cat "$build/$1/out"
		echo "FAIL stub: $1"
		status=1
	fi
}

# --- rpibtpower: stub libgpio -------------------------------------------
buildPower() {
	d=power
	compile $d "$root/tools/rpibtpower.c" -I"$stub/inc" -I"$root/lib" -Dmain=rpibtpowerMain
	compile $d "$root/lib/btgpio.c" -I"$root/lib"
	compile $d "$root/lib/btboard.c" -I"$root/lib" -I"$root/driver"
	compile $d "$root/lib/btwait.c" -I"$root/lib"
	compile $d "$root/driver/auxmu.c" -I"$root/driver"
	compile $d "$stub/power_test.c" -I"$stub"
	compile $d "$stub/stubrun.c"
	compile $d "$stub/gpiostub.c" -I"$stub"
	$CC $CFLAGS -o "$build/$d/test" "$build/$d"/*.o || exit 1
}

buildPower
runTest power

# --- rpibtlink + rpibtattach: stub libnetgraph, libutil, kldload ---------
buildNetgraph() {
	d=netgraph
	inc="-I$stub/inc -I$root/lib -I$root/driver -I$root/tools"
	compile $d "$root/tools/rpibtlink.c" $inc
	compile $d "$root/tools/rpibtattach.c" $inc -Dmain=rpibtattachMain
	for f in ng_main link_test attach_test attach_daemon_test; do
		compile $d "$stub/$f.c" -I"$stub" -I"$stub/inc" -I"$root/lib" -I"$root/driver"
	done
	compile $d "$stub/ngstub.c" -I"$stub/inc" -I"$root/lib" -I"$root/driver" -I"$stub"
	compile $d "$stub/stubrun.c"
	$CC $CFLAGS -o "$build/$d/test" "$build/$d"/*.o || exit 1
}

buildNetgraph
runTest netgraph

# --- ng_h4 node against the kernel shim ----------------------------------
buildNode() {
	d=node
	k="-D_KERNEL -I$stub/kern -I$root/driver -Wno-unused-parameter"
	for f in h4frame ng_h4 ng_h4_data ng_h4_msg; do
		compile $d "$root/driver/$f.c" $k
	done
	for f in node_main node_life_test node_msg_test node_rx_test node_tx_test; do
		compile $d "$stub/$f.c" $k -I"$stub"
	done
	compile $d "$stub/kern/kshim.c" $k
	compile $d "$stub/kern/kshimng.c" $k
	$CC $CFLAGS -o "$build/$d/test" "$build/$d"/*.o || exit 1
}

buildNode
runTest node

# --- rpibtuart diagnostic module against its kernel shim ------------------
buildUart() {
	d=uart
	compile $d "$root/driver/rpibtuart.c" -D_KERNEL -I"$stub/uartkern" \
	    -I"$root/driver" -Wno-unused-parameter
	compile $d "$root/driver/pl011regs.c" -I"$root/driver"
	compile $d "$stub/uart_test.c" -I"$stub"
	$CC $CFLAGS -o "$build/$d/test" "$build/$d"/*.o || exit 1
}

buildUart
runTest uart
# --- rpibtaux module against its own shim (auxk/) -------------------------
# phandle_t is unsigned and FreeBSD compares it with -1, hence the -Wno.
buildAux() {
	d=aux
	k="-D_KERNEL -I$stub/auxk -I$root/driver -Wno-sign-compare"
	compile $d "$root/driver/rpibtaux/rpibtaux.c" $k
	compile $d "$root/driver/auxmu.c" $k
	compile $d "$stub/auxk/auxshim.c" $k
	compile $d "$stub/aux_test.c" -I"$stub"
	$CC $CFLAGS -o "$build/$d/test" "$build/$d"/*.o || exit 1
}

buildAux
runTest aux

# --- rpibtatt: socket calls replaced by a scripted peer -------------------
buildAtt() {
	d=att
	compile $d "$root/tools/rpibtatt.c" -I"$stub/inc" -I"$root/lib" \
	    -Dmain=rpibtattMain
	compile $d "$root/lib/btatt.c" -I"$root/lib"
	compile $d "$root/lib/btaddr.c" -I"$root/lib"
	compile $d "$stub/att_test.c" -I"$stub"
	compile $d "$stub/stubrun.c"
	$CC $CFLAGS -o "$build/$d/test" "$build/$d"/*.o || exit 1
}

buildAtt
runTest att

# --- coverage -------------------------------------------------------------
# covLine DIR SRC: print "<file> <pct>%" and fail under the threshold.
covLine() {
	_pct=$(cd "$build/$1" && gcov -n -o . "$2" 2>/dev/null |
	    awk -v f="'$2'" '$1 == "File" && $2 == f { getline; sub(/.*:/, "", $2); sub(/%/, "", $2); print $2 }')
	[ -n "$_pct" ] || _pct=0
	_rel=${2#"$root"/}
	if awk -v p="$_pct" -v t="$THRESHOLD" 'BEGIN { exit !(p + 0 >= t + 0) }'; then
		printf 'ok   coverage: %-24s %s%%\n' "$_rel" "$_pct"
	else
		printf 'FAIL coverage: %-24s %s%% (< %s%%)\n' "$_rel" "$_pct" "$THRESHOLD"
		status=1
	fi
}

if [ "$mode" = coverage ]; then
	covLine power "$root/tools/rpibtpower.c"
	covLine netgraph "$root/tools/rpibtlink.c"
	covLine netgraph "$root/tools/rpibtattach.c"
	for f in ng_h4 ng_h4_data ng_h4_msg; do
		covLine node "$root/driver/$f.c"
	done
	covLine uart "$root/driver/rpibtuart.c"
	covLine aux "$root/driver/rpibtaux/rpibtaux.c"
	covLine att "$root/tools/rpibtatt.c"
fi
exit $status
