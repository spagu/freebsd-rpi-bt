#!/bin/sh
# SPDX-License-Identifier: BSD-2-Clause
#
# Copyright (c) 2026 The freebsd-rpi-bt authors
#
# tools/stack-test.sh (and the shared tools/bt-test-lib.sh) with stub
# commands (bt-stubs.sh): reads, counters, stop/start cycles, state restored
# at exit, node and service names, failures, inquiry, usage.
#   sh tests/sh/test_bt_stack.sh

NAME=stack-test
. "$(dirname "$0")/lib.sh"
mktmp
W=$WORK
L=$W/log
. "$(dirname "$0")/bt-stubs.sh"

count() { grep -c -- "$1" "$L"; }

reset
run stack-test.sh
expectStatus "defaults" 0 "$rc"
expectIn "start" "$OUT" "check start: 1 of 1 ok"
expectIn "reads" "$OUT" "check readBdAddr: 10 of 10 ok"
expectIn "stable address" "$OUT" "check addressStable: 10 of 10 ok"
expectIn "counters" "$OUT" "check counters: 1 of 1 ok"
expectIn "node gone after every stop" "$OUT" "check stopClean: 10 of 10 ok"
expectIn "cycles" "$OUT" "check cycle: 10 of 10 ok"
expectIn "counters after" "$OUT" "check countersAfter: 1 of 1 ok"
expectIn "closing line" "$OUT" "stack-test: 7 of 7 checks ok"
expectEq "summary" "summary: name=stack-test checksOk=7 checksTotal=7 start=1/1 readBdAddr=10/10 addressStable=10/10 address=b8:27:eb:xx:xx:xx beforeRx=10 beforeTx=10 beforeDropsIn=0 beforeDropsOut=0 beforeErrors=0 counters=1/1 stopClean=10/10 cycle=10/10 afterRx=20 afterTx=20 afterDropsIn=0 afterDropsOut=0 afterErrors=0 countersAfter=1/1" "$(summaryLine)"
expectEq "reads and starts" "20 11 11" "$(count 'read_bd_addr') $(count 'onestart') $(count 'onestop')"
expectEq "stack stopped again (it was down)" "service rpibt onestop" "$(tail -n 1 "$L")"
expectNotIn "address masked" "$OUT" "12:34:56"

reset
: > "$W/up"
run stack-test.sh -n 2 -r 3 -A
expectStatus "stack was running" 0 "$rc"
expectIn "reads with -r" "$OUT" "check readBdAddr: 3 of 3 ok"
expectIn "-A shows the address" "$OUT" "address=b8:27:eb:12:34:56"
expectEq "stack running again (it was up)" yes "$([ -e "$W/up" ] && echo yes)"

reset
export RPIBT_SERVICE=other; run stack-test.sh -N ubt3 -n 1 -r 1; unset RPIBT_SERVICE
expectStatus "other node and service" 0 "$rc"
expectIn "service name from the variable" "$L" "service other onestart"
expectIn "node of -N" "$L" "hccontrol -n ubt3hci read_bd_addr"
expectIn "counters of that node" "$L" "ngctl msg ubt3: get_stat"

reset
: > "$W/fail.service.onestart"
run stack-test.sh -n 1 -r 1
expectStatus "start fails" 1 "$rc"
expectIn "start check fails" "$OUT" "check start: 0 of 1 FAILED"
expectIn "detail" "$OUT" "detail: service rpibt onestart did not leave it running"

reset
printf 'Status: Command disallowed [0c]\n' > "$W/out.hccontrol.read_bd_addr"
run stack-test.sh -n 1 -r 2
expectStatus "HCI error status" 1 "$rc"
expectIn "reads fail" "$OUT" "check readBdAddr: 0 of 2 FAILED"
expectIn "cycle fails" "$OUT" "check cycle: 0 of 1 FAILED"

reset
: > "$W/fail.hccontrol.read_bd_addr"
run stack-test.sh -n 1 -r 1
expectStatus "hccontrol exits non-zero" 1 "$rc"

reset
printf 'BD_ADDR: \n' > "$W/out.hccontrol.read_bd_addr"
run stack-test.sh -n 1 -r 1
expectStatus "no address in the answer" 1 "$rc"

reset
printf 'BD_ADDR: b8:27:eb:99:99:99\n' > "$W/out.hccontrol.read_bd_addr.2"
run stack-test.sh -n 1 -r 3
expectStatus "address changes" 1 "$rc"
expectIn "stable check fails" "$OUT" "check addressStable: 2 of 3 FAILED"

