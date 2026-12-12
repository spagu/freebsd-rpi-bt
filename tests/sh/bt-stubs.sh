# SPDX-License-Identifier: BSD-2-Clause
#
# Copyright (c) 2026 The freebsd-rpi-bt authors
#
# Stub commands and the runner of the tests of fw-test.sh, stack-test.sh,
# link-test.sh, le-test.sh and coex-test.sh; sourced after lib.sh and mktmp.
# Every stub appends "name args" to one ordered log ($L).  A stub <c> has a
# verb (service: the action, hccontrol: the command, others: the first
# argument) and counts its calls per verb (n).  Files in $W steer it:
#   fail.<c>.<a>      exit 1 when any argument is <a>      fail.<c>  always
#   failonce.<c>.<a>  exit 1 once
#   out.<c>.<verb>.<n>, out.<c>.<verb>, out.<c>   what it prints instead of the default
#   rc.<c>.<verb>     exit status after such output
#   rate.dd.<k>       bytes/sec the k-th dd call reports (default 52428800)
#   hang.<c>          the next call writes its pid to hang.pid and sleeps 30 s
#                     (once); TERM ends it at once and logs "<c>: killed"
# Other files: up (the stack runs), <name>.running (pgrep -x <name> finds one),
# sysctl.<name> (value), sysctl.ro (writes fail), noassoc (ifconfig says not
# associated).  With SHCOVER_DIR set the script under test runs under bash
# -x and its trace goes to that directory (tests/shcover.sh reads it).

BIN=$W/bin
mkdir -p "$BIN" "$W/tmp"
REALSLEEP=$(command -v sleep)
export W L

toolbox "$BIN" sed head tail cat rm touch dirname tr grep mktemp date uname awk cp kill bash

# mkStub name: a stub command whose default behaviour is the script on stdin.
mkStub() {
	{
		cat << 'HEAD'
#!/bin/sh
c=${0##*/}
echo "$c $*" >> "$L"
case $c in
service) verb=${2:-} ;;
hccontrol) verb=${3:-} ;;
sdpcontrol) verb=${3:-} ;;
*) verb=${1:-} ;;
esac
k="$W/n.$c.$verb"
n=$(cat "$k" 2> /dev/null || echo 0)
n=$((n + 1))
echo $n > "$k"
if [ -e "$W/hang.$c" ]; then
	rm -f "$W/hang.$c"
	echo $$ > "$W/hang.pid"
	"$REALSLEEP" 30 &
	trap 'kill $! 2> /dev/null; echo "$c: killed" >> "$L"; exit 143' TERM
	wait
	exit 0
fi
for a in "$@"; do
	[ ! -e "$W/fail.$c.$a" ] || exit 1
	if [ -e "$W/failonce.$c.$a" ]; then rm -f "$W/failonce.$c.$a"; exit 1; fi
done
[ ! -e "$W/fail.$c" ] || exit 1
for f in "$W/out.$c.$verb.$n" "$W/out.$c.$verb" "$W/out.$c"; do
	if [ -e "$f" ]; then
		cat "$f"
		exit "$(cat "$W/rc.$c.$verb" 2> /dev/null || echo 0)"
	fi
done
HEAD
		cat
		echo 'exit $?'
	} > "$BIN/$1"
	chmod +x "$BIN/$1"
}

mkStub rpibtpower << 'BODY'
[ "$verb" != status ] || echo 1
BODY

mkStub rpibtprobe << 'BODY'
echo reset=ok
echo hciVersion=6
echo hciRevision=0x2209
echo lmpVersion=6
echo lmpSubversion=0x2209
echo company=0x000f
echo patch=BCM43430A1.hcd
echo address=43:43:b0:12:34:56
echo addressDefault=1
echo name=BCM43430B0
BODY

mkStub rpibtfw << 'BODY'
echo result=ok
echo lmpSubversionBefore=0x2209
echo hciRevisionBefore=0x2209
echo lmpSubversionAfter=0x4106
echo hciRevisionAfter=0x4106
echo recordsSent=174
echo address=b8:27:eb:12:34:56
echo timeMs=$((600 + n))
BODY

mkStub service << 'BODY'
case $verb in
onestart) : > "$W/up" ;;
onestop) rm -f "$W/up" ;;
onestatus) [ -e "$W/up" ] ;;
esac
BODY

