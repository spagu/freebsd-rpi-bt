#!/bin/sh
# SPDX-License-Identifier: BSD-2-Clause
#
# Copyright (c) 2026 The freebsd-rpi-bt authors
#
# tools/link-test.sh with stub commands (bt-stubs.sh): pairing with a
# scratch hcsecd configuration and an sdpd, a run without pairing (-P), l2ping,
# sdpcontrol, counters, stop/start under traffic, cleanup, INT and TERM
# during an l2ping, the time limit of the l2ping phases (a peer that goes
# away), failures, refusals, usage.
#   sh tests/sh/test_bt_link.sh

NAME=link-test
. "$(dirname "$0")/lib.sh"
mktmp
W=$WORK
L=$W/log
. "$(dirname "$0")/bt-stubs.sh"

PEER=b8:27:eb:aa:bb:cc

# timeout(1) is not part of the stub set: it logs to timeout.log (not to the
# call log) and runs the command for at most the given seconds of real time;
# the command ended by the limit gives status 124, as the real one does.  TERM
# sent to it reaches the command.
cat > "$BIN/timeout" << 'BODY'
#!/bin/sh
echo "$*" >> "$W/timeout.log"
d=$1
shift
"$@" &
c=$!
trap 'kill $c 2> /dev/null; wait $c; exit 143' TERM
"$REALSLEEP" "$d" && kill $c 2> /dev/null &
k=$!
wait $c
r=$?
kill $k 2> /dev/null
[ "$r" != 143 ] || exit 124
exit $r
BODY
chmod +x "$BIN/timeout"
rm -f "$W/timeout.log"
count() { grep -c -- "$1" "$L"; }

reset
rm -f "$W/timeout.log"
run link-test.sh -a $PEER
expectStatus "defaults: 1000 packets, 10 cycles" 0 "$rc"
expectIn "start" "$OUT" "check start: 1 of 1 ok"
expectIn "counters before" "$OUT" "check countersBefore: 1 of 1 ok"
expectIn "pairing" "$OUT" "check pairing: 1 of 1 ok"
expectIn "l2ping" "$OUT" "check l2ping: 1000 of 1000 ok"
expectIn "sdp" "$OUT" "check sdp: 1 of 1 ok"
expectIn "counters after" "$OUT" "check countersAfter: 1 of 1 ok"
expectIn "dropsIn" "$OUT" "check dropsIn: 1 of 1 ok"
expectIn "dropsOut" "$OUT" "check dropsOut: 1 of 1 ok"
expectIn "cycles" "$OUT" "check cycleUnderTraffic: 10 of 10 ok"
expectIn "closing line" "$OUT" "link-test: 9 of 9 checks ok"
expectIn "keys" "$OUT" "beforeDropsIn=0 beforeDropsOut=0"
expectIn "rtt key" "$OUT" "l2pingRttMs=3.5"
expectIn "records key" "$OUT" "sdpRecords=2"
expectIn "cycle drop sums" "$OUT" "cycleDropsInSum=0 cycleDropsOutSum=0"
expectNotIn "peer masked" "$OUT" "aa:bb:cc"
expectIn "hcsecd on a scratch file" "$L" "hcsecd -d -f $W/tmp/bt-test."
expectEq "no hcsecd outside the scratch directory" 0 "$(grep '^hcsecd' "$L" | grep -c '/etc')"
expectIn "entry names the peer" "$W/hcsecd.conf.seen" "bdaddr	$PEER;"
expectIn "default pin" "$W/hcsecd.conf.seen" 'pin	"0000";'
expectIn "authentication enabled" "$L" "hccontrol -n ubt8hci write_authentication_enable 1"
expectIn "hcsecd stopped at exit" "$L" "hcsecd: TERM"
expectEq "authentication set back off at exit" "hccontrol -n ubt8hci write_authentication_enable 0" "$(grep write_authentication_enable "$L" | tail -n 1)"
expectEq "authentication off after the run" no "$([ -e "$W/auth" ] && echo yes || echo no)"
expectIn "sdpd started for the pairing" "$L" "sdpd -d"
expectIn "sdpd key" "$OUT" "sdpServer=started"
expectIn "sdpd stopped at exit" "$L" "sdpd: TERM"
expectEq "traffic per cycle, one pairing ping, one run" "12" "$(count '^l2ping ')"
expectEq "stack stopped again (it was down)" "service rpibt onestop" "$(tail -n 1 "$L")"
expectIn "counted run limited: count plus 60 s" "$W/timeout.log" "1060 l2ping -a $PEER -c 1000"
expectIn "pairing ping limited to 30 s" "$W/timeout.log" "30 l2ping -a $PEER -c 1"
expectNotIn "no timeout key when nothing timed out" "$OUT" "l2pingTimedOut"
expectEq "scratch directory removed" 0 "$(ls "$W/tmp" | wc -l | tr -d ' ')"