reset
: > "$W/out.ngctl.info"
run stack-test.sh -n 2 -r 1
expectStatus "node survives onestop" 1 "$rc"
expectIn "clean check fails" "$OUT" "check stopClean: 0 of 2 FAILED"

reset
: > "$W/fail.ngctl.msg"
run stack-test.sh -n 1 -r 1
expectStatus "get_stat fails" 1 "$rc"
expectIn "counters check fails" "$OUT" "check counters: 0 of 1 FAILED"
expectIn "key says failed" "$OUT" "beforeStat=failed"

reset
printf 'Args:\t{ badIndicator=1 oversize=2 skipped=0 idleResets=0 dropsIn=3 dropsOut=0 errorsOut=4 }\n' > "$W/out.ngctl.msg"
run stack-test.sh -n 1 -r 1
expectIn "error counters summed" "$OUT" "beforeErrors=7"

# The reply as ngctl prints it on a board: counters at zero are left out.
reset
printf 'Rec'"'"'d response "get_stat" (1) from "[e5]:":\nArgs:\t{ bytesRecv=144 pcktsRecv=14 bytesSent=303 pcktsSent=11 }\n' > "$W/out.ngctl.msg"
run stack-test.sh -n 1 -r 1
expectStatus "zero counters left out" 0 "$rc"
expectIn "absent counters are zero" "$OUT" "beforeRx=14 beforeTx=11 beforeDropsIn=0 beforeDropsOut=0 beforeErrors=0"
reset
printf 'Args:\t{}\n' > "$W/out.ngctl.msg"
run stack-test.sh -n 1 -r 1
expectIn "every counter at zero" "$OUT" "beforeRx=0 beforeTx=0 beforeDropsIn=0 beforeDropsOut=0 beforeErrors=0"
reset
echo 'ngctl: send msg: No such file or directory' > "$W/out.ngctl.msg"
run stack-test.sh -n 1 -r 1
expectStatus "reply without Args" 1 "$rc"
expectIn "no Args line fails the check" "$OUT" "check counters: 0 of 1 FAILED"

reset
run stack-test.sh -n 1 -r 1 -I
expectStatus "inquiry" 0 "$rc"
expectIn "inquiry check" "$OUT" "check inquiry: 1 of 1 ok"
expectIn "responses counted" "$OUT" "inquiryResponses=1"
expectIn "inquiry ran" "$L" "hccontrol -n ubt8hci inquiry"
reset
: > "$W/fail.hccontrol.inquiry"
run stack-test.sh -n 1 -r 1 -I
expectStatus "inquiry fails" 1 "$rc"
expectIn "inquiry check fails" "$OUT" "check inquiry: 0 of 1 FAILED"

reset
run stack-test.sh -x
expectStatus "bad option" 2 "$rc"
expectIn "usage text" "$OUT" "usage: stack-test.sh"
for bad in "-n 0" "-r x" "extra"; do
	reset
	run stack-test.sh $bad
	expectStatus "bad argument: $bad" 2 "$rc"
done

mkdir -p "$W/lone"
cp "$REPO/tools/stack-test.sh" "$W/lone/"
run "$W/lone/stack-test.sh" 
expectStatus "no library" 2 "$rc"

reset
TESTTMP=$W/nonexistent
run stack-test.sh
expectStatus "no work directory" 2 "$rc"

# Library helpers that the scripts reach only in part.
reset
. "$REPO/tools/bt-test-lib.sh"
expectEq "btRatio" "50 - -" "$(btRatio 5 10) $(btRatio - 10) $(btRatio 5 0)"
btNumber 12 && n1=ok
btNumber 0 || n2=ok
btNumber 1x || n3=ok
btNumber '' || n4=ok
expectEq "btNumber" "ok ok ok ok" "$n1 $n2 $n3 $n4"
expectEq "btKv" "b" "$(btKv a 'x=1
a=b
a=c')"
expectEq "btMedian odd, unsorted, as given" "2.0" "$(btMedian 3.0 1.0 2.0)"
expectEq "btMedian ignores -" "5" "$(btMedian - 5 -)"
expectEq "btMedian even" "2.5" "$(btMedian 4 1 2 3)"
expectEq "btMedian none" "- -" "$(btMedian) $(btMedian - -)"
unset TESTTMP
btUnmask=0
expectEq "btMask" "b8:27:eb:xx:xx:xx 1:2:3" "$(printf 'b8:27:eb:12:34:56 1:2:3\n' | btMask)"
btUnmask=1
expectEq "btMask -A" "b8:27:eb:12:34:56" "$(printf 'b8:27:eb:12:34:56\n' | btMask)"

finish
