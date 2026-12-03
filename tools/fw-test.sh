#!/bin/sh
# SPDX-License-Identifier: BSD-2-Clause
#
# Copyright (c) 2026 The freebsd-rpi-bt authors
#
# On-board test of the patch load into the real radio, run as root:
#   fw-test.sh [-n cycles] [-d tty] [-s speed] [-f file | -D dir] [-a addr] [-A]
# Each cycle: power the radio, rpibtprobe -q (version, patch file the
# subversion selects, address), rpibtfw -q (version before and after, records,
# address, time), power off.  Reads only the key=value output of the programs.
# The tty is not the system console (refused otherwise) and rpibt is not
# running (refused otherwise).  The radio is powered off at exit and on
# INT, TERM, HUP.  Never edits config.txt or any boot file.  Addresses are
# masked in the output unless -A.
#
# Environment, as in radio-test.sh and rc.d/rpibt: RPIBT_TTY /dev/cuau0,
# RPIBT_SPEED 115200, RPIBT_GPIO_DEVICE /dev/gpioc0, RPIBT_POWER_PIN 42
# (empty: no power control), RPIBT_POWER_FLAGS, RPIBT_BINDIR (this directory
# if rpibtprobe is in it, else /usr/local/sbin), RPIBT_FIRMWARE_DIR,
# RPIBT_FIRMWARE_FILE, RPIBT_BDADDR, RPIBT_SERVICE rpibt.
# Output and keys: docs/testing.md, "On-board test scripts".

set -u
here=$(cd "$(dirname "$0")" && pwd)
if [ ! -r "$here/bt-test-lib.sh" ]; then
	echo "fw-test: bt-test-lib.sh not found next to the script" >&2
	exit 2
fi
. "$here/bt-test-lib.sh"
btName=fw-test

tty=${RPIBT_TTY:-/dev/cuau0}
speed=${RPIBT_SPEED:-115200}
gpioDev=${RPIBT_GPIO_DEVICE:-/dev/gpioc0}
powerPin=${RPIBT_POWER_PIN-42}
powerFlags=${RPIBT_POWER_FLAGS:-}
fwDir=${RPIBT_FIRMWARE_DIR:-/usr/local/share/rpibt/firmware}
fwFile=${RPIBT_FIRMWARE_FILE:-}
bdaddr=${RPIBT_BDADDR:-}
bindir=${RPIBT_BINDIR:-}
if [ -z "$bindir" ]; then
	bindir=$here
	[ -x "$here/rpibtprobe" ] || bindir=/usr/local/sbin
fi
cycles=1
usage="fw-test.sh [-n cycles] [-d tty] [-s speed] [-f file | -D dir] [-a addr] [-A]"

while getopts n:d:s:f:D:a:A opt; do
	case $opt in
	n) cycles=$OPTARG ;;
	d) tty=$OPTARG ;;
	s) speed=$OPTARG ;;
	f) fwFile=$OPTARG ;;
	D) fwDir=$OPTARG ;;
	a) bdaddr=$OPTARG ;;
	A) btUnmask=1 ;;
	*) btUsage "$usage" ;;
	esac
done
shift $((OPTIND - 1))
[ $# -eq 0 ] || btUsage "$usage"
btNumber "$cycles" || btUsage "$usage"
btNumber "$speed" || btUsage "$usage"

# onConsole: 0 if kern.console names the tty (cuau0 is ttyu0) as a console in use.
onConsole() {
	base=${tty##*/}
	case $base in cua?*) base=tty${base#cua} ;; esac
	consoles=$(sysctl -n kern.console 2> /dev/null) || return 1
	consoles=${consoles%%/*}
	case ",$consoles," in *",$base,"*) return 0 ;; esac
	return 1
}

# power action: the power line through rpibtpower; no-op without a pin.
power() {
	[ -n "$powerPin" ] || return 0
	# shellcheck disable=SC2086
	"$bindir/rpibtpower" -f "$gpioDev" -p "$powerPin" $powerFlags "$1"
}

# fwArgs: the patch file or directory, the address, as arguments of rpibtfw.
fwArgs() {
	if [ -n "$fwFile" ]; then printf '%s\n' -f "$fwFile"; else printf '%s\n' -D "$fwDir"; fi
	[ -z "$bdaddr" ] || printf '%s\n' -a "$bdaddr"
}

onConsole && [ "${RPIBT_ALLOW_CONSOLE:-0}" != 1 ] && btRefuse "$tty is the system console; HCI bytes would mix with kernel messages"
btStackIsUp && btRefuse "$btService is running; stop it first"
btInit || btRefuse "no work directory"
btOnExit power\ off

probeOk=0
patchOk=0
same=0
firstLine=
total=0
sum=0
min=
max=
n=1
while [ "$n" -le "$cycles" ]; do
	power cycle > /dev/null 2>&1
	probe=$("$bindir/rpibtprobe" -q -d "$tty" -s "$speed" 2> /dev/null)
	[ "$(btKv reset "$probe")" != ok ] || probeOk=$((probeOk + 1))
	# The arguments are one per line; values have no blanks.
	set -- $(fwArgs)
	fw=$("$bindir/rpibtfw" -q -d "$tty" -s "$speed" -S auto "$@" 2> /dev/null)
	power off > /dev/null 2>&1
	line="result=$(btKv result "$fw") before=$(btKv lmpSubversionBefore "$fw")"
	line="$line after=$(btKv lmpSubversionAfter "$fw") patch=$(btKv patch "$probe")"
	line="$line addr=$(btKv address "$fw") records=$(btKv recordsSent "$fw")"
	ms=$(btKv timeMs "$fw")
	if [ "$(btKv result "$fw")" = ok ]; then
		patchOk=$((patchOk + 1))
		if btNumber "$ms"; then
			total=$((total + 1))
			sum=$((sum + ms))
			[ -n "$min" ] && [ "$min" -le "$ms" ] || min=$ms
			[ -n "$max" ] && [ "$max" -ge "$ms" ] || max=$ms
		fi
	fi
	[ -n "$firstLine" ] || firstLine=$line
	[ "$line" != "$firstLine" ] || same=$((same + 1))
	btShow "cycle $n: $line timeMs=${ms:--}"
	n=$((n + 1))
done

btCheck probe "$probeOk" "$cycles"
btCheck patch "$patchOk" "$cycles" "rpibtfw -q printed no result=ok"
btCheck consistent "$same" "$cycles" "version, patch file, address or records differ between cycles"
btKey lmpSubversionBefore "$(printf '%s\n' "$firstLine" | sed -n 's/.* before=\([^ ]*\).*/\1/p')"
btKey lmpSubversionAfter "$(printf '%s\n' "$firstLine" | sed -n 's/.* after=\([^ ]*\).*/\1/p')"
btKey patch "$(printf '%s\n' "$firstLine" | sed -n 's/.* patch=\([^ ]*\).*/\1/p')"
btKey address "$(printf '%s\n' "$firstLine" | sed -n 's/.* addr=\([^ ]*\).*/\1/p')"
if [ "$total" -gt 0 ]; then
	btKey timeMsMin "$min"
	btKey timeMsMax "$max"
	btKey timeMsAvg "$((sum / total))"
fi
btSummary