# -P: no hcsecd, no authentication, no pairing check, one l2ping fewer.
reset
: > "$W/hcsecd.running"
run link-test.sh -a $PEER -P
expectStatus "without pairing" 0 "$rc"
expectNotIn "no pairing check" "$OUT" "check pairing"
expectIn "closing line without pairing" "$OUT" "link-test: 8 of 8 checks ok"
expectEq "no hcsecd started" 0 "$(count '^hcsecd')"
expectEq "no sdpd started" 0 "$(count '^sdpd')"
expectNotIn "authentication left alone" "$L" "write_authentication_enable"
expectEq "traffic per cycle and one run" "11" "$(count '^l2ping ')"
expectIn "counted run" "$L" "l2ping -a $PEER -c 1000"
expectIn "cycles without pairing" "$OUT" "check cycleUnderTraffic: 10 of 10 ok"
expectEq "stack stopped again without pairing" "service rpibt onestop" "$(tail -n 1 "$L")"

reset
: > "$W/up"
export RPIBT_PIN=1234 RPIBT_L2PING_FLAGS="-f" RPIBT_NODE=ubt3; run link-test.sh -a $PEER -c 3 -n 1 -N ubt5 -A; unset RPIBT_PIN RPIBT_L2PING_FLAGS RPIBT_NODE
expectStatus "options and variables" 0 "$rc"
expectIn "pin from the variable" "$W/hcsecd.conf.seen" 'pin	"1234";'
expectIn "extra l2ping flags" "$L" "l2ping -a $PEER -c 3 -f"
expectIn "node of -N" "$L" "hccontrol -n ubt5hci read_bd_addr"
expectIn "-A shows the peer" "$OUT" "check l2ping: 3 of 3 ok"
expectEq "stack running again (it was up)" yes "$([ -e "$W/up" ] && echo yes)"

# An sdpd that already runs is used and left running.
reset
: > "$W/sdpd.running"
run link-test.sh -a $PEER -c 2 -n 1
expectStatus "sdpd already running" 0 "$rc"
expectIn "running sdpd key" "$OUT" "sdpServer=running"
expectEq "no second sdpd" 0 "$(count '^sdpd')"

reset
: > "$W/fail.service.onestart"
run link-test.sh -a $PEER -c 2 -n 1
expectStatus "start fails" 1 "$rc"
expectIn "start check fails" "$OUT" "check start: 0 of 1 FAILED"

reset
printf 'no answer\n' > "$W/out.l2ping.-a.1"
run link-test.sh -a $PEER -c 2 -n 1
expectStatus "no reply to the pairing ping" 1 "$rc"
expectIn "pairing fails" "$OUT" "check pairing: 0 of 1 FAILED"

expectEq "authentication off after a failed pairing" no "$([ -e "$W/auth" ] && echo yes || echo no)"
expectIn "restored after a failed pairing" "$L" "write_authentication_enable 0"

reset
: > "$W/fail.hcsecd"
run link-test.sh -a $PEER -c 2 -n 1
expectStatus "hcsecd stops at once" 1 "$rc"
expectIn "pairing fails" "$OUT" "check pairing: 0 of 1 FAILED"

# Authentication already on before the run: not touched, not turned off.
reset
: > "$W/auth"
run link-test.sh -a $PEER -c 2 -n 1
expectStatus "authentication already enabled" 0 "$rc"
expectNotIn "setting left alone" "$L" "write_authentication_enable"
expectEq "still enabled" yes "$([ -e "$W/auth" ] && echo yes)"

# The setting cannot be read: not touched at exit either.
reset
: > "$W/fail.hccontrol.read_authentication_enable"
run link-test.sh -a $PEER -c 2 -n 1
expectNotIn "unreadable setting: no write 0" "$L" "write_authentication_enable 0"

