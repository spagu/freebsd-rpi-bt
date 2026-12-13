#!/bin/sh
# SPDX-License-Identifier: BSD-2-Clause
#
# Copyright (c) 2026 The freebsd-rpi-bt authors
#
# tools/coex-test.sh with stub commands (bt-stubs.sh): conditions alone and
# with Bluetooth traffic, the btc_mode write behind -W and its restore,
# parsed output of ping and dd, a separate ping target (-t), failures,
# refusals, usage.
#   sh tests/sh/test_bt_coex.sh

NAME=coex-test
. "$(dirname "$0")/lib.sh"
mktmp
W=$WORK
L=$W/log
. "$(dirname "$0")/bt-stubs.sh"

BT=b8:27:eb:aa:bb:cc
WIFI=192.0.2.7
PINGER=192.0.2.9
MODE=$W/sysctl.hw.cywfm.btc_mode
count() { grep -c -- "$1" "$L"; }
setup() {
	reset
	echo 1 > "$MODE"
}

setup
run coex-test.sh -p $WIFI -b $BT
expectStatus "read only, current mode" 0 "$rc"
expectIn "wifi alone, ping" "$OUT" "check curAlonePing: 3 of 3 ok"
expectIn "wifi alone, tcp" "$OUT" "check curAloneTcp: 3 of 3 ok"
expectIn "with bt, ping" "$OUT" "check curBtPing: 3 of 3 ok"
expectIn "with bt, tcp" "$OUT" "check curBtTcp: 3 of 3 ok"
expectIn "bt link" "$OUT" "check curBtLink: 1 of 1 ok"
expectIn "closing line" "$OUT" "coex-test: 5 of 5 checks ok"
expectIn "parsed keys, alone" "$OUT" "curAloneRttAvgMs=2.5 curAloneLossPct=0.0"
expectIn "rate from dd" "$OUT" "curAloneMbit=419.4"
expectIn "ratio" "$OUT" "curBtOverAlonePct=100"
expectIn "mode read" "$OUT" "btcModeStart=1"
expectNotIn "device masked" "$OUT" "aa:bb:cc"
expectEq "nothing written" 0 "$(count '^sysctl .*=')"
expectEq "three runs of each measurement per condition" "6 6 6" "$(count '^dd ') $(count '^nc ') $(count '^ping -c 20 -i 0.2')"
expectIn "tcp command" "$L" "nc -N $WIFI 5001"
expectIn "dd command" "$L" "dd if=/dev/zero bs=1m count=100"
expectIn "bt traffic" "$L" "l2ping -a $BT -c 100000"
expectEq "stack down for the alone part, stopped again at exit" "yes" "$([ ! -e "$W/up" ] && echo yes)"

setup
: > "$W/up"
export RPIBT_NC_FLAGS= RPIBT_BTC_SYSCTL=hw.cywfm.btc_mode RPIBT_L2PING_FLAGS=-f; run coex-test.sh -p $WIFI -b $BT -i wlan1 -P 7000 -M 20 -c 5 -r 1 -A; unset RPIBT_NC_FLAGS RPIBT_BTC_SYSCTL RPIBT_L2PING_FLAGS
expectStatus "options and variables" 0 "$rc"
expectIn "interface" "$L" "ifconfig wlan1"
expectIn "no nc flags" "$L" "nc $WIFI 7000"
expectIn "megabytes" "$L" "dd if=/dev/zero bs=1m count=20"
expectIn "pings" "$L" "ping -c 5 -i 0.2 $WIFI"
expectEq "-r 1: one run per measurement" "2 2 2" "$(count '^dd ') $(count '^nc ') $(count '^ping -c 5 -i 0.2')"
expectIn "-r 1: check counts" "$OUT" "check curAlonePing: 1 of 1 ok"
expectIn "l2ping flags" "$L" "l2ping -a $BT -c 100000 -f"
expectEq "stack running again (it was up)" yes "$([ -e "$W/up" ] && echo yes)"
expectEq "stack was stopped for the alone part" 1 "$(count 'onestop')"

