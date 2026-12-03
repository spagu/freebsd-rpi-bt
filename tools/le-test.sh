#!/bin/sh
# SPDX-License-Identifier: BSD-2-Clause
#
# Copyright (c) 2026 The freebsd-rpi-bt authors
#
# On-board Low Energy test, run as root; the steps of docs/low-energy.md
# "Test plan for a working radio" that base FreeBSD 15.1 can do:
#   le-test.sh [-a leAddr] [-t public|random] [-s scanCount] [-N node] [-A]
# Controller reads, le_enable, a scan, the neighbour cache, advertising on
# and off, and with -a a connection to a Low Energy device, the connection
# list and the disconnect.  Without -a the connection steps are skipped
# (key skipped=connect).  With -a and rpibtatt(8) on PATH, a last step opens
# the ATT channel over an L2CAP socket (the stack makes its own link), does
# the Exchange MTU and reads the Device Name (check attExchange, keys attMtu
# and attName); without rpibtatt the step is left out.  The stack is
# left running or stopped as it was found; advertising is switched off and
# an open connection is dropped at exit, INT, TERM, HUP.  Never edits config.txt
# or any boot file.  Addresses are masked in the output unless -A.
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
scanCount=10
usage="le-test.sh [-a leAddr] [-t public|random] [-s scanCount] [-N node] [-A]"

while getopts a:t:s:N:A opt; do
	case $opt in
	a) leAddr=$OPTARG ;;
	t) addrType=$OPTARG ;;
	s) scanCount=$OPTARG ;;
	N) btNode=$OPTARG ;;
	A) btUnmask=1 ;;
	*) btUsage "$usage" ;;
	esac
done
shift $((OPTIND - 1))
[ $# -eq 0 ] || btUsage "$usage"
case $addrType in public | random) ;; *) btUsage "$usage" ;; esac
btNumber "$scanCount" || btUsage "$usage"

btInit || btRefuse "no work directory"
btStackSave
handle=
btOnExit '[ -z "$handle" ] || btHciRead disconnect "$handle" 0x13'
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
if leStep leScan 'Scan complete' le_scan -a -v -n "$scanCount"; then
	reports=$(printf '%s\n' "$hciOut" | grep -c 'Scan result')
	btKey scanReports "$reports"
	if [ "$reports" -ge 1 ]; then seen=1; else seen=0; fi
	btCheck leScanSeen "$seen" 1 "no Low Energy device answered the scan"
fi
leStep readNeighborCache '' read_neighbor_cache
leStep advertisingParam '' le_set_advertising_param
leStep advertisingData '' le_set_advertising_data -n rpibt -f 06
leStep advertisingEnable 'LE Advertising enabled' le_set_advertising_enable enable
leStep advertisingDisable 'LE Advertising disabled' le_set_advertising_enable disable

if [ -n "$leAddr" ]; then
	if leStep leConnect 'Handle:' le_connect -a "$leAddr" -t "$addrType" -v; then
		handle=$(printf '%s\n' "$hciOut" | sed -n 's/^ *Handle: *\([0-9]*\).*/\1/p' | head -n 1)
		leStep readConnectionList "${handle:-?}" read_connection_list
		if leStep disconnect '' disconnect "$handle" 0x13; then handle=; fi
	fi
else
	btKey skipped connect
fi

# attStep: rpibtatt -q -n to the peer; one check, the MTU in use and
# whether the name was read (ok or error) as keys.
attStep() {
	attOut=$(rpibtatt -q -n -a "$leAddr" -t "$addrType" 2>&1)
	attRc=$?
	if [ "$attRc" = 0 ]; then good=1; else good=0; fi
	btCheck attExchange "$good" 1 \
	    "rpibtatt exit $attRc: $(printf '%s\n' "$attOut" | grep -v '=' | head -n 1)"
	btKey attMtu "$(btKv attMtu "$attOut")"
	btKey attName "$(btKv name "$attOut")"
}

if [ -n "$leAddr" ] && command -v rpibtatt > /dev/null 2>&1; then
	attStep
fi
btSummary
