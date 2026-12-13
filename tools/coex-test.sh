#!/bin/sh
# SPDX-License-Identifier: BSD-2-Clause
#
# Copyright (c) 2026 The freebsd-rpi-bt authors
#
# On-board coexistence test, Wi-Fi alone against Wi-Fi with Bluetooth
# traffic, run as root (docs/coexistence.md):
#   coex-test.sh -p wifiPeer -b btPeer [-t pingTarget] [-i wlan] [-P port]
#                [-M mbytes] [-c pings] [-r runs] [-m "modes" -W] [-A]
# wifiPeer is the IP address of a host on the Wi-Fi that runs
# `nc -l port > /dev/null`; btPeer the BD address of a Bluetooth device that
# answers l2ping.  The ping latency is measured against pingTarget, the IP
# address or name of a host on the Wi-Fi that answers ICMP; without -t that
# is wifiPeer, which then has to answer both ICMP and TCP.  The TCP transfer
# always goes to wifiPeer.  Per condition: ping latency, then TCP throughput
# (dd | nc, the rate dd reports for mbytes MB), run runs times (default 3);
# the report is the median of the runs.  "Alone" runs with the
# Bluetooth stack stopped, "bt" with it started and an l2ping running.
# Without -m the conditions run at the btc_mode the Wi-Fi driver shows
# now (read only).  -m "1 0" runs them at each listed btc_mode and needs
# -W, the owner's consent to write the Wi-Fi firmware's setting through
# sysctl; the value found at the start is restored at exit.  Without -W
# nothing is written.
# The Bluetooth stack is left running or stopped as it was found
# (trap on exit, INT, TERM, HUP); l2ping started here is stopped.  Never
# edits config.txt or any boot file.  Addresses are masked unless -A.
#
# Environment: RPIBT_SERVICE rpibt, RPIBT_BTC_SYSCTL (hw.cywfm.btc_mode), RPIBT_NC_FLAGS (-N),
# RPIBT_L2PING_FLAGS (none).
# Output and keys: docs/testing.md, "On-board test scripts".

set -u
here=$(cd "$(dirname "$0")" && pwd)
if [ ! -r "$here/bt-test-lib.sh" ]; then
	echo "coex-test: bt-test-lib.sh not found next to the script" >&2
	exit 2
fi
. "$here/bt-test-lib.sh"
btName=coex-test

wifiPeer=
pingPeer=
btPeer=
iface=wlan0
port=5001
mbytes=100
pings=20
runs=3
modes=
allowWrite=0
btcSysctl=${RPIBT_BTC_SYSCTL:-hw.cywfm.btc_mode}
ncFlags=${RPIBT_NC_FLAGS--N}
pingFlags=${RPIBT_L2PING_FLAGS:-}
usage="coex-test.sh -p wifiPeer -b btPeer [-t pingTarget] [-i wlan] [-P port] [-M mbytes] [-c pings] [-r runs] [-m \"modes\" -W] [-A]"

while getopts p:b:t:i:P:M:c:r:m:WA opt; do
	case $opt in
	p) wifiPeer=$OPTARG ;;
	b) btPeer=$OPTARG ;;
	t) pingPeer=$OPTARG ;;
	i) iface=$OPTARG ;;
	P) port=$OPTARG ;;
	M) mbytes=$OPTARG ;;
	c) pings=$OPTARG ;;
	r) runs=$OPTARG ;;
	m) modes=$OPTARG ;;
	W) allowWrite=1 ;;
	A) btUnmask=1 ;;
	*) btUsage "$usage" ;;
	esac
done
shift $((OPTIND - 1))
[ $# -eq 0 ] || btUsage "$usage"
[ -n "$wifiPeer" ] && [ -n "$btPeer" ] || btUsage "$usage"
[ -n "$pingPeer" ] || pingPeer=$wifiPeer
btNumber "$port" || btUsage "$usage"
btNumber "$mbytes" || btUsage "$usage"
btNumber "$pings" || btUsage "$usage"
btNumber "$runs" || btUsage "$usage"
for m in $modes; do
	case $m in '' | *[!0-9]*) btUsage "$usage" ;; esac
done
[ -z "$modes" ] || [ "$allowWrite" = 1 ] || btRefuse "-m writes the Wi-Fi firmware setting; it needs -W (owner's consent)"