# A separate ping target: ICMP goes to it, the TCP transfer to the peer.
setup
: > "$W/fail.ping.$WIFI"
run coex-test.sh -p $WIFI -b $BT -t $PINGER
expectStatus "peer answers TCP only, target answers ICMP" 0 "$rc"
expectEq "pings go to the target" "6" "$(count "^ping -c 20 -i 0.2 $PINGER")"
expectEq "the peer is not pinged" 0 "$(count "^ping .*$WIFI")"
expectEq "the target is checked once before the run" 1 "$(count "^ping -c 1 $PINGER")"
expectIn "tcp still goes to the peer" "$L" "nc -N $WIFI 5001"
expectIn "ping keys" "$OUT" "curAloneRttAvgMs=2.5 curAloneLossPct=0.0"
expectIn "closing line" "$OUT" "coex-test: 5 of 5 checks ok"
setup
: > "$W/fail.ping.$WIFI"
run coex-test.sh -p $WIFI -b $BT
expectStatus "without -t the peer must answer ICMP" 2 "$rc"
expectIn "names the peer" "$OUT" "no answer from $WIFI"
setup
: > "$W/fail.ping.$PINGER"
run coex-test.sh -p $WIFI -b $BT -t $PINGER
expectStatus "the target does not answer" 2 "$rc"
expectIn "names the target" "$OUT" "no answer from $PINGER"
expectNotIn "nothing started" "$L" "onestart"
setup
run coex-test.sh -p $WIFI -b $BT -t $WIFI
expectStatus "-t equal to the peer" 0 "$rc"
expectEq "same as the default" "6" "$(count "^ping -c 20 -i 0.2 $WIFI")"

# Writing the setting: only with -W; the original value comes back.
setup
run coex-test.sh -p $WIFI -b $BT -m "1 0"
expectStatus "-m without -W" 2 "$rc"
expectIn "says so" "$OUT" "needs -W"
expectEq "nothing written" 0 "$(count '^sysctl .*=')"

setup
run coex-test.sh -p $WIFI -b $BT -m "0 1" -W
expectStatus "two modes" 0 "$rc"
expectIn "write check, first mode" "$OUT" "check m0Write: 1 of 1 ok"
expectIn "write check, second mode" "$OUT" "check m1Write: 1 of 1 ok"
expectIn "closing line" "$OUT" "coex-test: 12 of 12 checks ok"
expectIn "keys per mode" "$OUT" "m0AloneMbit=419.4"
expectIn "keys per mode, with bt" "$OUT" "m1BtMbit=419.4"
expectEq "writes in order, original restored" "$(lines "sysctl hw.cywfm.btc_mode=0" \
    "sysctl hw.cywfm.btc_mode=1" "sysctl hw.cywfm.btc_mode=1")" "$(grep '^sysctl .*=' "$L")"

setup
echo 0 > "$MODE"
run coex-test.sh -p $WIFI -b $BT -m "1" -W
expectEq "restored to 0 after mode 1" 0 "$(cat "$MODE")"

setup
: > "$W/sysctl.ro"
run coex-test.sh -p $WIFI -b $BT -m "0" -W
expectStatus "read-only setting" 1 "$rc"
expectIn "write check fails" "$OUT" "check m0Write: 0 of 1 FAILED"
expectIn "detail" "$OUT" "detail: hw.cywfm.btc_mode reads 1 after the write"
expectNotIn "no measurement" "$OUT" "m0AlonePing"

setup
rm -f "$MODE"
run coex-test.sh -p $WIFI -b $BT -m "1" -W
expectStatus "setting cannot be read" 2 "$rc"
expectIn "says so" "$OUT" "cannot be read"
setup
rm -f "$MODE"
run coex-test.sh -p $WIFI -b $BT
expectStatus "no -m: runs without a mode" 0 "$rc"
expectIn "mode unknown" "$OUT" "btcModeStart=-"

# The report is the median of the runs.
setup
echo 104857600 > "$W/rate.dd.1"
echo 26214400 > "$W/rate.dd.2"
echo 78643200 > "$W/rate.dd.3"
for k in 2:3.0 3:1.0 4:2.0; do
	printf -- '--- p ---\n20 packets transmitted, 20 packets received, 0.0%% packet loss\nround-trip min/avg/max/stddev = 1.0/%s/9.0/0.5 ms\n' "${k#*:}" > "$W/out.ping.-c.${k%%:*}"
done
run coex-test.sh -p $WIFI -b $BT
expectStatus "three different runs" 0 "$rc"
expectIn "median throughput" "$OUT" "curAloneMbit=629.1"
expectIn "median round trip" "$OUT" "curAloneRttAvgMs=2.0"
expectIn "ratio of the medians" "$OUT" "curBtOverAlonePct=67"

