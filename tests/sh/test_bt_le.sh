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

# timeout is not part of the stub set: it logs to timeout.log and runs the
# command; expire.<command> makes it end that command by the limit (124).
cat > "$BIN/timeout" << 'BODY'
#!/bin/sh
echo "$*" >> "$W/timeout.log"
shift
[ ! -e "$W/expire.$1" ] || exit 124
exec "$@"
BODY
chmod +x "$BIN/timeout"
rm -f "$W"/expire.* "$W/timeout.log"
echo 'Neighbor: b8:27:eb:aa:bb:cc LE public' > "$W/neighbor"

# prep: a reset plus a neighbour cache with one advertiser.
prep() {
	reset
	rm -f "$W"/expire.* "$W/timeout.log"
	cp "$W/neighbor" "$W/out.hccontrol.read_neighbor_cache"
	echo 'LE Scan: Enabled' > "$W/out.hccontrol.le_set_scan_enable.1"
	echo 'LE Scan: Disabled' > "$W/out.hccontrol.le_set_scan_enable.2"
}

prep
run le-test.sh
expectStatus "no connection peer" 0 "$rc"
expectEq "steps in order, scan and advertising off, stack down at exit" "$(lines \
    "service rpibt onestatus" "service rpibt onestatus" "service rpibt onestart" "service rpibt onestatus" \
    "$H reset" "$H read_bd_addr" "$H read_buffer_size" "$H le_read_buffer_size" \
    "$H read_le_host_support" "$H le_read_local_supported_features" "$H le_enable enable" \
    "$H le_set_scan_param passive 100 50 public all" "$H le_set_scan_enable enable" \
    "$H le_set_scan_enable disable" "$H read_neighbor_cache" "$H le_set_advertising_param" \
    "$H le_set_advertising_data -n rpibt -f 06" "$H le_set_advertising_enable enable" \
    "$H le_set_advertising_enable disable" "$H le_set_advertising_enable disable" \
    "$H le_set_scan_enable disable" \
    "service rpibt onestatus" "service rpibt onestop")" "$(calls)"
expectNotIn "le_scan never called" "$L" " le_scan"
expectNotIn "le_connect never called" "$L" "le_connect"
expectIn "stack check" "$OUT" "check stackUp: 1 of 1 ok"
expectIn "scan enabled" "$OUT" "check scanEnable: 1 of 1 ok"
expectIn "scan disabled" "$OUT" "check scanDisable: 1 of 1 ok"
expectIn "scan seen" "$OUT" "check leScanSeen: 1 of 1 ok"
expectIn "advertising on" "$OUT" "check advertisingEnable: 1 of 1 ok"
expectIn "closing line" "$OUT" "le-test: 17 of 17 checks ok"
expectIn "keys" "$OUT" "scanReports=1"
expectIn "connection skipped" "$OUT" "skipped=connect"
expectNotIn "device address masked" "$OUT" "aa:bb:cc"
expectEq "every external call under timeout" "$(grep -vc '^sleep ' "$L")" \
    "$(grep -vc ' sleep ' "$W/timeout.log")"
expectIn "scan wait under timeout" "$W/timeout.log" "15 sleep 10"
expectIn "hccontrol under timeout" "$W/timeout.log" "hccontrol -n ubt8hci reset"
expectIn "service under timeout" "$W/timeout.log" "service rpibt onestatus"

prep
run le-test.sh -a $PEER -t random -s 5 -A
expectStatus "with a peer, no rpibtatt" 0 "$rc"
expectIn "scan seconds" "$W/timeout.log" "sleep 5"
expectNotIn "no connect" "$L" "le_connect"
expectIn "skip key for the ATT step" "$OUT" "skipped=att"
expectIn "closing line" "$OUT" "le-test: 17 of 17 checks ok"
expectNotIn "no connect skip key" "$OUT" "skipped=connect"

# rpibtatt on PATH: the connection step, with -a only.
mkStub rpibtatt << 'BODY'
printf 'connect=ok\nmtu=ok\nclientMtu=23\nserverMtu=247\nattMtu=23\n'
printf 'name=ok\nnameHandle=0x0003\ndeviceName=peer\notherPdus=0\n'
BODY

prep
run le-test.sh -a $PEER -t random
expectStatus "ATT step" 0 "$rc"
expectEq "ATT step last" "rpibtatt -q -n -a $PEER -t random" \
    "$(grep -v '^service \|le_set_advertising_enable disable\|le_set_scan_enable disable' "$L" | tail -n 1)"
expectIn "rpibtatt under timeout" "$W/timeout.log" "60 rpibtatt -q -n -a $PEER -t random"
expectIn "ATT check" "$OUT" "check attExchange: 1 of 1 ok"
expectIn "MTU key" "$OUT" "attMtu=23"
expectIn "name key" "$OUT" "attName=ok"
expectNotIn "no device name in the summary" "$OUT" "peer"
expectNotIn "no skip key" "$OUT" "skipped="
expectIn "closing line" "$OUT" "le-test: 18 of 18 checks ok"