ifconfig "$iface" 2> /dev/null | grep -q 'status: associated' || btRefuse "$iface is not associated"
ping -c 1 "$pingPeer" > /dev/null 2>&1 || btRefuse "no answer from $pingPeer"
startMode=$(sysctl -n "$btcSysctl" 2> /dev/null)
if [ -z "$startMode" ]; then
	[ -z "$modes" ] || btRefuse "$btcSysctl cannot be read; no mode to restore"
	startMode=-
fi

btInit || btRefuse "no work directory"
btStackSave
pingPid=
btOnExit 'btStopBg pingPid'
if [ -n "$modes" ]; then
	btOnExit 'sysctl "$btcSysctl=$startMode"'
fi
btKey btcModeStart "$startMode"

# measureOnce: one ping run and one TCP transfer; sets got, loss, avg, mbit.
measureOnce() {
	out=$btWork/ping.out
	ping -c "$pings" -i 0.2 "$pingPeer" > "$out" 2>&1
	got=$(sed -n 's/.* \([0-9]*\) packets received.*/\1/p' "$out" | head -n 1)
	loss=$(sed -n 's/.* \([0-9.]*\)% packet loss.*/\1/p' "$out" | head -n 1)
	avg=$(sed -n 's/^round-trip.* = [0-9.]*\/\([0-9.]*\)\/.*/\1/p' "$out" | head -n 1)
	dd if=/dev/zero bs=1m count="$mbytes" 2> "$btWork/dd.out" | nc $ncFlags "$wifiPeer" "$port" > /dev/null 2>&1
	bps=$(sed -n 's/.* (\([0-9]*\) bytes\/sec).*/\1/p' "$btWork/dd.out" | head -n 1)
	mbit=$(awk -v b="${bps:-0}" 'BEGIN { if (b > 0) printf "%.1f", b * 8 / 1000000; else print "-" }')
}

# measure tag: runs times measureOnce; the median round trip, loss and
# throughput become keys prefix tag, two checks count the runs that worked.
measure() {
	tag=$1
	rtts= losses= mbits= pingOk=0 tcpOk=0 r=1
	while [ "$r" -le "$runs" ]; do
		measureOnce
		rtts="$rtts ${avg:--}" losses="$losses ${loss:--}" mbits="$mbits $mbit"
		[ "${got:-0}" -le 0 ] || pingOk=$((pingOk + 1))
		[ "$mbit" = - ] || tcpOk=$((tcpOk + 1))
		r=$((r + 1))
	done
	# shellcheck disable=SC2086
	btKey "${tag}RttAvgMs" "$(btMedian $rtts)"
	# shellcheck disable=SC2086
	btKey "${tag}LossPct" "$(btMedian $losses)"
	# shellcheck disable=SC2086
	lastMbit=$(btMedian $mbits)
	btKey "${tag}Mbit" "$lastMbit"
	btCheck "${tag}Ping" "$pingOk" "$runs" "no ping reply from the peer"
	btCheck "${tag}Tcp" "$tcpOk" "$runs" "dd reported no rate; is nc -l $port running on the peer?"
}

# condition mode: Wi-Fi alone (stack down), then with Bluetooth traffic.
condition() {
	if btStackIsUp; then btStackStop; fi
	measure "${1}Alone"
	aloneMbit=$lastMbit
	btStackStart
	l2ping -a "$btPeer" -c 100000 $pingFlags > "$btWork/l2.out" 2>&1 &
	pingPid=$!
	sleep 2
	measure "${1}Bt"
	btStopBg pingPid
	replies=$(grep -c 'bytes from' "$btWork/l2.out")
	btKey "${1}BtL2pingReplies" "$replies"
	if [ "$replies" -gt 0 ]; then good=1; else good=0; fi
	btCheck "${1}BtLink" "$good" 1 "l2ping got no reply during the measurement"
	btKey "${1}BtOverAlonePct" "$(btRatio "$lastMbit" "$aloneMbit")"
}

if [ -z "$modes" ]; then
	condition cur
else
	for m in $modes; do
		sysctl "$btcSysctl=$m" > /dev/null 2>&1
		now=$(sysctl -n "$btcSysctl" 2> /dev/null)
		if [ "$now" = "$m" ]; then good=1; else good=0; fi
		btCheck "m${m}Write" "$good" 1 "$btcSysctl reads ${now:-nothing} after the write"
		[ "$good" = 1 ] || continue
		condition "m${m}"
	done
fi
btSummary
