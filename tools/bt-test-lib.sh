# SPDX-License-Identifier: BSD-2-Clause
#
# Copyright (c) 2026 The freebsd-rpi-bt authors
#
# Helpers shared by every on-board test script: fw-test.sh, stack-test.sh,
# link-test.sh, le-test.sh, coex-test.sh and radio-test.sh (which adds its
# own cycle helpers in radio-test-lib.sh); sourced, never run.  The one
# reader of the programs' `-q` key=value output is btKv, the one check of
# the system console is btOnConsole.  A script sets btName, then calls btInit.  Result lines and the key=value summary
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

# btNoTimeout: refuse (status 2) when the parent process is timeout(1).  The
# stack's daemon, rpibtattach, started by service rpibt, stays in the process
# group of the script, and timeout kills that whole group when it ends, which
# leaves the board with an hci node and no ng_h4 node.
btNoTimeout() {
	btParent=$(ps -o comm= -p "$PPID" 2> /dev/null)
	case ${btParent##*/} in
	timeout) btRefuse "do not run under timeout(1): it kills rpibtattach with the script; run in the foreground or under nohup" ;;
	esac
}

# btInit: a private work directory; cleanups run on exit and on INT, TERM, HUP.
btInit() {
	btNoTimeout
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

# btOnConsole tty: 0 if tty (/dev/cuau0) is a console in use named by
# kern.console (ttyu0,ttyv0); the part after "/" lists consoles not in use.
btOnConsole() {
	btBase=${1##*/}
	case $btBase in cua?*) btBase=tty${btBase#cua} ;; esac
	btConsoles=$(sysctl -n kern.console 2> /dev/null) || return 1
	btConsoles=${btConsoles%%/*}
	case ",$btConsoles," in *",$btBase,"*) return 0 ;; esac
	return 1
}

# btMedian value...: the median of the numeric values, "-" entries ignored;
# "-" when none is numeric.  An odd count prints the middle value as given,
# an even count the mean of the two middle ones.
btMedian() {
	printf '%s\n' "$@" | awk '
	$1 ~ /^[0-9]+(\.[0-9]+)?$/ { v[n++] = $1 + 0; t[n - 1] = $1 }
	END {
		if (n == 0) { print "-"; exit }
		for (i = 1; i < n; i++)
			for (j = i; j > 0 && v[j - 1] > v[j]; j--) {
				x = v[j]; v[j] = v[j - 1]; v[j - 1] = x
				y = t[j]; t[j] = t[j - 1]; t[j - 1] = y
			}
		if (n % 2) print t[(n - 1) / 2]
		else printf "%.4g\n", (v[n / 2 - 1] + v[n / 2]) / 2
	}'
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

# btStat: ngctl get_stat of btNode into btStatText; status 1 when ngctl
# failed or the reply has no "Args:" line.
btStat() {
	btStatText=$(ngctl msg "${btNode}:" get_stat 2>&1) || return 1
	printf '%s\n' "$btStatText" | grep -q '^Args:'
}

# btStatField name: the number after name= in btStatText.  ngctl leaves out
# every counter that is zero (a node with all of them at zero answers
# "Args: {}"), so an absent name prints 0.
btStatField() {
	btField=$(printf '%s\n' "$btStatText" | sed -n "s/.*[ {]$1=\\([0-9][0-9]*\\).*/\\1/p" | head -n 1)
	echo "${btField:-0}"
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
