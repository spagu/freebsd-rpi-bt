#!/bin/sh
# SPDX-License-Identifier: BSD-2-Clause
#
# Copyright (c) 2026 The freebsd-rpi-bt authors
#
# tools/radio-test.sh with a failing step at each stage (reported, undone in
# reverse, the next cycle runs, exit status 1) and a board that stops (the
# log names the last step, written and flushed before it ran).  Stubs and
# runner: radio-stubs.sh.
#   sh tests/sh/test_radio_test_fail.sh

NAME=radio-test-fail
. "$(dirname "$0")/lib.sh"
mktmp
. "$(dirname "$0")/radio-stubs.sh"

P="rpibtpower -f /dev/gpioc0 -p 42"
PROBE="rpibtprobe -d /dev/cuau0 -s 115200 -q"
FW="rpibtfw -d /dev/cuau0 -s 115200 -D /usr/local/share/rpibt/firmware -S auto -q"
ATT="rpibtattach -d /dev/cuau0 -s 115200 -n ubt8 -p $PIDF"
lines() { printf '%s\n' "$@"; }
calls() { grep -v '^sync\|^sysctl' "$LOG"; }
KS="kldstat -q -m ng_h4"

# failCase what stage step version rx-tx calls...: two cycles with the
# failure already set up; both fail the same way, each cycle runs the calls.
failCase() {
	_what=$1 _stage=$2 _step=$3 _ver=$4 _rxtx=$5
	shift 5
	run -n 2
	expectStatus "$_what" 1 "$rc"
	expectEq "$_what: cycle 1 reported" "cycle 1: stage=$_stage result=FAILED:$_step version=$_ver addr=$_addr time_ms=$_ms $_rxtx errors=$_err" "$(grep '^cycle 1:' "$OUT")"
	expectEq "$_what: cycle 2 ran the same" "cycle 2: stage=$_stage result=FAILED:$_step version=$_ver addr=$_addr time_ms=$_ms $_rxtx errors=$_err" "$(grep '^cycle 2:' "$OUT")"
	_one=$(lines "$@" "ngctl list" "$KS")
	expectEq "$_what: steps, undone in reverse, clean check, twice" "$(lines "$_one" "$_one")" "$(calls)"
	expectIn "$_what: final line" "$OUT" "radio-test: 0 of 2 cycles ok"
}
_addr=- _ms=- _err=-

reset; echo 0 > "$WORK/out.rpibtpower.2"; echo 0 > "$WORK/out.rpibtpower.5"
failCase "power line reads 0" none power-line -/- "rx=- tx=-" "$P cycle" "$P status" "$P off"
reset; : > "$WORK/fail.rpibtpower.cycle"
failCase "power cycle fails" none power-cycle -/- "rx=- tx=-" "$P cycle" "$P off"
reset; : > "$WORK/fail.rpibtprobe"
_addr=-
failCase "probe fails" power probe -/- "rx=- tx=-" "$P cycle" "$P status" "$PROBE" "$P off"
reset; : > "$WORK/fail.rpibtfw"
_addr=43:43:b0:12:34:56
failCase "patch fails" probe patch 0x2209/- "rx=- tx=-" "$P cycle" "$P status" "$PROBE" "$FW" "$P off"
reset; : > "$WORK/fail.rpibtattach"
_addr=b8:27:eb:12:34:56 _ms=612
failCase "attach fails" patch attach 0x2209/0x4106 "rx=- tx=-" "$P cycle" "$P status" "$PROBE" "$FW" \
    "$KS" "kldload ng_h4" "$ATT" "$P off" "kldunload ng_h4"
reset; : > "$WORK/fail.kldload"
failCase "module load fails" patch module-load 0x2209/0x4106 "rx=- tx=-" "$P cycle" "$P status" "$PROBE" "$FW" \
    "$KS" "kldload ng_h4" "$P off"
reset; echo 'no such node' > "$WORK/out.ngctl.1"; echo 'no such node' > "$WORK/out.ngctl.2"
failCase "counters not parsable" patch counters-parse 0x2209/0x4106 "rx=- tx=-" "$P cycle" "$P status" "$PROBE" "$FW" \
    "$KS" "kldload ng_h4" "$ATT" "ngctl info ubt8:" "ngctl msg ubt8: get_stat" "rpibtattach: SIGTERM" "$P off" \
    "kldunload ng_h4"
_err=0
reset; : > "$WORK/fail.service.onestart"
failCase "stack start fails" attach stack-start 0x2209/0x4106 "rx=10 tx=10" "$P cycle" "$P status" "$PROBE" "$FW" \
    "$KS" "kldload ng_h4" "$ATT" "ngctl info ubt8:" "ngctl msg ubt8: get_stat" "service bluetooth onestart ubt8" \
    "service bluetooth onestop ubt8" "rpibtattach: SIGTERM" "$P off" "kldunload ng_h4"