# The limit: -T, RPIBT_L2PING_LIMIT.
reset
rm -f "$W/timeout.log"
run link-test.sh -a $PEER -c 3 -n 1 -T 90
expectStatus "-T" 0 "$rc"
expectIn "counted run under -T" "$W/timeout.log" "90 l2ping -a $PEER -c 3"
expectIn "pairing ping under 30 s" "$W/timeout.log" "30 l2ping -a $PEER -c 1"
reset
rm -f "$W/timeout.log"
export RPIBT_L2PING_LIMIT=12; run link-test.sh -a $PEER -c 3 -n 1 -P; unset RPIBT_L2PING_LIMIT
expectStatus "limit from the variable" 0 "$rc"
expectIn "counted run under the variable" "$W/timeout.log" "12 l2ping -a $PEER -c 3"
reset
rm -f "$W/timeout.log"
export RPIBT_L2PING_LIMIT=12; run link-test.sh -a $PEER -c 3 -n 1 -P -T 15; unset RPIBT_L2PING_LIMIT
expectIn "-T wins over the variable" "$W/timeout.log" "15 l2ping -a $PEER -c 3"
reset
rm -f "$W/timeout.log"
run link-test.sh -a $PEER -c 3 -n 1 -T 10
expectIn "pairing ping under a shorter limit" "$W/timeout.log" "10 l2ping -a $PEER -c 1"

# The peer goes away during the counted run: the l2ping ends by the limit
# (the stub hangs 30 s), the check fails with the reason, the later phases
# are not run, the stack is back as found, the status is 1.
reset
: > "$W/hang.l2ping"
t0=$(date +%s)
run link-test.sh -a $PEER -P -c 5 -T 1
t1=$(date +%s)
expectStatus "peer gone during the counted run" 1 "$rc"
expectEq "ended within the limit, not after the hang" 1 "$((t1 - t0 < 10))"
expectIn "check fails" "$OUT" "check l2ping: 0 of 5 FAILED"
expectIn "failure line names the limit" "$OUT" "detail: l2ping did not finish within 1 s; peer gone or link stuck"
expectIn "timed out key" "$OUT" "l2pingTimedOut=1"
expectIn "closing line" "$OUT" "link-test: 2 of 3 checks ok"
expectNotIn "no sdp after the timeout" "$L" "sdpcontrol"
expectNotIn "no cycles after the timeout" "$OUT" "cycleUnderTraffic"
expectIn "l2ping ended by the limit" "$L" "l2ping: killed"
expectEq "stack stopped again" "service rpibt onestop" "$(tail -n 1 "$L")"

# The peer goes away before the pairing ping answers.
reset
rm -f "$W/timeout.log"
: > "$W/hang.l2ping"
run link-test.sh -a $PEER -c 5 -n 1 -T 1
expectStatus "peer gone during the pairing ping" 1 "$rc"
expectIn "pairing check fails" "$OUT" "check pairing: 0 of 1 FAILED"
expectIn "failure line names the limit" "$OUT" "detail: l2ping did not finish within 1 s; peer gone or link stuck"
expectNotIn "counted run not started" "$W/timeout.log" "-c 5"
expectIn "hcsecd stopped" "$L" "hcsecd: TERM"
expectEq "authentication off again" "hccontrol -n ubt8hci write_authentication_enable 0" "$(grep write_authentication_enable "$L" | tail -n 1)"
expectEq "stack stopped again" "service rpibt onestop" "$(tail -n 1 "$L")"

# Under timeout(1) the script refuses before it touches anything.
reset
echo timeout > "$W/out.ps"
run link-test.sh -a $PEER -c 2 -n 1
expectStatus "parent is timeout" 2 "$rc"
expectIn "says why" "$OUT" "do not run under timeout"
expectNotIn "nothing touched" "$L" "service"
reset
echo /usr/bin/timeout > "$W/out.ps"
run link-test.sh -a $PEER -c 2 -n 1 -P
expectStatus "parent is timeout, full path" 2 "$rc"
reset
: > "$W/fail.ps"
run link-test.sh -a $PEER -c 2 -n 1
expectStatus "ps unavailable: runs" 0 "$rc"

reset
printf '44 bytes from x seq_no=0 time=3.0 ms result=0\n44 bytes from x seq_no=1 time=0 ms result=0x4\n' > "$W/out.l2ping.-a.2"
run link-test.sh -a $PEER -c 5 -n 1
expectStatus "lost packets" 1 "$rc"
expectIn "l2ping check fails" "$OUT" "check l2ping: 1 of 5 FAILED"

reset
: > "$W/fail.sdpcontrol"
run link-test.sh -a $PEER -c 2 -n 1
expectStatus "sdpcontrol fails" 1 "$rc"
expectIn "sdp check fails" "$OUT" "check sdp: 0 of 1 FAILED"
expectIn "no records" "$OUT" "sdpRecords=0"
reset
printf 'nothing\n' > "$W/out.sdpcontrol"
run link-test.sh -a $PEER -c 2 -n 1
expectIn "no record in the answer" "$OUT" "check sdp: 0 of 1 FAILED"

