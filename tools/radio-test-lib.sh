# SPDX-License-Identifier: BSD-2-Clause
#
# Copyright (c) 2026 The freebsd-rpi-bt authors
#
# Helpers of radio-test.sh; sourced, never run.  Globals set by the script:
# log, work, bindir, tty, speed, node, pidFile, powerArgs, keep, stageWant.
# Argument strings (powerArgs) are split on blanks: values have none.

stepNo=0
stepRc=0
stepOut=
failedStep=

# logLine text...: append one time-stamped line to the log (not flushed).
logLine() {
	printf '%s %s\n' "$(date '+%H:%M:%S')" "$*" >> "$log"
}

# logFlush: push the log to disk, so it names the last step if the board stops.
logFlush() {
	sync
}

# say text...: to the terminal and the log, flushed.
say() {
	echo "$*"
	logLine "$*"
	logFlush
}

# step name command [args]: log the step, flush, run it, log rc and output,
# flush.  The first failed step of the cycle is kept in failedStep.
step() {
	stepName=$1
	shift
	stepNo=$((stepNo + 1))
	logLine "step $stepNo $stepName: $*"
	logFlush
	"$@" > "$work/out" 2>&1
	stepRc=$?
	stepOut=$(cat "$work/out")
	logLine "result $stepNo $stepName: rc=$stepRc"
	sed 's/^/    | /' "$work/out" >> "$log"
	logFlush
	if [ "$stepRc" -ne 0 ] && [ -z "$failedStep" ]; then
		failedStep=$stepName
	fi
	return "$stepRc"
}

# pick sedScript: the first line the script prints from the last step output.
pick() {
	printf '%s\n' "$stepOut" | sed -n "$1" | head -n 1
}

# pickKey key: the value of the first "key=value" line of the last step
# output (the -q output of rpibtprobe and rpibtfw); empty if there is none.
pickKey() {
	printf '%s\n' "$stepOut" | sed -n "s/^$1=//p" | head -n 1
}

# stageNumber name: 1..5 for power probe patch attach stack, 0 otherwise.
stageNumber() {
	case $1 in
	power) echo 1 ;; probe) echo 2 ;; patch) echo 3 ;;
	attach) echo 4 ;; stack) echo 5 ;; *) echo 0 ;;
	esac
}

# onConsole tty: 0 if tty (/dev/cuau0) is a console named by kern.console
# (ttyu0,ttyv0); the part after "/" lists consoles not in use.
onConsole() {
	base=${1##*/}
	case $base in cua?*) base=tty${base#cua} ;; esac
	consoles=$(sysctl -n kern.console 2>/dev/null) || return 1
	consoles=${consoles%%/*}
	case ",$consoles," in *",$base,"*) return 0 ;; esac
	return 1
}

# attachAlive: 0 if the pid file names a live process.
attachAlive() {
	pid=$(cat "$pidFile" 2>/dev/null) || return 1
	[ -n "$pid" ] && kill -0 "$pid" 2>/dev/null
}

# power action: rpibtpower on|off|cycle|status as a step; none without a pin.
power() {
	if [ -z "$powerPin" ]; then
		logLine "no power pin: power $1 skipped"
		return 0
	fi
	step "power-$1" "$bindir/rpibtpower" $powerArgs "$1"
}

# ensureModule: load ng_h4 unless it is loaded.
ensureModule() {
	kldstat -q -m ng_h4 && return 0
	kldload "$moduleArg"
}

# attachStop: SIGTERM to rpibtattach (pid file), wait up to 10 s for it.
attachStop() {
	pid=$(cat "$pidFile" 2>/dev/null) || pid=
	if [ -z "$pid" ]; then
		echo "no pid file"
		return 0
	fi
	kill -TERM "$pid" 2>/dev/null
	waited=0
	while kill -0 "$pid" 2>/dev/null; do
		waited=$((waited + 1))
		if [ "$waited" -gt 10 ]; then
			echo "pid $pid alive after 10 s"
			return 1
		fi
		sleep 1
	done
}

# statField name: the number after "name=" in the ngctl get_stat output.
statField() {
	printf '%s\n' "$stepOut" | tr -s ' \t{}' '\n' |
	    sed -n "s/^$1=\([0-9][0-9]*\)\$/\1/p" | head -n 1
}

# readCounters: ngctl get_stat as a step; sets rx, tx, errs (all or none).
readCounters() {
	step counters ngctl msg "${node}:" get_stat || return 1
	newRx=$(statField pcktsRecv)
	newTx=$(statField pcktsSent)
	newErrs=0
	for f in badIndicator oversize skipped idleResets dropsIn dropsOut errorsOut; do
		v=$(statField "$f")
		if [ -z "$v" ] || [ -z "$newRx" ] || [ -z "$newTx" ]; then
			failedStep=${failedStep:-counters-parse}
			logLine "get_stat output lacks $f, pcktsRecv or pcktsSent"
			return 1
		fi
		newErrs=$((newErrs + v))
	done
	rx=$newRx tx=$newTx errs=$newErrs
}

# cleanCheck: nothing of the cycle is left; names what is.
cleanCheck() {
	left=
	if [ "$stageWant" -ge 4 ]; then
		[ ! -e "$pidFile" ] || left="$left pid-file"
		if ngctl list 2>/dev/null | grep -q "Name: $node"; then
			left="$left node"
		fi
		if [ "$keep" != 1 ] && kldstat -q -m ng_h4 2>/dev/null; then
			left="$left module"
		fi
	fi
	[ -z "$left" ] && return 0
	echo "left behind:$left"
	return 1
}