prep
printf 'connect=failed\nrpibtatt: connect: Operation timed out\n' > "$W/out.rpibtatt"
echo 69 > "$W/rc.rpibtatt.-q"
run le-test.sh -a $PEER
expectStatus "ATT step fails" 1 "$rc"
expectIn "ATT check fails" "$OUT" "check attExchange: 0 of 1 FAILED"
expectIn "ATT detail" "$OUT" "detail: rpibtatt exit 69: rpibtatt: connect: Operation timed out"
expectIn "empty MTU key" "$OUT" "attMtu= "

prep
touch "$W/expire.rpibtatt"
run le-test.sh -a $PEER
expectStatus "ATT step hangs" 1 "$rc"
expectIn "ATT timeout detail" "$OUT" "detail: rpibtatt exit 124"

prep
run le-test.sh
expectNotIn "no ATT step without -a" "$L" "rpibtatt"
expectIn "closing line without -a" "$OUT" "le-test: 17 of 17 checks ok"
rm -f "$BIN/rpibtatt"

prep
run le-test.sh -N ubt5
expectIn "node of -N" "$L" "hccontrol -n ubt5hci reset"

prep
mkStub rpibtatt << 'BODY'
echo attMtu=23
BODY
run le-test.sh -a $PEER
expectIn "default address type" "$L" "rpibtatt -q -n -a $PEER -t public"
rm -f "$BIN/rpibtatt"

prep
: > "$W/up"
run le-test.sh
expectEq "stack left running" yes "$([ -e "$W/up" ] && echo yes)"
expectNotIn "not started" "$L" "onestart"

prep
echo 'LE Host support: 0x00' > "$W/out.hccontrol.read_le_host_support"
run le-test.sh
expectStatus "host support off, switched on" 0 "$rc"
expectIn "write step" "$L" "$H write_le_host_support 1 0"
expectIn "write check" "$OUT" "check writeLeHostSupport: 1 of 1 ok"

prep
: > "$W/out.hccontrol.read_neighbor_cache"
run le-test.sh
expectStatus "scan without reports" 1 "$rc"
expectIn "scan seen fails" "$OUT" "check leScanSeen: 0 of 1 FAILED"
expectIn "detail" "$OUT" "detail: no Low Energy device answered the scan"
expectIn "no reports key" "$OUT" "scanReports=0"

prep
: > "$W/fail.hccontrol.le_set_scan_param"
run le-test.sh
expectStatus "scan parameters fail" 1 "$rc"
expectIn "scan param check fails" "$OUT" "check scanParam: 0 of 1 FAILED"
expectNotIn "no scan enable" "$L" "le_set_scan_enable enable"
expectNotIn "no neighbour read" "$L" "read_neighbor_cache"
expectIn "still disabled at exit" "$L" "le_set_scan_enable disable"

prep
: > "$W/fail.hccontrol.le_set_scan_enable"
run le-test.sh
expectStatus "scan enable fails" 1 "$rc"
expectIn "scan enable check fails" "$OUT" "check scanEnable: 0 of 1 FAILED"
expectNotIn "no scan wait" "$L" "sleep "
expectEq "scan disabled by the exit handler" 1 "$(grep -c 'le_set_scan_enable disable' "$L")"
expectNotIn "no scan disable check" "$OUT" "check scanDisable"

prep
touch "$W/expire.hccontrol"
run le-test.sh
expectStatus "hccontrol ends by the time limit" 1 "$rc"
expectIn "reset check fails" "$OUT" "check reset: 0 of 1 FAILED"

prep
echo weird > "$W/out.hccontrol.le_enable"
run le-test.sh
expectStatus "expected text missing" 1 "$rc"
expectIn "detail names the text" "$OUT" "detail: output of le_enable lacks: LE enabled"

prep
echo 'Status: Hardware failure [03]' > "$W/out.hccontrol.reset"
run le-test.sh
expectStatus "HCI error" 1 "$rc"
expectIn "detail shows the line" "$OUT" "detail: hccontrol reset failed: Status: Hardware failure [03]"

prep
: > "$W/fail.service.onestart"
run le-test.sh
expectStatus "start fails" 1 "$rc"
expectIn "stack check fails" "$OUT" "check stackUp: 0 of 1 FAILED"

prep
run le-test.sh -x
expectStatus "bad option" 2 "$rc"
expectIn "usage text" "$OUT" "usage: le-test.sh"
for bad in "-t both" "-s 0" "-s x" "extra"; do
	reset
	run le-test.sh $bad
	expectStatus "bad argument: $bad" 2 "$rc"
done

prep
TESTTMP=$W/nonexistent
run le-test.sh
expectStatus "no work directory" 2 "$rc"

mkdir -p "$W/lone"
cp "$REPO/tools/le-test.sh" "$W/lone/"
run "$W/lone/le-test.sh" 
expectStatus "no library" 2 "$rc"

# A signal during the first command: advertising off, stack back as found.
prep
: > "$W/hang.hccontrol"
runBg le-test.sh
waitFor "$W/hang.pid"
kill -TERM "$(cat "$W/script.pid")"
kill "$(cat "$W/hang.pid")"
wait "$SPID"
expectStatus "TERM during a command" 130 "$?"
expectIn "advertising switched off" "$L" "le_set_advertising_enable disable"
expectIn "scan switched off" "$L" "le_set_scan_enable disable"
expectEq "stack stopped again" "service rpibt onestop" "$(tail -n 1 "$L")"

finish