setup
echo 104857600 > "$W/rate.dd.1"
echo 26214400 > "$W/rate.dd.2"
for k in 2:3.0 3:1.0; do
	printf -- '--- p ---\n20 packets transmitted, 20 packets received, 0.0%% packet loss\nround-trip min/avg/max/stddev = 1.0/%s/9.0/0.5 ms\n' "${k#*:}" > "$W/out.ping.-c.${k%%:*}"
done
run coex-test.sh -p $WIFI -b $BT -r 2
expectStatus "two runs" 0 "$rc"
expectIn "even count: mean of the middle two, throughput" "$OUT" "curAloneMbit=524.3"
expectIn "even count: mean of the middle two, round trip" "$OUT" "curAloneRttAvgMs=2 "

# Measurements that fail.
setup
printf 'ping: sendto: no route\n' > "$W/out.ping.-c.2"
run coex-test.sh -p $WIFI -b $BT
expectStatus "one run without ping reply" 1 "$rc"
expectIn "ping check counts the runs" "$OUT" "check curAlonePing: 2 of 3 FAILED"
expectIn "median of the two runs that answered" "$OUT" "curAloneRttAvgMs=2.5 curAloneLossPct=0 "

setup
for k in 2 3 4; do printf 'ping: sendto: no route\n' > "$W/out.ping.-c.$k"; done
run coex-test.sh -p $WIFI -b $BT
expectStatus "no ping reply at all" 1 "$rc"
expectIn "ping check fails" "$OUT" "check curAlonePing: 0 of 3 FAILED"
expectIn "keys show no value" "$OUT" "curAloneRttAvgMs=- curAloneLossPct=-"

setup
: > "$W/out.dd"
run coex-test.sh -p $WIFI -b $BT
expectStatus "dd reports no rate" 1 "$rc"
expectIn "tcp check fails" "$OUT" "check curAloneTcp: 0 of 3 FAILED"
expectIn "detail names the listener" "$OUT" "is nc -l 5001 running on the peer?"
expectIn "no ratio" "$OUT" "curBtOverAlonePct=-"

setup
echo nothing > "$W/out.l2ping"
run coex-test.sh -p $WIFI -b $BT
expectStatus "no bt replies" 1 "$rc"
expectIn "link check fails" "$OUT" "check curBtLink: 0 of 1 FAILED"

# Refusals and usage.
setup
: > "$W/noassoc"
run coex-test.sh -p $WIFI -b $BT
expectStatus "not associated" 2 "$rc"
expectIn "says so" "$OUT" "wlan0 is not associated"
setup
: > "$W/fail.ping"
run coex-test.sh -p $WIFI -b $BT
expectStatus "peer does not answer" 2 "$rc"
expectNotIn "nothing started" "$L" "onestart"

setup
run coex-test.sh -b $BT
expectStatus "no wifi peer" 2 "$rc"
expectIn "usage text" "$OUT" "usage: coex-test.sh -p wifiPeer -b btPeer"
for bad in "-p $WIFI" "-p $WIFI -b $BT -P 0" "-p $WIFI -b $BT -M x" "-p $WIFI -b $BT -c 0" "-p $WIFI -b $BT -r 0" "-p $WIFI -b $BT -t" \
    "-p $WIFI -b $BT -m x -W" "-p $WIFI -b $BT -m '' -W extra" "-x"; do
	setup
	eval "run coex-test.sh $bad"
	expectStatus "bad argument: $bad" 2 "$rc"
done

setup
TESTTMP=$W/nonexistent
run coex-test.sh -p $WIFI -b $BT
expectStatus "no work directory" 2 "$rc"

mkdir -p "$W/lone"
cp "$REPO/tools/coex-test.sh" "$W/lone/"
run "$W/lone/coex-test.sh" -p $WIFI -b $BT 
expectStatus "no library" 2 "$rc"

# A signal during the transfer: the setting is written back.
setup
: > "$W/hang.nc"
runBg coex-test.sh -p $WIFI -b $BT -m "0" -W
waitFor "$W/hang.pid"
kill -TERM "$(cat "$W/script.pid")"
kill "$(cat "$W/hang.pid")"
wait "$SPID"
expectStatus "TERM during the transfer" 130 "$?"
expectEq "setting back to 1" 1 "$(cat "$MODE")"

finish
