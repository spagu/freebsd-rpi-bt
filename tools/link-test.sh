#!/bin/sh
# SPDX-License-Identifier: BSD-2-Clause
#
# Copyright (c) 2026 The freebsd-rpi-bt authors
#
# On-board test of the data link to a second Bluetooth device, run as root:
#   link-test.sh -a peer [-c count] [-n cycles] [-N node] [-T seconds] [-P] [-A]
# peer is its BD address.  Order: start the stack, get_stat; pairing (hcsecd
# on a configuration in a scratch directory, authentication enabled, one
# l2ping, and an sdpd when none runs: a peer may drop the bond when its
# service search after pairing gets no answer); l2ping count packets;
# sdpcontrol browse; cycles times onestop and onestart while an l2ping runs;
# ng_h4 counters dropsIn and dropsOut before and after.  -P leaves the
# pairing out: no hcsecd, authentication not enabled, no sdpd, no pairing
# check, and a running hcsecd is not refused.  The stack is left running or
# stopped as it was found; hcsecd, sdpd and l2ping started here are stopped
# at exit, INT, TERM, HUP, also while an l2ping is being waited for.  The
# l2ping of the counted run and the one of the pairing end by a time limit
# (timeout(1)), so a peer that goes away does not hang the script: the check
# fails with the limit named, key l2pingTimedOut=1, the later phases are
# skipped and the status is 1.  -T seconds sets the limit of the counted run
# (default count + 60: l2ping sends one packet a second unless
# RPIBT_L2PING_FLAGS says otherwise); the pairing ping gets the lesser of
# that and 30 s.  The stop/start cycles end their l2ping themselves.  /etc
# is not touched.  Without -P refused when an hcsecd is already
# running.  Addresses are masked in the output unless -A.
#
# Environment: RPIBT_SERVICE rpibt, RPIBT_NODE ubt8 (-N overrides),
# RPIBT_L2PING_FLAGS (extra l2ping flags, e.g. to shorten the gap between
# packets; none by default), RPIBT_L2PING_LIMIT (seconds, as -T; -T wins),
# RPIBT_PIN (pin of the scratch hcsecd entry, 0000).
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
pair=1
limit=${RPIBT_L2PING_LIMIT:-}
pairCap=30	# s: longest wait for the l2ping of the pairing
usage="link-test.sh -a peer [-c count] [-n cycles] [-N node] [-T seconds] [-P] [-A]"

while getopts a:c:n:N:T:PA opt; do
	case $opt in
	a) peer=$OPTARG ;;
	c) count=$OPTARG ;;
	n) cycles=$OPTARG ;;
	N) btNode=$OPTARG ;;
	T) limit=$OPTARG ;;
	P) pair=0 ;;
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
[ -n "$limit" ] || limit=$((count + 60))
btNumber "$limit" || btUsage "$usage"
if [ "$limit" -lt "$pairCap" ]; then pairLimit=$limit; else pairLimit=$pairCap; fi
[ "$pair" = 0 ] || ! pgrep -x hcsecd > /dev/null 2>&1 || btRefuse "hcsecd is already running; stop it first"

btInit || btRefuse "no work directory"
btStackSave
hcsecdPid=
sdpdPid=
pingPid=
btOnExit 'btStopBg pingPid'
btOnExit 'btStopBg hcsecdPid'
btOnExit 'btStopBg sdpdPid'

# authRestore: authentication off again, if this script turned it on.
authSet=0
authRestore() {
	[ "$authSet" != 1 ] || btHci write_authentication_enable 0
}

# pingCount file: replies of l2ping with result=0 in its output.
pingCount() {
	grep -c 'bytes from .*result=0\([^x0-9a-fA-F]\|$\)' "$1"
}

# pingRun seconds out args...: l2ping to the peer with args, output into file
# out, ended by timeout(1) after seconds (pingTimedOut=1 then, status 124).
# It runs in the background and is waited for: sh runs a trap only after a
# foreground command ends, while wait returns at once on INT or TERM, and the
# exit cleanup then kills the timeout, which ends the l2ping, through pingPid.
pingRun() {
	pingSeconds=$1
	pingOut=$2
	shift 2
	pingTimedOut=0
	timeout "$pingSeconds" l2ping -a "$peer" "$@" $pingFlags > "$pingOut" 2>&1 &
	pingPid=$!
	wait "$pingPid"
	[ $? -ne 124 ] || pingTimedOut=1
	pingPid=
}

# pingGiveUp label ok total seconds: the check of a phase whose l2ping hit
# its limit, then the summary and the end of the run (the peer is gone or the
# link is stuck; the phases after it would wait on it as well).
pingGiveUp() {
	btCheck "$1" "$2" "$3" "l2ping did not finish within $4 s; peer gone or link stuck"
	btKey l2pingTimedOut 1
	btSummary
	exit $?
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
# sdpd answers the service search the peer makes after pairing; without an
# answer an Android phone drops the bond (docs/testing.md).
if [ "$pair" = 1 ]; then
	if pgrep -x sdpd > /dev/null 2>&1; then
		btKey sdpServer running
	else
		sdpd -d > "$btWork/sdpd.out" 2>&1 &
		sdpdPid=$!
		btKey sdpServer started
	fi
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
	# Authentication is turned off again at exit, but only when it was read
	# as disabled here; one already enabled is left alone, and so is one
	# that cannot be read (turned on, never turned off by this script).
	authWas=unknown
	if btHciRead read_authentication_enable; then
		if printf '%s\n' "$hciOut" | grep -qi 'disabled'; then authWas=off; else authWas=on; fi
	fi
	if [ "$authWas" = off ]; then
		authSet=1
		btOnExit authRestore
	fi
	[ "$authWas" = on ] || btHciRead write_authentication_enable 1 > /dev/null 2>&1
	pingRun "$pairLimit" "$btWork/pair.out" -c 1
	[ "$pingTimedOut" = 0 ] || pingGiveUp pairing 0 1 "$pairLimit"
	paired=0
	if [ "$(pingCount "$btWork/pair.out")" -ge 1 ] && kill -0 "$hcsecdPid" 2> /dev/null; then
		paired=1
	fi
	btCheck pairing "$paired" 1 "no reply after authentication was enabled, or hcsecd stopped"
fi

pingRun "$limit" "$btWork/ping.out" -c "$count"
replies=$(pingCount "$btWork/ping.out")
[ "$pingTimedOut" = 0 ] || pingGiveUp l2ping "$replies" "$count" "$limit"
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
