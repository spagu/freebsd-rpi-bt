#!/bin/sh
# SPDX-License-Identifier: BSD-2-Clause
#
# Copyright (c) 2026 The freebsd-rpi-bt authors
#
# On-board test of the data link to a second Bluetooth device, run as root:
#   link-test.sh -a peer [-c count] [-n cycles] [-N node] [-A]
# peer is its BD address.  Order: start the stack, get_stat; pairing (hcsecd
# on a configuration in a scratch directory, authentication enabled, one
# l2ping); l2ping count packets; sdpcontrol browse; cycles times onestop and
# onestart while an l2ping runs; ng_h4 counters dropsIn and dropsOut before
# and after.  The stack is left running or stopped as it was found; hcsecd
# and l2ping started here are stopped at exit, INT, TERM, HUP.  /etc is not
# touched.  Refused when an hcsecd is already running.  Addresses are masked
# in the output unless -A.
#
# Environment: RPIBT_SERVICE rpibt, RPIBT_NODE ubt8 (-N overrides),
# RPIBT_L2PING_FLAGS (extra l2ping flags, e.g. to shorten the gap between
# packets; none by default), RPIBT_PIN (pin of the scratch hcsecd entry, 0000).
# Output and keys: docs/testing.md, "On-board test scripts".

set -u
here=$(cd "$(dirname "$0")" && pwd)
if [ ! -r "$here/bt-test-lib.sh" ]; then
	echo "link-test: bt-test-lib.sh not found next to the script" >&2
	exit 2
fi
. "$here/bt-test-lib.sh"
btName=link-test

peer=
count=1000
cycles=10
pingFlags=${RPIBT_L2PING_FLAGS:-}
pin=${RPIBT_PIN:-0000}
usage="link-test.sh -a peer [-c count] [-n cycles] [-N node] [-A]"

while getopts a:c:n:N:A opt; do
	case $opt in
	a) peer=$OPTARG ;;
	c) count=$OPTARG ;;
	n) cycles=$OPTARG ;;
	N) btNode=$OPTARG ;;
	A) btUnmask=1 ;;
	*) btUsage "$usage" ;;
	esac
done
shift $((OPTIND - 1))
[ $# -eq 0 ] || btUsage "$usage"
case $peer in
[0-9A-Fa-f][0-9A-Fa-f]:[0-9A-Fa-f][0-9A-Fa-f]:[0-9A-Fa-f][0-9A-Fa-f]:[0-9A-Fa-f][0-9A-Fa-f]:[0-9A-Fa-f][0-9A-Fa-f]:[0-9A-Fa-f][0-9A-Fa-f]) ;;
*) btUsage "$usage" ;;
esac
btNumber "$count" || btUsage "$usage"
btNumber "$cycles" || btUsage "$usage"
pgrep -x hcsecd > /dev/null 2>&1 && btRefuse "hcsecd is already running; stop it first"

btInit || btRefuse "no work directory"
btStackSave
hcsecdPid=
pingPid=
btOnExit 'btStopBg pingPid'
btOnExit 'btStopBg hcsecdPid'

# pingCount file: replies of l2ping with result=0 in its output.
pingCount() {
	grep -c 'bytes from .*result=0\([^x0-9a-fA-F]\|$\)' "$1"
}

# readAddr: 0 if read_bd_addr answers.
readAddr() {
	btHciRead read_bd_addr && printf '%s\n' "$hciOut" | grep -Eq 'BD_ADDR: *([0-9A-Fa-f]{2}:){5}[0-9A-Fa-f]{2}'
}

# dropsOf label: ng_h4 counters into keys (none for an empty label); sets
# dIn and dOut (empty if there was no reply); status 1 without a reply.
dropsOf() {
	dIn=
	dOut=
	btStat || return 1
	dIn=$(btStatField dropsIn)
	dOut=$(btStatField dropsOut)
	if [ -n "$1" ]; then
		btKey "${1}DropsIn" "$dIn"
		btKey "${1}DropsOut" "$dOut"
	fi
	return 0
}

btStackIsUp && btStackStop
btStackStart
if btStackIsUp; then up=1; else up=0; fi
btCheck start "$up" 1 "service $btService onestart did not leave it running"
if dropsOf before; then st=1; else st=0; fi
btCheck countersBefore "$st" 1 "get_stat failed or gave no Args line"

# Pairing: hcsecd answers the PIN request of the peer from the scratch file.
conf=$btWork/hcsecd.conf
cat > "$conf" << EOF
device {
	bdaddr	$peer;
	name	"rpibt-test";
	key	nokey;
	pin	"$pin";
}
EOF
hcsecd -d -f "$conf" > "$btWork/hcsecd.out" 2>&1 &
hcsecdPid=$!
btHciRead write_authentication_enable 1 > /dev/null 2>&1
l2ping -a "$peer" -c 1 $pingFlags > "$btWork/pair.out" 2>&1
paired=0
if [ "$(pingCount "$btWork/pair.out")" -ge 1 ] && kill -0 "$hcsecdPid" 2> /dev/null; then
	paired=1
fi
btCheck pairing "$paired" 1 "no reply after authentication was enabled, or hcsecd stopped"

l2ping -a "$peer" -c "$count" $pingFlags > "$btWork/ping.out" 2>&1
replies=$(pingCount "$btWork/ping.out")
btCheck l2ping "$replies" "$count" "lost packets"
btKey l2pingRttMs "$(sed -n 's/.* time=\([0-9.]*\) ms.*/\1/p' "$btWork/ping.out" |
    awk '{ s += $1; n++ } END { if (n) printf "%.1f", s / n; else print "-" }')"

records=0
if sdpcontrol -a "$peer" browse > "$btWork/sdp.out" 2>&1; then
	records=$(grep -ci 'record handle' "$btWork/sdp.out")
fi
btKey sdpRecords "$records"
if [ "$records" -ge 1 ]; then sdp=1; else sdp=0; fi
btCheck sdp "$sdp" 1 "sdpcontrol browse failed or listed no record"

if dropsOf after; then st=1; else st=0; fi
btCheck countersAfter "$st" 1 "get_stat failed or gave no Args line"
btCheck dropsIn "$((${dIn:-1} == 0))" 1 "dropsIn after the l2ping run: ${dIn:-?}"
btCheck dropsOut "$((${dOut:-1} == 0))" 1 "dropsOut after the l2ping run: ${dOut:-?}"

# Stop and start under traffic: the counters belong to the node, so they are
# read just before each stop.
okCycles=0
sumIn=0
sumOut=0
n=1
while [ "$n" -le "$cycles" ]; do
	l2ping -a "$peer" -c 100000 $pingFlags > /dev/null 2>&1 &
	pingPid=$!
	sleep 2
	if dropsOf ''; then
		sumIn=$((sumIn + dIn))
		sumOut=$((sumOut + dOut))
	fi
	btStackStop
	btStopBg pingPid
	btStackStart
	if readAddr; then okCycles=$((okCycles + 1)); fi
	n=$((n + 1))
done
btCheck cycleUnderTraffic "$okCycles" "$cycles" "read_bd_addr failed after onestart"
btKey cycleDropsInSum "$sumIn"
btKey cycleDropsOutSum "$sumOut"
btSummary