reset
printf 'Args:\t{ dropsIn=2 dropsOut=5 }\n' > "$W/out.ngctl.msg"
run link-test.sh -a $PEER -c 2 -n 1
expectStatus "drops" 1 "$rc"
expectIn "dropsIn fails" "$OUT" "check dropsIn: 0 of 1 FAILED"
expectIn "detail names the count" "$OUT" "detail: dropsOut after the l2ping run: 5"
expectIn "cycle sums" "$OUT" "cycleDropsInSum=2 cycleDropsOutSum=5"

reset
: > "$W/fail.ngctl.msg"
run link-test.sh -a $PEER -c 2 -n 1
expectStatus "get_stat fails" 1 "$rc"
expectIn "counters before fail" "$OUT" "check countersBefore: 0 of 1 FAILED"
expectIn "drops fail without counters" "$OUT" "check dropsIn: 0 of 1 FAILED"
expectIn "no sums" "$OUT" "cycleDropsInSum=0"

# The reply as ngctl prints it on a board: counters at zero are left out.
reset
printf 'Args:\t{ bytesRecv=144 pcktsRecv=14 bytesSent=303 pcktsSent=11 }\n' > "$W/out.ngctl.msg"
run link-test.sh -a $PEER -c 2 -n 1
expectStatus "zero counters left out" 0 "$rc"
expectIn "absent drops are zero" "$OUT" "beforeDropsIn=0 beforeDropsOut=0"
reset
echo 'no such node' > "$W/out.ngctl.msg"
run link-test.sh -a $PEER -c 2 -n 1
expectStatus "reply without Args" 1 "$rc"
expectIn "no Args line fails the check" "$OUT" "check countersBefore: 0 of 1 FAILED"

reset
: > "$W/fail.hccontrol.read_bd_addr"
run link-test.sh -a $PEER -c 2 -n 2
expectStatus "read fails after a restart" 1 "$rc"
expectIn "cycles fail" "$OUT" "check cycleUnderTraffic: 0 of 2 FAILED"

reset
printf 'BD_ADDR: \n' > "$W/out.hccontrol.read_bd_addr"
run link-test.sh -a $PEER -c 2 -n 1
expectStatus "answer without an address" 1 "$rc"

# Refusals and usage.
reset
: > "$W/hcsecd.running"
run link-test.sh -a $PEER
expectStatus "hcsecd already running" 2 "$rc"
expectIn "says so" "$OUT" "hcsecd is already running"
expectNotIn "nothing started" "$L" "onestart"

reset
run link-test.sh
expectStatus "no peer" 2 "$rc"
expectIn "usage text" "$OUT" "usage: link-test.sh -a peer"
for bad in "-a nonsense" "-a $PEER -c 0" "-a $PEER -n x" "-a $PEER -T 0" "-a $PEER -T x" "-a $PEER extra" "-x" "-P"; do
	reset
	run link-test.sh $bad
	expectStatus "bad argument: $bad" 2 "$rc"
done

reset
TESTTMP=$W/nonexistent
run link-test.sh -a $PEER
expectStatus "no work directory" 2 "$rc"

mkdir -p "$W/lone"
cp "$REPO/tools/link-test.sh" "$W/lone/"
run "$W/lone/link-test.sh" -a $PEER 
expectStatus "no library" 2 "$rc"

# A signal during the pairing ping: the hanging l2ping is killed by the
# script itself (not left to end on its own), hcsecd stopped, stack back as
# found, 130.
reset
: > "$W/hang.l2ping"
runBg link-test.sh -a $PEER
waitFor "$W/hang.pid"
kill -TERM "$(cat "$W/script.pid")"
wait "$SPID"
expectStatus "TERM during the pairing ping" 130 "$?"
expectIn "pairing l2ping killed by the script" "$L" "l2ping: killed"
expectIn "hcsecd stopped" "$L" "hcsecd: TERM"
expectIn "sdpd stopped" "$L" "sdpd: TERM"
expectEq "authentication off after TERM" "hccontrol -n ubt8hci write_authentication_enable 0" "$(grep write_authentication_enable "$L" | tail -n 1)"
expectEq "stack stopped again" "service rpibt onestop" "$(tail -n 1 "$L")"

# HUP during the counted l2ping of a run without pairing (INT takes the same
# trap; a shell started in the background ignores INT, so it is not sent here).
reset
: > "$W/hang.l2ping"
runBg link-test.sh -a $PEER -P
waitFor "$W/hang.pid"
kill -HUP "$(cat "$W/script.pid")"
wait "$SPID"
expectStatus "HUP during the counted l2ping" 130 "$?"
expectIn "counted l2ping killed by the script" "$L" "l2ping: killed"
expectNotIn "no sdp after the signal" "$L" "sdpcontrol"
expectEq "stack stopped again after HUP" "service rpibt onestop" "$(tail -n 1 "$L")"

finish
