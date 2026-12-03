# SPDX-License-Identifier: BSD-2-Clause
#
# Copyright (c) 2026 The freebsd-rpi-bt authors
#
# Stub commands and the runner of the radio-test.sh tests; sourced after
# lib.sh and mktmp.  Every stub appends "name args" to one ordered log
# ($LOG).  Files in $WORK steer a stub <c> (argument <a>, n-th call of <c> with the same first argument):
#   fail.<c>[.<a>]     exit 1            failonce.<c>[.<a>]  exit 1 once
#   hang.<c>[.<a>]     kill the script's shell (the board stops)
#   signal.<c>         send the signal named in the file to the script's shell
#   out.<c>.<n>, out.<c>   what the stub prints (first match)
#   keepnode, keeppid  rpibtattach's teardown leaves the node / pid file
#   ignoreterm         the rpibtattach daemon ignores SIGTERM
#   fastsleep          "sleep 1" returns after 0.01 s
#   console            what sysctl -n kern.console prints
# With SHCOVER_DIR set radio-test.sh runs under bash --posix -x and its trace
# goes to that directory (tests/shcover.sh reads it).

BIN=$WORK/bin
LOG=$WORK/log
RLOG=$WORK/radio.log
PIDF=$WORK/rpibt.pid
mkdir -p "$WORK/tmp"

toolbox "$BIN" sed head tail cat rm touch dirname tr grep mktemp date uname
REALSLEEP=$(command -v sleep)
cat > "$BIN/sleep" <<SLEEP
#!/bin/sh
[ "\$*" != 1 ] || [ ! -e "$WORK/fastsleep" ] || exec $REALSLEEP 0.01
exec $REALSLEEP "\$@"
SLEEP
chmod +x "$BIN/sleep"
if [ -n "${SHCOVER_DIR:-}" ]; then
	toolbox "$BIN" bash
	mkdir -p "$SHCOVER_DIR"
fi
runCount=0

cat > "$BIN/attachd" <<DAEMON
#!/bin/sh
[ ! -e "$WORK/ignoreterm" ] || trap '' TERM
[ -e "$WORK/ignoreterm" ] || trap 'echo "rpibtattach: SIGTERM" >> "$LOG"; [ -e "$WORK/keeppid" ] || rm -f "\$1"; [ -e "$WORK/keepnode" ] || rm -f "$WORK/node"; exit 0' TERM
: > "$WORK/ready"
while :; do sleep 0.1; done
DAEMON

for c in rpibtpower rpibtprobe rpibtfw rpibtattach service hccontrol ngctl \
    kldload kldunload kldstat sysctl sync; do
	cat > "$BIN/$c" <<STUB
#!/bin/sh
c=$c
echo "\$c \$*" >> "$LOG"
[ "\$c" = sync ] && exit 0
k="$WORK/n.\$c.\${1:-}"
n=\$(cat "\$k" 2>/dev/null || echo 0); n=\$((n + 1)); echo \$n > "\$k"
for a in "\$@"; do
	[ ! -e "$WORK/hang.\$c.\$a" ] || kill -KILL \$PPID
	[ ! -e "$WORK/signal.\$c.\$a" ] || kill -\$(cat "$WORK/signal.\$c.\$a") \$PPID
	if [ -e "$WORK/failonce.\$c.\$a" ]; then rm -f "$WORK/failonce.\$c.\$a"; exit 1; fi
	[ ! -e "$WORK/fail.\$c.\$a" ] || exit 1
done
[ ! -e "$WORK/hang.\$c" ] || kill -KILL \$PPID
[ ! -e "$WORK/signal.\$c" ] || kill -\$(cat "$WORK/signal.\$c") \$PPID
if [ -e "$WORK/failonce.\$c" ]; then rm -f "$WORK/failonce.\$c"; exit 1; fi
[ ! -e "$WORK/fail.\$c" ] || exit 1
for f in "$WORK/out.\$c.\$n" "$WORK/out.\$c"; do
	[ ! -e "\$f" ] || { cat "\$f"; exit 0; }
done
case \$c in
rpibtpower) [ "\${*##* }" != status ] || echo 1 ;;
rpibtprobe)
	case " \$* " in *" -q "*) quiet=1 ;; *) quiet=0 ;; esac
	if [ \$quiet = 1 ]; then
		echo 'reset=ok'; echo 'hciVersion=6'; echo 'hciRevision=0x2209'
		echo 'lmpVersion=6'; echo 'lmpSubversion=0x2209'; echo 'company=0x000f'
		echo 'patch=BCM43430B0.hcd'
		echo 'address=43:43:B0:12:34:56'; echo 'addressDefault=1'
		echo 'name=BCM43430B0'
	else
		echo 'reset:      ok'; echo 'hci:        version 6 revision 0x2209'
		echo 'lmp:        version 6 subversion 0x2209'; echo 'company:    0x000f'
		echo 'patch:      BCM43430B0.hcd'
		echo 'address:    43:43:B0:12:34:56 (default, no address of its own)'
		echo 'name:       BCM43430B0'
	fi ;;