mkStub hccontrol << 'BODY'
case $verb in
read_bd_addr) printf 'BD_ADDR: b8:27:eb:12:34:56\nStatus: No error [00]\n' ;;
read_buffer_size) printf 'Max. ACL packet size: 1021 bytes\nNumber of ACL packets: 8\n' ;;
le_read_buffer_size) printf 'ACL data packet length: 0\nNumber of ACL data packets: 0\n' ;;
read_le_host_support) echo 'LE Host support: 0x01' ;;
le_read_local_supported_features) echo 'LE Features:  0x1' ;;
read_authentication_enable)
	if [ -e "$W/auth" ]; then echo 'Authentication Enable: Enabled'; else echo 'Authentication Enable: Disabled'; fi ;;
write_authentication_enable)
	eval "last=\${$#}"
	if [ "$last" = 1 ]; then : > "$W/auth"; else rm -f "$W/auth"; fi ;;
le_enable) echo 'LE enabled' ;;
le_scan) printf 'Scan 1\nScan result, num_reports: 1\nBD_ADDR b8:27:eb:aa:bb:cc\nScan complete\n' ;;
le_set_advertising_enable)
	eval "last=\${$#}"
	if [ "$last" = enable ]; then echo 'LE Advertising enabled'; else echo 'LE Advertising disabled'; fi ;;
le_connect) printf 'Handle: 42\nStatus: No error [00]\n' ;;
read_connection_list) printf 'Remote BD_ADDR    Handle  Type\nb8:27:eb:aa:bb:cc  42  LE\n' ;;
inquiry) printf 'Inquiry result, num_responses=1\n\tBD_ADDR b8:27:eb:aa:bb:cc\nInquiry complete. Status: No error [00]\n' ;;
esac
BODY

mkStub ngctl << 'BODY'
case $verb in
info) [ -e "$W/up" ] ;;
msg)
	printf 'Rec'"'"'d response "get_stat" (1) from "[b]:":\n'
	printf 'Args:\t{ bytesRecv=%s pcktsRecv=%s bytesSent=294 pcktsSent=%s badIndicator=0 oversize=0 skipped=0 idleResets=0 dropsIn=0 dropsOut=0 errorsOut=0 }\n' $((n * 97)) $((n * 10)) $((n * 10)) ;;
esac
BODY

mkStub l2ping << 'BODY'
count=1
for a in "$@"; do
	[ "$p" != -c ] || count=$a
	p=$a
done
if [ "$count" -ge 100000 ]; then
	echo '44 bytes from b8:27:eb:aa:bb:cc seq_no=0 time=3.0 ms result=0'
	exec "$REALSLEEP" 30
fi
awk -v c="$count" 'BEGIN { for (i = 0; i < c; i++)
	printf "44 bytes from b8:27:eb:aa:bb:cc seq_no=%d time=3.%d ms result=0\n", i, i % 10 }'
BODY

mkStub sdpcontrol << 'BODY'
printf 'Record Handle: 0x00010000\nRecord Handle: 0x00010001\n'
BODY

mkStub hcsecd << 'BODY'
cp "$3" "$W/hcsecd.conf.seen"
trap 'echo "hcsecd: TERM" >> "$L"; exit 0' TERM
while :; do "$REALSLEEP" 0.1; done
BODY

mkStub sdpd << 'BODY'
trap 'echo "sdpd: TERM" >> "$L"; exit 0' TERM
while :; do "$REALSLEEP" 0.1; done
BODY

# ps: the command name of the parent, not logged (every script asks it once);
# out.ps replaces it, fail.ps makes it fail.
cat > "$BIN/ps" << 'PS'
#!/bin/sh
[ ! -e "$W/fail.ps" ] || exit 1
cat "$W/out.ps" 2> /dev/null || echo sh
PS
chmod +x "$BIN/ps"

mkStub pgrep << 'BODY'
[ -e "$W/$2.running" ]
BODY

mkStub sysctl << 'BODY'
case $1 in
-n) cat "$W/sysctl.$2" 2> /dev/null ;;
*=*)
	[ ! -e "$W/sysctl.ro" ] || exit 1
	echo "${1#*=}" > "$W/sysctl.${1%%=*}" ;;
esac
BODY

mkStub ifconfig << 'BODY'
[ -e "$W/noassoc" ] || echo '	status: associated'
BODY

