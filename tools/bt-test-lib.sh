# SPDX-License-Identifier: BSD-2-Clause
#
# Copyright (c) 2026 The freebsd-rpi-bt authors
#
# Helpers of the on-board test scripts fw-test.sh, stack-test.sh,
# link-test.sh, le-test.sh and coex-test.sh; sourced, never run.  A script
# sets btName, then calls btInit.  Result lines and the key=value summary
# are produced here so that every script prints the same shapes; addresses
# are masked unless the script was given -A (btUnmask=1).

btName=bt-test
btWork=
btChecks=0
btFails=0
btKeys=
btUnmask=0
btCleanups=
btService=${RPIBT_SERVICE:-rpibt}
btNode=${RPIBT_NODE:-ubt8}
btStackWasUp=0

# btInit: a private work directory; cleanups run on exit and on INT, TERM, HUP.
btInit() {
	btWork=$(mktemp -d "${TMPDIR:-/tmp}/bt-test.XXXXXX") || return 1
	trap btCleanup EXIT
	trap 'exit 130' INT TERM HUP
}

# btOnExit command: run command at exit, before the cleanups registered earlier.
btOnExit() {
	btCleanups=$(printf '%s\n%s' "$1" "$btCleanups")
}

# btCleanup: run the registered cleanups once, newest first, then remove the work directory.
btCleanup() {
	btTodo=$btCleanups
	btCleanups=
	trap - EXIT
	while IFS= read -r btCmd; do
		[ -z "$btCmd" ] || eval "$btCmd" > /dev/null 2>&1
	done << EOF
$btTodo
EOF
	[ -z "$btWork" ] || rm -rf "$btWork"
}

# btMask: stdin to stdout with the last three bytes of every Bluetooth or
# MAC address replaced by xx (everything unchanged with -A).
btMask() {
	if [ "$btUnmask" = 1 ]; then
		cat
	else
		sed -E 's/([0-9A-Fa-f]{2}:[0-9A-Fa-f]{2}:[0-9A-Fa-f]{2}):[0-9A-Fa-f]{2}:[0-9A-Fa-f]{2}:[0-9A-Fa-f]{2}/\1:xx:xx:xx/g'
	fi
}

# btShow text...: one masked line on standard output.
btShow() {
	printf '%s\n' "$*" | btMask
}

# btKey name value: add name=value to the summary (value masked).
btKey() {
	btKeys="$btKeys $1=$(printf '%s' "$2" | btMask)"
}

# btCheck label ok total [detail]: one result line "check label: ok of total ok|FAILED".
# A check passes when total > 0 and ok = total; the counts become a key.
btCheck() {
	btChecks=$((btChecks + 1))
	btVerdict=ok
	if [ "$3" -le 0 ] || [ "$2" -ne "$3" ]; then
		btVerdict=FAILED
		btFails=$((btFails + 1))
	fi
	btShow "check $1: $2 of $3 $btVerdict"
	if [ "$btVerdict" = FAILED ] && [ -n "${4:-}" ]; then
		btShow "  detail: $4"
	fi
	btKey "$1" "$2/$3"
}

# btSummary: the key=value line and the closing line; status 0 only if every check passed.
btSummary() {
	echo "summary: name=$btName checksOk=$((btChecks - btFails)) checksTotal=$btChecks$btKeys"
	echo "$btName: $((btChecks - btFails)) of $btChecks checks ok"
	[ "$btFails" -eq 0 ]
}

# btUsage text: usage message and exit 2 (nothing has been touched yet).
btUsage() {
	echo "usage: $1" >&2
	exit 2
}

# btRefuse text: a refusal before anything is touched, exit 2.
btRefuse() {
	echo "$btName: $1" >&2
	exit 2
}

# btNumber text: 0 if text is a positive integer.
btNumber() {
	case $1 in
	'' | *[!0-9]*) return 1 ;;
	esac
	[ "$1" -gt 0 ]
}

# btKv name text: the value of the first name=value line of text.
btKv() {
	printf '%s\n' "$2" | sed -n "s/^$1=//p" | head -n 1
}

# btHci command...: hccontrol on the HCI node of btNode.
btHci() {
	hccontrol -n "${btNode}hci" "$@"
}

# btHciRead command...: hccontrol; sets hciOut; status 0 when the command
# succeeded and no line reports an error other than "No error".
btHciRead() {
	hciOut=$(btHci "$@" 2>&1) || return 1
	if printf '%s\n' "$hciOut" | grep -iE 'fail|error|invalid|status:' | grep -viq 'no error'; then
		return 1
	fi
	return 0
}

# btStat: ngctl get_stat of btNode into btStatText; status 1 when ngctl failed.
btStat() {
	btStatText=$(ngctl msg "${btNode}:" get_stat 2>&1) || return 1
}

# btStatField name: the number after name= in btStatText, empty if absent.
btStatField() {
	printf '%s\n' "$btStatText" | sed -n "s/.*[ {]$1=\\([0-9][0-9]*\\).*/\\1/p" | head -n 1
}

# btStackIsUp, btStackStart, btStackStop: the rc.d script of this project.
btStackIsUp() { service "$btService" onestatus > /dev/null 2>&1; }
btStackStart() { service "$btService" onestart > /dev/null 2>&1; }
btStackStop() { service "$btService" onestop > /dev/null 2>&1; }

# btStackSave: remember whether the stack runs; at exit it is brought back to that state.
btStackSave() {
	if btStackIsUp; then btStackWasUp=1; else btStackWasUp=0; fi
	btOnExit btStackRestore
}

# btStackRestore: up if it was up when saved, down if it was down.
btStackRestore() {
	if [ "$btStackWasUp" = 1 ]; then
		btStackIsUp || btStackStart
	else
		btStackIsUp && btStackStop
	fi
	return 0
}

# btStopBg varName: kill the process whose pid is in the named variable and forget it.
btStopBg() {
	eval "btPid=\${$1:-}"
	[ -z "$btPid" ] || kill "$btPid" > /dev/null 2>&1
	[ -z "$btPid" ] || wait "$btPid" 2> /dev/null
	eval "$1="
	return 0
}

# btRatio part whole: integer percent, "-" when whole is 0 or either is "-".
btRatio() {
	awk -v p="$1" -v w="$2" 'BEGIN { if (p == "-" || w == "-" || w + 0 <= 0) print "-"; else printf "%d\n", p * 100 / w + 0.5 }'
}
