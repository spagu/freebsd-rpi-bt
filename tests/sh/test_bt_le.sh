#!/bin/sh
# SPDX-License-Identifier: BSD-2-Clause
#
# Copyright (c) 2026 The freebsd-rpi-bt authors
#
# tools/le-test.sh with stub commands (bt-stubs.sh): the steps of the Low
# Energy plan, the optional connection, the optional ATT step (rpibtatt),
# expected texts, failures, cleanup, usage.
#   sh tests/sh/test_bt_le.sh

NAME=le-test
. "$(dirname "$0")/lib.sh"
mktmp
W=$WORK
L=$W/log
. "$(dirname "$0")/bt-stubs.sh"

PEER=b8:27:eb:aa:bb:cc
H="hccontrol -n ubt8hci"

reset
run le-test.sh
expectStatus "no connection peer" 0 "$rc"
expectEq "steps in order, advertising off and stack down at exit" "$(lines \
    "service rpibt onestatus" "service rpibt onestatus" "service rpibt onestart" "service rpibt onestatus" \
    "$H reset" "$H read_bd_addr" "$H read_buffer_size" "$H le_read_buffer_size" \
    "$H read_le_host_support" "$H le_read_local_supported_features" "$H le_enable enable" \
    "$H le_scan -a -v -n 10" "$H read_neighbor_cache" "$H le_set_advertising_param" \
    "$H le_set_advertising_data -n rpibt -f 06" "$H le_set_advertising_enable enable" \
    "$H le_set_advertising_enable disable" "$H le_set_advertising_enable disable" \
    "service rpibt onestatus" "service rpibt onestop")" "$(calls)"
expectIn "stack check" "$OUT" "check stackUp: 1 of 1 ok"
expectIn "scan seen" "$OUT" "check leScanSeen: 1 of 1 ok"
expectIn "advertising on" "$OUT" "check advertisingEnable: 1 of 1 ok"
expectIn "closing line" "$OUT" "le-test: 15 of 15 checks ok"
expectIn "keys" "$OUT" "scanReports=1"
expectIn "connection skipped" "$OUT" "skipped=connect"
expectNotIn "device address masked" "$OUT" "aa:bb:cc"

reset
run le-test.sh -a $PEER -t random -s 5 -A
expectStatus "with a peer" 0 "$rc"
expectIn "scan count" "$L" "$H le_scan -a -v -n 5"
expectIn "connect with type" "$L" "$H le_connect -a $PEER -t random -v"
expectIn "list shows the handle" "$OUT" "check readConnectionList: 1 of 1 ok"
expectIn "disconnect" "$L" "$H disconnect 42 0x13"
expectEq "disconnected once only" 1 "$(grep -c ' disconnect ' "$L")"
expectIn "closing line" "$OUT" "le-test: 18 of 18 checks ok"
expectNotIn "no skip key" "$OUT" "skipped="

# rpibtatt on PATH: the ATT step after the connection steps, with -a only.
mkStub rpibtatt << 'BODY'
printf 'connect=ok\nmtu=ok\nclientMtu=23\nserverMtu=247\nattMtu=23\n'
printf 'name=ok\nnameHandle=0x0003\ndeviceName=peer\notherPdus=0\n'
BODY

reset
run le-test.sh -a $PEER -t random
expectStatus "ATT step" 0 "$rc"
expectEq "ATT step last, after the disconnect" "rpibtatt -q -n -a $PEER -t random" \
    "$(grep -v '^service \|le_set_advertising_enable disable' "$L" | tail -n 1)"
expectIn "ATT check" "$OUT" "check attExchange: 1 of 1 ok"
expectIn "MTU key" "$OUT" "attMtu=23"
expectIn "name key" "$OUT" "attName=ok"
expectNotIn "no device name in the summary" "$OUT" "peer"
expectIn "closing line" "$OUT" "le-test: 19 of 19 checks ok"

reset
printf 'connect=failed\nrpibtatt: connect: Operation timed out\n' > "$W/out.rpibtatt"
echo 69 > "$W/rc.rpibtatt.-q"
run le-test.sh -a $PEER
expectStatus "ATT step fails" 1 "$rc"
expectIn "ATT check fails" "$OUT" "check attExchange: 0 of 1 FAILED"
expectIn "ATT detail" "$OUT" "detail: rpibtatt exit 69: rpibtatt: connect: Operation timed out"
expectIn "empty MTU key" "$OUT" "attMtu= "