mkStub ping << 'BODY'
printf -- '--- peer ping statistics ---\n20 packets transmitted, 20 packets received, 0.0%% packet loss\n'
echo 'round-trip min/avg/max/stddev = 1.0/2.5/9.0/0.5 ms'
BODY

mkStub dd << 'BODY'
# rate.dd.<k>: bytes/sec of the k-th dd call (the verb has a slash, so the call count is kept here)
k=$(cat "$W/ddcount" 2> /dev/null || echo 0)
k=$((k + 1))
echo $k > "$W/ddcount"
r=52428800
[ ! -e "$W/rate.dd.$k" ] || r=$(cat "$W/rate.dd.$k")
echo "104857600 bytes transferred in 2.000000 secs ($r bytes/sec)" >&2
BODY

mkStub nc << 'BODY'
cat > /dev/null
BODY

mkStub sleep << 'BODY'
:
BODY

# reset: clean state between runs, including the variables a test set for one run.
reset() {
	unset TESTTMP RPIBT_TTY RPIBT_SPEED RPIBT_GPIO_DEVICE RPIBT_POWER_PIN RPIBT_POWER_FLAGS \
	    RPIBT_FIRMWARE_DIR RPIBT_FIRMWARE_FILE RPIBT_BDADDR RPIBT_ALLOW_CONSOLE RPIBT_SERVICE \
	    RPIBT_NODE RPIBT_L2PING_FLAGS RPIBT_PIN RPIBT_BTC_SYSCTL RPIBT_NC_FLAGS
	rm -f "$W"/fail.* "$W"/failonce.* "$W"/out.* "$W"/rc.* "$W"/n.* "$W"/up \
	    "$W"/hcsecd.* "$W"/sdpd.* "$W"/auth "$W"/sysctl.* "$W"/noassoc "$W"/hang.* "$W"/rate.* "$W"/ddcount
	: > "$L"
}

# runCmd script args...: tools/<script> (or an absolute path) with the stubs on PATH, in the
# foreground of the caller.  PATH holds only the stubs, so a command the
# script uses that is not stubbed fails the test.
runCount=0
runCmd() {
	script=$1
	shift
	case $script in /*) ;; *) script=$REPO/tools/$script ;; esac
	runCount=$((runCount + 1))
	if [ -n "${SHCOVER_DIR:-}" ]; then
		mkdir -p "$SHCOVER_DIR"
		T=$SHCOVER_DIR/trace.$$.$runCount
		T=$T PS4='@@${BASH_SOURCE[0]}:${LINENO}@@ ' PATH=$BIN TMPDIR=${TESTTMP:-$W/tmp} REALSLEEP=$REALSLEEP \
		    /bin/sh -c 'echo $$ > "$W/script.pid"; exec 9>> "$T"; BASH_XTRACEFD=9; export BASH_XTRACEFD; exec bash --posix -x "$@"' x \
		    "$script" "$@"
	else
		PATH=$BIN TMPDIR=${TESTTMP:-$W/tmp} REALSLEEP=$REALSLEEP \
		    /bin/sh -c 'echo $$ > "$W/script.pid"; exec /bin/sh "$@"' x "$script" "$@"
	fi
}

# run script args...: sets rc and OUT (standard output and error together).
run() {
	: > "$L"
	OUT=$W/out
	runCmd "$@" > "$OUT" 2>&1 < /dev/null
	rc=$?
}

# runBg script args...: the same in the background; SPID is the pid to wait
# for, $W/script.pid the script's own pid (to signal it).
runBg() {
	: > "$L"
	OUT=$W/out
	runCmd "$@" > "$OUT" 2>&1 < /dev/null &
	SPID=$!
}

# waitFor file: wait up to 10 s for a file to appear.
waitFor() {
	i=0
	while [ ! -e "$1" ] && [ "$i" -lt 100 ]; do
		"$REALSLEEP" 0.1
		i=$((i + 1))
	done
	[ -e "$1" ]
}

# calls: the log without the stubbed sleep.
calls() { grep -v '^sleep ' "$L"; }
# summaryLine: the key=value summary line of the last run.
summaryLine() { grep '^summary:' "$OUT"; }
# lines text...: one argument per line, to compare with calls.
lines() { printf '%s\n' "$@"; }
