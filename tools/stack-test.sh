#!/bin/sh
# SPDX-License-Identifier: BSD-2-Clause
#
# Copyright (c) 2026 The freebsd-rpi-bt authors
#
# On-board test of the real radio behind ng_h4, run as root:
#   stack-test.sh [-n cycles] [-r reads] [-N node] [-I] [-A]
# `service rpibt onestart`, `hccontrol read_bd_addr` reads times, the
# ng_h4 counters (get_stat), then cycles times onestop and onestart, each
# followed by one read_bd_addr and a check that the node is gone after the
# stop.  -I adds one `hccontrol inquiry` (a second Bluetooth device in range).
# The stack is left running or stopped as it was found (trap on exit, INT,
# TERM, HUP).  Never edits config.txt or any boot file.  Addresses are
# masked in the output unless -A.
#
# Environment: RPIBT_SERVICE rpibt, RPIBT_NODE ubt8 (-N overrides).
# Output and keys: docs/testing.md, "On-board test scripts".

set -u
here=$(cd "$(dirname "$0")" && pwd)
if [ ! -r "$here/bt-test-lib.sh" ]; then
	echo "stack-test: bt-test-lib.sh not found next to the script" >&2
	exit 2
fi
. "$here/bt-test-lib.sh"
btName=stack-test

cycles=10
reads=10
inquiry=0
usage="stack-test.sh [-n cycles] [-r reads] [-N node] [-I] [-A]"

while getopts n:r:N:IA opt; do
	case $opt in
	n) cycles=$OPTARG ;;
	r) reads=$OPTARG ;;
	N) btNode=$OPTARG ;;
	I) inquiry=1 ;;
	A) btUnmask=1 ;;
	*) btUsage "$usage" ;;
	esac
done
shift $((OPTIND - 1))
[ $# -eq 0 ] || btUsage "$usage"
btNumber "$cycles" || btUsage "$usage"
btNumber "$reads" || btUsage "$usage"

btInit || btRefuse "no work directory"
btStackSave

# readAddr: one read_bd_addr; prints the address, status 1 if it did not answer.
readAddr() {
	btHciRead read_bd_addr || return 1
	printf '%s\n' "$hciOut" | sed -n 's/^BD_ADDR: *\([0-9A-Fa-f:]*\).*/\1/p' | head -n 1
}

# statLine label: get_stat into the summary keys (Rx, Tx, DropsIn, DropsOut,
# Errors) with the label as prefix; status 1 if ngctl failed.
statLine() {
	if ! btStat; then
		btKey "${1}Stat" failed
		return 1
	fi
	btKey "${1}Rx" "$(btStatField pcktsRecv)"
	btKey "${1}Tx" "$(btStatField pcktsSent)"
	btKey "${1}DropsIn" "$(btStatField dropsIn)"
	btKey "${1}DropsOut" "$(btStatField dropsOut)"
	errs=0
	for f in badIndicator oversize skipped idleResets errorsOut; do
		v=$(btStatField $f)
		errs=$((errs + ${v:-0}))
	done
	btKey "${1}Errors" "$errs"
}

btStackIsUp && btStackStop
btStackStart
if btStackIsUp; then up=1; else up=0; fi
btCheck start "$up" 1 "service $btService onestart did not leave it running"

okReads=0
same=0
first=
n=1
while [ "$n" -le "$reads" ]; do
	if addr=$(readAddr) && [ -n "$addr" ]; then
		okReads=$((okReads + 1))
		[ -n "$first" ] || first=$addr
		[ "$addr" != "$first" ] || same=$((same + 1))
	fi
	n=$((n + 1))
done
btCheck readBdAddr "$okReads" "$reads" "no answer or an HCI error"
btCheck addressStable "$same" "$reads" "the address changed between reads"
btKey address "${first:--}"

if statLine before; then st=1; else st=0; fi
btCheck counters "$st" 1 "ngctl msg ${btNode}: get_stat failed"

okCycles=0
clean=0
n=1
while [ "$n" -le "$cycles" ]; do
	btStackStop
	if ngctl info "${btNode}:" > /dev/null 2>&1; then :; else clean=$((clean + 1)); fi
	btStackStart
	if addr=$(readAddr) && [ -n "$addr" ]; then okCycles=$((okCycles + 1)); fi
	n=$((n + 1))
done
btCheck stopClean "$clean" "$cycles" "the node was still there after onestop"
btCheck cycle "$okCycles" "$cycles" "read_bd_addr failed after onestart"

if statLine after; then st=1; else st=0; fi
btCheck countersAfter "$st" 1 "ngctl msg ${btNode}: get_stat failed"

if [ "$inquiry" = 1 ]; then
	if btHciRead inquiry; then found=1; else found=0; fi
	btKey inquiryResponses "$(printf '%s\n' "$hciOut" | grep -c 'BD_ADDR')"
	btCheck inquiry "$found" 1 "hccontrol inquiry failed"
fi
btSummary