reset; : > "$WORK/fail.hccontrol.read_bd_addr"
failCase "read_bd_addr fails" attach read-bd-addr 0x2209/0x4106 "rx=10 tx=10" "$P cycle" "$P status" "$PROBE" "$FW" \
    "$KS" "kldload ng_h4" "$ATT" "ngctl info ubt8:" "ngctl msg ubt8: get_stat" "service bluetooth onestart ubt8" \
    "hccontrol -n ubt8hci read_bd_addr" "service bluetooth onestop ubt8" "rpibtattach: SIGTERM" "$P off" \
    "kldunload ng_h4"
reset; : > "$WORK/fail.service.onestop"
failCase "stack stop fails, the rest is still undone" stack stack-stop 0x2209/0x4106 "rx=20 tx=20" "$P cycle" "$P status" "$PROBE" "$FW" \
    "$KS" "kldload ng_h4" "$ATT" "ngctl info ubt8:" "ngctl msg ubt8: get_stat" "service bluetooth onestart ubt8" \
    "hccontrol -n ubt8hci read_bd_addr" "hccontrol -n ubt8hci read_local_version_information" "ngctl msg ubt8: get_stat" \
    "service bluetooth onestop ubt8" "rpibtattach: SIGTERM" "$P off" "kldunload ng_h4"

# A failed cycle does not stop the run: only the first cycle fails here.
reset; : > "$WORK/failonce.rpibtfw"
run -n 3 -s patch
expectStatus "failure in cycle 1" 1 "$rc"
expectIn "cycle 1 failed" "$OUT" "cycle 1: stage=probe result=FAILED:patch"
expectIn "cycle 2 ran and is ok" "$OUT" "cycle 2: stage=patch result=ok"
expectIn "cycle 3 ran and is ok" "$OUT" "cycle 3: stage=patch result=ok"
expectIn "2 of 3" "$OUT" "radio-test: 2 of 3 cycles ok"

# Something left behind fails the cycle, named.
reset; : > "$WORK/keepnode"
run -s attach
expectIn "node left" "$OUT" "cycle 1: stage=attach result=FAILED:clean-check"
expectIn "node left: named in the log" "$RLOG" "left behind: node"
expectStatus "node left" 1 "$rc"
reset; : > "$WORK/keeppid"
run -s attach
expectIn "pid file left: named in the log" "$RLOG" "left behind: pid-file"
reset; : > "$WORK/ignoreterm"; : > "$WORK/fastsleep"
run -s attach
expectIn "rpibtattach ignores SIGTERM: named in the log" "$RLOG" "alive after 10 s"
expectIn "rpibtattach ignores SIGTERM: failure" "$OUT" "result=FAILED:attach-stop"
[ ! -r "$PIDF" ] || kill -KILL "$(cat "$PIDF")" 2>/dev/null
reset; : > "$WORK/loaded"; : > "$WORK/fail.kldunload"
run -s attach
expectIn "module left: named in the log" "$RLOG" "kldunload ng_h4"
expectIn "module left: failure" "$OUT" "result=FAILED:module-unload"

# The board stops at a step: the log's last line is that step, never its result.
for h in rpibtpower.cycle rpibtprobe rpibtfw rpibtattach service.onestart hccontrol.read_bd_addr; do
	reset; : > "$WORK/hang.$h"
	run
	cmd=${h%%.*}
	expectStatus "hang in $cmd" 137 "$rc"
	last=$(tail -n 1 "$RLOG")
	case $last in
	*" step "[0-9]*": "*"$cmd"*) check ok "hang in $h: last log line is the step: $last" ;;
	*) check fail "hang in $h: last log line is not the step: $last" ;;
	esac
	expectNotIn "hang in $h: no result line for it" "$RLOG" "result $(sed -n 's/.* step \([0-9]*\) .*/\1/p' "$RLOG" | tail -n 1) "
done

# The log is flushed (sync) before each step's command runs.  The daemon stub
# writes "rpibtattach: SIGTERM" to the same log from its own process, at a
# moment the script does not control (it can land between a sync and the next
# call); lines of that form are not calls and do not count as the line before.
reset
run
unsynced=$(awk '$1 ~ /:$/ { next } $1 ~ /^(rpibtpower|rpibtprobe|rpibtfw|rpibtattach|service|hccontrol)$/ && prev != "sync" { n++ } { prev = $1 } END { print n + 0 }' "$LOG")
expectEq "sync before every program call" 0 "$unsynced"
expectEq "sync after every step too" yes "$([ "$(grep -c '^sync' "$LOG")" -ge 30 ] && echo yes)"
finish