rpibtfw)
	case " \$* " in *" -q "*) quiet=1 ;; *) quiet=0 ;; esac
	if [ \$quiet = 1 ]; then
		echo 'result=ok'
		echo 'lmpSubversionBefore=0x2209'; echo 'hciRevisionBefore=0x2209'
		echo 'lmpSubversionAfter=0x4106'; echo 'hciRevisionAfter=0x4106'
		echo 'recordsSent=174'; echo 'address=b8:27:eb:12:34:56'
		echo 'timeMs=612'
	else
		echo 'version before: lmp subversion 0x2209, hci revision 0x2209'
		echo 'version after:  lmp subversion 0x4106, hci revision 0x4106'
		echo 'records sent: 174'; echo 'address: b8:27:eb:12:34:56'
		echo 'time: 612 ms'
	fi ;;
rpibtattach)
	for a in "\$@"; do [ "\$p" != -p ] || pf=\$a; p=\$a; done
	rm -f "$WORK/ready" "$WORK/n.ngctl.msg"
	/bin/sh "$BIN/attachd" "\$pf" > /dev/null 2>&1 &
	echo \$! > "\$pf"
	while [ ! -e "$WORK/ready" ]; do sleep 0.05; done
	: > "$WORK/node" ;;
ngctl)
	case \$1 in
	info) [ -e "$WORK/node" ] ;;
	list) [ ! -e "$WORK/node" ] || echo '  Name: ubt8   Type: h4   ID: 0000000a   Num hooks: 2' ;;
	msg) echo 'Rec'"'"'d response "get_stat" (1) from "[b]:":'
	    printf 'Args:\t{ bytesRecv=%s pcktsRecv=%s bytesSent=294 pcktsSent=%s badIndicator=0 oversize=0 skipped=0 idleResets=0 dropsIn=0 dropsOut=0 errorsOut=0 }\n' \$((n * 97)) \$((n * 10)) \$((n * 10)) ;;
	esac ;;
kldstat) [ -e "$WORK/loaded" ] ;;
kldload) : > "$WORK/loaded" ;;
kldunload) rm -f "$WORK/loaded" ;;
sysctl) cat "$WORK/console" 2>/dev/null || echo ttyv0 ;;
hccontrol)
	case \$3 in
	read_bd_addr) printf 'BD_ADDR: b8:27:eb:12:34:56\nStatus: No error [00]\n' ;;
	*) printf 'Status: No error [00]\nHCI version: 0x6\nLMP subversion: 0x4106\n' ;;
	esac ;;
esac
exit
STUB
	chmod +x "$BIN/$c"
done

# reset: clean state between runs; stops a daemon a failed run left behind.
reset() {
	[ ! -r "$PIDF" ] || kill "$(cat "$PIDF")" 2>/dev/null
	rm -f "$WORK"/fail.* "$WORK"/failonce.* "$WORK"/hang.* "$WORK"/signal.* \
	    "$WORK"/out.* "$WORK"/n.* "$WORK"/keep* "$WORK"/ignoreterm "$WORK"/fastsleep \
	    "$WORK"/console "$WORK"/node \
	    "$WORK"/loaded "$WORK"/ready "$PIDF" "$RLOG" "$WORK/env.sh"
	: > "$WORK/env.sh"
	: > "$LOG"
}

# setenv NAME value: an RPIBT_ variable for the next runs (until reset).
setenv() { printf "export RPIBT_%s='%s'\n" "$1" "$2" >> "$WORK/env.sh"; }

# runScript script args...: that copy of radio-test.sh with the stubs, the
# variables of env.sh and nothing else; sets rc and OUT.  With SHCOVER_DIR
# set it runs under bash --posix -x with the trace in that directory.
runScript() {
	_script=$1
	shift
	OUT=$WORK/out
	runCount=$((runCount + 1))
	_sh="/bin/sh"
	if [ -n "${SHCOVER_DIR:-}" ]; then
		_sh="bash --posix -x"
		export SHCOVER_TRACE="$SHCOVER_DIR/trace.$$.$runCount"
	fi
	/bin/sh -c "export PATH=$BIN TMPDIR=$WORK/tmp; . $WORK/env.sh; [ -z \"\${SHCOVER_TRACE:-}\" ] || { exec 9>> \"\$SHCOVER_TRACE\"; BASH_XTRACEFD=9; PS4='@@\${BASH_SOURCE[0]}:\${LINENO}@@ '; export BASH_XTRACEFD PS4; }; exec $_sh $_script \"\$@\"" x \
	    "$@" > "$OUT" 2>&1 < /dev/null
	rc=$?
}

# run args...: radio-test.sh with the stubs; sets rc and OUT; $LOG, $RLOG.
run() {
	setenv PIDFILE "$PIDF"
	setenv BINDIR "$BIN"
	: > "$LOG"
	runScript "$REPO/tools/radio-test.sh" -l "$RLOG" "$@"
	[ ! -r "$PIDF" ] || kill "$(cat "$PIDF")" 2>/dev/null
}