reset
run le-test.sh
expectNotIn "no ATT step without -a" "$L" "rpibtatt"
expectIn "closing line without -a" "$OUT" "le-test: 15 of 15 checks ok"
rm -f "$BIN/rpibtatt"

reset
run le-test.sh -N ubt5
expectIn "node of -N" "$L" "hccontrol -n ubt5hci reset"

reset
run le-test.sh -a $PEER
expectIn "default address type" "$L" "le_connect -a $PEER -t public -v"

reset
: > "$W/up"
run le-test.sh
expectEq "stack left running" yes "$([ -e "$W/up" ] && echo yes)"
expectNotIn "not started" "$L" "onestart"

reset
echo 'LE Host support: 0x00' > "$W/out.hccontrol.read_le_host_support"
run le-test.sh
expectStatus "host support off, switched on" 0 "$rc"
expectIn "write step" "$L" "$H write_le_host_support 1 0"
expectIn "write check" "$OUT" "check writeLeHostSupport: 1 of 1 ok"

reset
echo 'Scan complete' > "$W/out.hccontrol.le_scan"
run le-test.sh
expectStatus "scan without reports" 1 "$rc"
expectIn "scan seen fails" "$OUT" "check leScanSeen: 0 of 1 FAILED"
expectIn "detail" "$OUT" "detail: no Low Energy device answered the scan"

reset
: > "$W/fail.hccontrol.le_scan"
run le-test.sh
expectStatus "scan fails" 1 "$rc"
expectIn "scan check fails" "$OUT" "check leScan: 0 of 1 FAILED"
expectNotIn "no seen check" "$OUT" "leScanSeen"

reset
echo weird > "$W/out.hccontrol.le_enable"
run le-test.sh
expectStatus "expected text missing" 1 "$rc"
expectIn "detail names the text" "$OUT" "detail: output of le_enable lacks: LE enabled"

reset
echo 'Status: Hardware failure [03]' > "$W/out.hccontrol.reset"
run le-test.sh
expectStatus "HCI error" 1 "$rc"
expectIn "detail shows the line" "$OUT" "detail: hccontrol reset failed: Status: Hardware failure [03]"

reset
: > "$W/fail.hccontrol.le_connect"
run le-test.sh -a $PEER
expectStatus "connect fails" 1 "$rc"
expectIn "connect check fails" "$OUT" "check leConnect: 0 of 1 FAILED"
expectNotIn "no list, no disconnect" "$L" " disconnect "

reset
: > "$W/fail.hccontrol.disconnect"
run le-test.sh -a $PEER
expectStatus "disconnect fails" 1 "$rc"
expectEq "tried again at exit" 2 "$(grep -c ' disconnect ' "$L")"

reset
: > "$W/fail.service.onestart"
run le-test.sh
expectStatus "start fails" 1 "$rc"
expectIn "stack check fails" "$OUT" "check stackUp: 0 of 1 FAILED"

reset
run le-test.sh -x
expectStatus "bad option" 2 "$rc"
expectIn "usage text" "$OUT" "usage: le-test.sh"
for bad in "-t both" "-s 0" "extra"; do
	reset
	run le-test.sh $bad
	expectStatus "bad argument: $bad" 2 "$rc"
done

reset
TESTTMP=$W/nonexistent
run le-test.sh
expectStatus "no work directory" 2 "$rc"

mkdir -p "$W/lone"
cp "$REPO/tools/le-test.sh" "$W/lone/"
run "$W/lone/le-test.sh" 
expectStatus "no library" 2 "$rc"

# A signal during the first command: advertising off, stack back as found.
reset
: > "$W/hang.hccontrol"
runBg le-test.sh
waitFor "$W/hang.pid"
kill -TERM "$(cat "$W/script.pid")"
kill "$(cat "$W/hang.pid")"
wait "$SPID"
expectStatus "TERM during a command" 130 "$?"
expectIn "advertising switched off" "$L" "le_set_advertising_enable disable"
expectEq "stack stopped again" "service rpibt onestop" "$(tail -n 1 "$L")"

finish
