#!/bin/sh
# SPDX-License-Identifier: BSD-2-Clause
#
# Copyright (c) 2026 The freebsd-rpi-bt authors
#
# On-board test of the Bluetooth radio, run as root on the Pi:
#   radio-test.sh [-n cycles] [-s stage] [-l logfile] [-k]
# Stages, each with the ones before it: power (power cycle, read the line
# back), probe (rpibtprobe), patch (rpibtfw), attach (ng_h4, rpibtattach,
# node, counters), stack (service bluetooth onestart, hccontrol, counters).
# Default stage stack, 1 cycle, log /root/radio-test.log.  Every cycle undoes
# what it did in reverse and checks that nothing is left; -k keeps ng_h4
# loaded.  Every step is logged and flushed before it runs, so the log names
# the last step if the board stops.  Exit 0 only if every cycle is ok; 2 on
# a refusal (before anything is touched).
#
# Environment, defaults as in rc.d/rpibt: RPIBT_TTY /dev/cuau0, RPIBT_SPEED
# 115200, RPIBT_GPIO_DEVICE /dev/gpioc0, RPIBT_POWER_PIN 42 (empty: no power
# control), RPIBT_POWER_FLAGS, RPIBT_RTS_PIN, RPIBT_RTS_GPIO_DEVICE
# /dev/gpioc0, RPIBT_FIRMWARE_DIR, RPIBT_FIRMWARE_FILE, RPIBT_BDADDR,
# RPIBT_NODE ubt8, RPIBT_BINDIR (this directory if rpibtprobe is in it, else /usr/local/sbin), RPIBT_MODULE
# (../driver/ng_h4.ko; "ng_h4" from /boot/modules if the file is absent),
# RPIBT_PIDFILE /var/run/rpibt.pid, RPIBT_ALLOW_CONSOLE=1 to use the
# console's UART.  Never edits config.txt or any boot file.
# The serial number for the address rule is found by rpibtfw (-S auto).
# rpibtprobe and rpibtfw run with -q; their key=value lines are read.
# The helpers shared with fw-test.sh and the other on-board scripts are in
# bt-test-lib.sh (install both libraries beside the script).
# Parsed output formats: docs/testing.md, "On-board test script".

set -u
here=$(cd "$(dirname "$0")" && pwd)
for lib in bt-test-lib.sh radio-test-lib.sh; do
	if [ ! -r "$here/$lib" ]; then
		echo "radio-test: $lib not found next to the script" >&2
		exit 2
	fi
	. "$here/$lib"
done

tty=${RPIBT_TTY:-/dev/cuau0}
speed=${RPIBT_SPEED:-115200}
gpioDev=${RPIBT_GPIO_DEVICE:-/dev/gpioc0}
powerPin=${RPIBT_POWER_PIN-42}
powerFlags=${RPIBT_POWER_FLAGS:-}
rtsPin=${RPIBT_RTS_PIN:-}
rtsDev=${RPIBT_RTS_GPIO_DEVICE:-/dev/gpioc0}
fwDir=${RPIBT_FIRMWARE_DIR:-/usr/local/share/rpibt/firmware}
fwFile=${RPIBT_FIRMWARE_FILE:-}
bdaddr=${RPIBT_BDADDR:-}
node=${RPIBT_NODE:-ubt8}
bindir=${RPIBT_BINDIR:-}
if [ -z "$bindir" ]; then
	bindir=$here
	[ -x "$here/rpibtprobe" ] || bindir=/usr/local/sbin
fi
module=${RPIBT_MODULE:-$here/../driver/ng_h4.ko}
pidFile=${RPIBT_PIDFILE:-/var/run/rpibt.pid}
cycles=1
stageName=stack
log=/root/radio-test.log
keep=0

usage() {
	echo "usage: radio-test.sh [-n cycles] [-s power|probe|patch|attach|stack] [-l logfile] [-k]" >&2
	exit 2
}
while getopts n:s:l:k opt; do
	case $opt in
	n) cycles=$OPTARG ;; s) stageName=$OPTARG ;; l) log=$OPTARG ;;
	k) keep=1 ;; *) usage ;;
	esac
done
case $cycles in ''|*[!0-9]*|0) usage ;; esac
stageWant=$(stageNumber "$stageName")
[ "$stageWant" -ne 0 ] || usage

# Refusals, before anything is touched.
if btOnConsole "$tty" && [ "${RPIBT_ALLOW_CONSOLE:-0}" != 1 ]; then
	echo "radio-test: $tty is the system console (kern.console); HCI bytes would mix with kernel messages. RPIBT_ALLOW_CONSOLE=1 overrides." >&2
	exit 2
fi
if attachAlive; then
	echo "radio-test: rpibt is running from rc.d (pid file $pidFile); service rpibt stop first." >&2
	exit 2
fi

powerArgs=
[ -z "$powerPin" ] || powerArgs="-f $gpioDev -p $powerPin $powerFlags"
[ -z "$rtsPin" ] || powerArgs="$powerArgs -R $rtsDev -r $rtsPin"
moduleArg=ng_h4
[ ! -r "$module" ] || moduleArg=$module
work=$(mktemp -d) || exit 2
trap 'rm -rf "$work"' EXIT

