#!/bin/sh
# SPDX-License-Identifier: BSD-2-Clause
#
# Copyright (c) 2026 The freebsd-rpi-bt authors
#
# On-board Low Energy test, run as root; the steps of docs/low-energy.md
# "Test plan for a working radio" that base FreeBSD 15.1 can do:
#   le-test.sh [-a leAddr] [-t public|random] [-s scanSeconds] [-N node] [-A]
# Controller reads, le_enable, a passive scan (le_set_scan_param and
# le_set_scan_enable, then read_neighbor_cache; hccontrol le_scan and
# le_connect never return on arm64), advertising on and off, and with -a a
# connection to a Low Energy device.  The connection is rpibtatt(8): the
# stack makes its own link for the L2CAP socket on the ATT channel, the
# program does the Exchange MTU and reads the Device Name (check attExchange,
# keys attMtu and attName).  Without -a the step is skipped (key
# skipped=connect); with -a and no rpibtatt on PATH, key skipped=att.  Every
# external command runs under timeout(1), so the script cannot hang.  The
# stack is left running or stopped as it was found; scanning and advertising
# are switched off at exit, INT, TERM, HUP.  Never edits config.txt or any
# boot file.  Addresses are masked in the output unless -A.
#
# Environment: RPIBT_SERVICE rpibt, RPIBT_NODE ubt8 (-N overrides).
# Output and keys: docs/testing.md, "On-board test scripts".

set -u
here=$(cd "$(dirname "$0")" && pwd)
if [ ! -r "$here/bt-test-lib.sh" ]; then
	echo "le-test: bt-test-lib.sh not found next to the script" >&2
	exit 2
fi
. "$here/bt-test-lib.sh"
btName=le-test

leAddr=
addrType=public
scanSeconds=10
cmdLimit=15	# s: one hccontrol or service call
attLimit=60	# s: rpibtatt (its own ATT wait is 30 s)
usage="le-test.sh [-a leAddr] [-t public|random] [-s scanSeconds] [-N node] [-A]"

while getopts a:t:s:N:A opt; do
	case $opt in
	a) leAddr=$OPTARG ;;
	t) addrType=$OPTARG ;;
	s) scanSeconds=$OPTARG ;;
	N) btNode=$OPTARG ;;
	A) btUnmask=1 ;;
	*) btUsage "$usage" ;;
	esac
done
shift $((OPTIND - 1))
[ $# -eq 0 ] || btUsage "$usage"
case $addrType in public | random) ;; *) btUsage "$usage" ;; esac
btNumber "$scanSeconds" || btUsage "$usage"

# Every external command goes through timeout(1); these replace the library's
# own calls of the same names (btHciRead, btStackSave and the rest use them).
btHci() { timeout "$cmdLimit" hccontrol -n "${btNode}hci" "$@"; }
btStackIsUp() { timeout "$cmdLimit" service "$btService" onestatus > /dev/null 2>&1; }
btStackStart() { timeout "$cmdLimit" service "$btService" onestart > /dev/null 2>&1; }
btStackStop() { timeout "$cmdLimit" service "$btService" onestop > /dev/null 2>&1; }

btInit || btRefuse "no work directory"
btStackSave
btOnExit 'btHci le_set_scan_enable disable'
btOnExit 'btHci le_set_advertising_enable disable'

# leStep label expected command...: run an hccontrol command; one result line.
# Passes when the command succeeds, reports no error line and, if expected
# is not empty, its output contains that text (fixed string).
leStep() {
	label=$1
	expect=$2
	shift 2
	good=1
	why=
	if ! btHciRead "$@"; then
		good=0
		why="hccontrol $1 failed: $(printf '%s\n' "$hciOut" | head -n 1)"
	elif [ -n "$expect" ] && ! printf '%s\n' "$hciOut" | grep -qF -- "$expect"; then
		good=0
		why="output of $1 lacks: $expect"
	fi
	btCheck "$label" "$good" 1 "$why"
	[ "$good" = 1 ]
}

btStackIsUp || btStackStart
if btStackIsUp; then up=1; else up=0; fi
btCheck stackUp "$up" 1 "service $btService onestart did not leave it running"

leStep reset '' reset
leStep readBdAddr BD_ADDR read_bd_addr
leStep readBufferSize 'Max. ACL packet size' read_buffer_size
leStep leReadBufferSize 'ACL data packet length' le_read_buffer_size
leStep readLeHostSupport 'LE Host support' read_le_host_support
if printf '%s\n' "$hciOut" | grep -q 'LE Host support: *0x00'; then
	leStep writeLeHostSupport '' write_le_host_support 1 0
fi
leStep leReadFeatures 'LE Features' le_read_local_supported_features
leStep leEnable 'LE enabled' le_enable enable
# Passive scan, 100 ms interval and 50 ms window as measured on the Pi 4;
# the advertisers come from the neighbour cache.  A failed enable leaves the
# disable to the exit handler (nothing is scanning).
leStep scanParam '' le_set_scan_param passive 100 50 public all
if [ "$good" = 1 ] && leStep scanEnable 'LE Scan: Enabled' le_set_scan_enable enable; then
	timeout "$((scanSeconds + 5))" sleep "$scanSeconds"
	leStep scanDisable 'LE Scan: Disabled' le_set_scan_enable disable
	if leStep readNeighborCache '' read_neighbor_cache; then
		reports=$(printf '%s\n' "$hciOut" | grep -cE '([0-9a-fA-F]{2}:){5}[0-9a-fA-F]{2}')
		btKey scanReports "$reports"
		if [ "$reports" -ge 1 ]; then seen=1; else seen=0; fi
		btCheck leScanSeen "$seen" 1 "no Low Energy device answered the scan"
	fi
fi
leStep advertisingParam '' le_set_advertising_param
leStep advertisingData '' le_set_advertising_data -n rpibt -f 06
leStep advertisingEnable 'LE Advertising enabled' le_set_advertising_enable enable
leStep advertisingDisable 'LE Advertising disabled' le_set_advertising_enable disable

# attStep: rpibtatt -q -n to the peer; one check, the MTU in use and
# whether the name was read (ok or error) as keys.
attStep() {
	attOut=$(timeout "$attLimit" rpibtatt -q -n -a "$leAddr" -t "$addrType" 2>&1)
	attRc=$?
	if [ "$attRc" = 0 ]; then good=1; else good=0; fi
	btCheck attExchange "$good" 1 \
	    "rpibtatt exit $attRc: $(printf '%s\n' "$attOut" | grep -v '=' | head -n 1)"
	btKey attMtu "$(btKv attMtu "$attOut")"
	btKey attName "$(btKv name "$attOut")"
}

if [ -z "$leAddr" ]; then
	btKey skipped connect
elif command -v rpibtatt > /dev/null 2>&1; then
	attStep
else
	btKey skipped att
fi
btSummary