# fwArgs: the rpibtfw arguments, as rc.d/rpibt builds them.
fwArgs() {
	fwArgList="-d $tty -s $speed"
	if [ -n "$fwFile" ]; then fwArgList="$fwArgList -f $fwFile"
	else fwArgList="$fwArgList -D $fwDir"; fi
	if [ -n "$bdaddr" ]; then
		fwArgList="$fwArgList -a $bdaddr"
	else
		# The board serial number: rpibtfw looks it up itself.
		fwArgList="$fwArgList -S auto"
	fi
	# -q: key=value lines, read by btKv.
	fwArgList="$fwArgList -q"
}

stagePower() {
	didPower=1
	power cycle || return 1
	[ -n "$powerPin" ] || return 0
	power status || return 1
	[ "$stepOut" = 1 ] && return 0
	failedStep=power-line
	logLine "power line reads '$stepOut', expected 1"
	return 1
}

stageProbe() {
	step probe "$bindir/rpibtprobe" -d "$tty" -s "$speed" -q || return 1
	v=$(btKv lmpSubversion "$stepOut")
	[ -z "$v" ] || vBefore=$v
	v=$(btKv address "$stepOut")
	[ -z "$v" ] || addr=$v
}

stagePatch() {
	fwArgs
	step patch "$bindir/rpibtfw" $fwArgList || return 1
	v=$(btKv lmpSubversionBefore "$stepOut")
	[ -z "$v" ] || vBefore=$v
	v=$(btKv lmpSubversionAfter "$stepOut")
	[ -z "$v" ] || vAfter=$v
	v=$(btKv address "$stepOut")
	[ -z "$v" ] || addr=$v
	v=$(btKv timeMs "$stepOut")
	[ -z "$v" ] || timeMs=$v
}

stageAttach() {
	step module-load ensureModule || return 1
	didLoad=1
	didAttach=1
	step attach "$bindir/rpibtattach" -d "$tty" -s "$speed" -n "$node" \
	    -p "$pidFile" || return 1
	step node-present ngctl info "${node}:" || return 1
	readCounters
}

stageStack() {
	didStack=1
	step stack-start service bluetooth onestart "$node" || return 1
	step read-bd-addr hccontrol -n "${node}hci" read_bd_addr || return 1
	v=$(pick 's/.*\([0-9a-fA-F][0-9a-fA-F]\(:[0-9a-fA-F][0-9a-fA-F]\)\{5\}\).*/\1/p')
	[ -z "$v" ] || addr=$v
	step read-version hccontrol -n "${node}hci" read_local_version_information || return 1
	readCounters
}

# undoCycle: reverse of what the cycle did, ending with the radio off.
undoCycle() {
	[ "$didStack" = 0 ] || step stack-stop service bluetooth onestop "$node"
	[ "$didAttach" = 0 ] || step attach-stop attachStop
	[ "$didPower" = 0 ] || power off
	[ "$didLoad" = 0 ] || [ "$keep" = 1 ] || step module-unload kldunload ng_h4
	didStack=0 didAttach=0 didPower=0 didLoad=0
}

# summary N: the one line of the cycle; sets cycleOk.  The first cycle that
# passed gives the reference; a later passing cycle that differs in version
# or address fails as "mismatch".
summary() {
	addr=$(printf '%s' "$addr" | tr 'A-F' 'a-f')
	if [ -z "$failedStep" ]; then
		if [ -z "$refVer" ]; then
			refVer="$vBefore/$vAfter" refAddr=$addr
		elif [ "$refVer" != "$vBefore/$vAfter" ] || [ "$refAddr" != "$addr" ]; then
			failedStep=mismatch mismatch=" MISMATCH"
		fi
	fi
	result=ok
	[ -z "$failedStep" ] || result=FAILED:$failedStep
	[ "$result" != ok ] || cycleOk=1
	say "cycle $1: stage=$reached result=$result version=$vBefore/$vAfter addr=$addr time_ms=$timeMs rx=$rx tx=$tx errors=$errs$mismatch"
}

# runCycle N: stages up to the wanted one, undo, clean check, summary.
runCycle() {
	failedStep= reached=none mismatch= cycleOk=0 cycleNo=$1
	vBefore=- vAfter=- addr=- timeMs=- rx=- tx=- errs=-
	didPower=0 didAttach=0 didStack=0 didLoad=0
	logLine "cycle $1 start"
	for st in power probe patch attach stack; do
		[ "$(stageNumber "$st")" -le "$stageWant" ] || break
		case $st in
		power) stagePower ;; probe) stageProbe ;; patch) stagePatch ;;
		attach) stageAttach ;; *) stageStack ;;
		esac || break
		reached=$st
	done
	undoCycle
	step clean-check cleanCheck
	summary "$1"
}

onSignal() {
	trap '' INT TERM HUP
	failedStep=interrupted
	didPower=1
	undoCycle
	summary "$cycleNo"
	say "radio-test: $okCount of $cycles cycles ok"
	exit 1
}

say "radio-test: tty=$tty speed=$speed gpio=$gpioDev power_pin=${powerPin:-none} power_flags='$powerFlags' rts_pin=${rtsPin:-none} rts_gpio=$rtsDev firmware=${fwFile:-$fwDir} bdaddr=${bdaddr:-board} node=$node bindir=$bindir stage=$stageName cycles=$cycles keep=$keep kernel=$(uname -r) module=$moduleArg"
echo "radio-test: log $log"
okCount=0 refVer= refAddr= cycleNo=0 cycleOk=0
trap onSignal INT TERM HUP
n=1
while [ "$n" -le "$cycles" ]; do
	runCycle "$n"
	okCount=$((okCount + cycleOk))
	n=$((n + 1))
done
say "radio-test: $okCount of $cycles cycles ok"
[ "$okCount" -eq "$cycles" ]
