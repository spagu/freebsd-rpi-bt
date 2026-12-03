#!/bin/sh
# SPDX-License-Identifier: BSD-2-Clause
#
# Copyright (c) 2026 The freebsd-rpi-bt authors
#
# tools/radio-test.sh with stub commands (radio-stubs.sh): order of steps
# per stage, arguments from every variable, the summary line read from the
# -q key=value output of the stubs, refusals, -k, MISMATCH, signals.  Failing steps and the log
# written ahead of each step are in test_radio_test_fail.sh.
#   sh tests/sh/test_radio_test.sh

NAME=radio-test
. "$(dirname "$0")/lib.sh"
mktmp
. "$(dirname "$0")/radio-stubs.sh"

P="rpibtpower -f /dev/gpioc0 -p 42"
FWD=/usr/local/share/rpibt/firmware
PROBE="rpibtprobe -d /dev/cuau0 -s 115200 -q"
FW="rpibtfw -d /dev/cuau0 -s 115200 -D $FWD -S auto -q"
ATT="rpibtattach -d /dev/cuau0 -s 115200 -n ubt8 -p $PIDF"
lines() { printf '%s\n' "$@"; }
calls() { grep -v '^sync\|^sysctl' "$LOG"; }
summaryOf() { grep "^cycle $1:" "$OUT"; }

# One cycle per stage: the steps of each stage include the earlier ones.
reset
run -s power
expectStatus "stage power" 0 "$rc"
expectEq "power: cycle, read back, off" "$(lines "$P cycle" "$P status" "$P off")" "$(calls)"
expectEq "power: summary" "cycle 1: stage=power result=ok version=-/- addr=- time_ms=- rx=- tx=- errors=-" "$(summaryOf 1)"
expectIn "power: final line" "$OUT" "radio-test: 1 of 1 cycles ok"

reset
run -s probe
expectEq "probe: steps" "$(lines "$P cycle" "$P status" "$PROBE" "$P off")" "$(calls)"
expectEq "probe: summary parsed from rpibtprobe" "cycle 1: stage=probe result=ok version=0x2209/- addr=43:43:b0:12:34:56 time_ms=- rx=- tx=- errors=-" "$(summaryOf 1)"

reset
run -s patch
expectEq "patch: steps" "$(lines "$P cycle" "$P status" "$PROBE" "$FW" "$P off")" "$(calls)"
expectEq "patch: summary parsed from rpibtfw" "cycle 1: stage=patch result=ok version=0x2209/0x4106 addr=b8:27:eb:12:34:56 time_ms=612 rx=- tx=- errors=-" "$(summaryOf 1)"

reset
run -s attach
expectStatus "stage attach" 0 "$rc"
expectEq "attach: steps, undone in reverse, checked" "$(lines "$P cycle" "$P status" "$PROBE" \
    "$FW" "kldstat -q -m ng_h4" "kldload ng_h4" "$ATT" \
    "ngctl info ubt8:" "ngctl msg ubt8: get_stat" "rpibtattach: SIGTERM" "$P off" \
    "kldunload ng_h4" "ngctl list" "kldstat -q -m ng_h4")" "$(calls)"
expectEq "attach: summary with the counters" "cycle 1: stage=attach result=ok version=0x2209/0x4106 addr=b8:27:eb:12:34:56 time_ms=612 rx=10 tx=10 errors=0" "$(summaryOf 1)"
expectEq "attach: node and module gone" "no" "$([ -e "$WORK/node" ] || [ -e "$WORK/loaded" ] || [ -e "$PIDF" ] || echo no)"

reset
run
expectStatus "default stage stack" 0 "$rc"
expectEq "stack: steps, undone in reverse" "$(lines "$P cycle" "$P status" "$PROBE" \
    "$FW" "kldstat -q -m ng_h4" "kldload ng_h4" "$ATT" \
    "ngctl info ubt8:" "ngctl msg ubt8: get_stat" "service bluetooth onestart ubt8" \
    "hccontrol -n ubt8hci read_bd_addr" "hccontrol -n ubt8hci read_local_version_information" \
    "ngctl msg ubt8: get_stat" "service bluetooth onestop ubt8" "rpibtattach: SIGTERM" \
    "$P off" "kldunload ng_h4" "ngctl list" "kldstat -q -m ng_h4")" "$(calls)"
expectEq "stack: summary, second counter read wins" "cycle 1: stage=stack result=ok version=0x2209/0x4106 addr=b8:27:eb:12:34:56 time_ms=612 rx=20 tx=20 errors=0" "$(summaryOf 1)"
expectIn "start line: every setting" "$OUT" "radio-test: tty=/dev/cuau0 speed=115200 gpio=/dev/gpioc0 power_pin=42 power_flags='' rts_pin=none rts_gpio=/dev/gpioc0 firmware=$FWD bdaddr=board node=ubt8 bindir=$BIN stage=stack cycles=1 keep=0 kernel=$(uname -r) module=ng_h4"
expectIn "start line names the log" "$OUT" "radio-test: log $RLOG"
expectIn "log holds the summary" "$RLOG" "cycle 1: stage=stack result=ok"

# Error counters are summed.
reset
printf 'Args:\t{ bytesRecv=1 pcktsRecv=3 bytesSent=2 pcktsSent=4 badIndicator=1 oversize=2 skipped=3 idleResets=4 dropsIn=5 dropsOut=6 errorsOut=7 }\n' > "$WORK/out.ngctl.1"
run -s attach
expectIn "errors is the sum of the seven counters" "$OUT" "rx=3 tx=4 errors=28"

# The reply as ngctl prints it on a board: counters at zero are left out.
reset
printf 'Args:\t{ bytesRecv=144 pcktsRecv=14 bytesSent=303 pcktsSent=11 }\n' > "$WORK/out.ngctl.1"
run -s attach
expectIn "absent counters are zero" "$OUT" "rx=14 tx=11 errors=0"

# Every variable ends up in the arguments.
reset
: > "$WORK/ng_h4.ko"
setenv TTY /dev/cuau1; setenv SPEED 921600; setenv GPIO_DEVICE /dev/gpioc1
setenv POWER_PIN 0; setenv POWER_FLAGS "-H -I"; setenv RTS_PIN 14
setenv RTS_GPIO_DEVICE /dev/gpioc2; setenv FIRMWARE_FILE /fw/x.hcd
setenv BDADDR b8:27:eb:00:00:01; setenv NODE ubt3; setenv MODULE "$WORK/ng_h4.ko"
run
expectStatus "all variables" 0 "$rc"
PW="rpibtpower -f /dev/gpioc1 -p 0 -H -I -R /dev/gpioc2 -r 14"
expectEq "all variables: arguments" "$(lines "$PW cycle" "$PW status" \
    "rpibtprobe -d /dev/cuau1 -s 921600 -q" \
    "rpibtfw -d /dev/cuau1 -s 921600 -f /fw/x.hcd -a b8:27:eb:00:00:01 -q" \
    "kldstat -q -m ng_h4" "kldload $WORK/ng_h4.ko" \
    "rpibtattach -d /dev/cuau1 -s 921600 -n ubt3 -p $PIDF" "ngctl info ubt3:" \
    "ngctl msg ubt3: get_stat" "service bluetooth onestart ubt3" \
    "hccontrol -n ubt3hci read_bd_addr" "hccontrol -n ubt3hci read_local_version_information" \
    "ngctl msg ubt3: get_stat" "service bluetooth onestop ubt3" "rpibtattach: SIGTERM" \
    "$PW off" "kldunload ng_h4" "ngctl list" "kldstat -q -m ng_h4")" "$(calls)"
expectIn "start line shows the changed settings" "$OUT" "power_flags='-H -I' rts_pin=14 rts_gpio=/dev/gpioc2 firmware=/fw/x.hcd bdaddr=b8:27:eb:00:00:01 node=ubt3"

reset
setenv POWER_PIN ""; setenv FIRMWARE_DIR /d
run -s patch
expectNotIn "no power pin: no rpibtpower" "$LOG" rpibtpower
expectIn "firmware dir" "$LOG" "-D /d -S auto -q"
expectStatus "no power pin" 0 "$rc"
reset
setenv BDADDR b8:27:eb:12:34:56
run -s patch
expectNotIn "fixed address: no -S" "$LOG" " -S "
expectStatus "fixed address" 0 "$rc"

# Console and rc.d refusals come before anything is touched.
reset
echo "ttyu0,ttyv0" > "$WORK/console"
run
expectStatus "console refusal" 2 "$rc"
expectIn "console refusal says why" "$OUT" "is the system console"
expectEq "console refusal touched nothing" "" "$(calls)"
expectEq "console refusal wrote no log" "no" "$([ -e "$RLOG" ] || echo no)"
reset
echo "ttyv0,/ttyu0" > "$WORK/console"
run -s power
expectStatus "console listed after the slash is not in use" 0 "$rc"
reset
echo "ttyu0,ttyv0" > "$WORK/console"
setenv ALLOW_CONSOLE 1
run -s power
expectStatus "console override" 0 "$rc"
reset
echo "ttyu0,ttyv0" > "$WORK/console"
setenv TTY /dev/cuau1
run -s power
expectStatus "another tty than the console" 0 "$rc"
reset
echo "ttyu0,ttyv0" > "$WORK/console"
setenv TTY /dev/ttyu0
run -s power
expectStatus "console named as ttyu0" 2 "$rc"

# Both libraries must sit beside the script.
for lib in bt-test-lib.sh radio-test-lib.sh; do
	mkdir -p "$WORK/lone.$lib"
	cp "$REPO/tools/radio-test.sh" "$REPO/tools/bt-test-lib.sh" "$REPO/tools/radio-test-lib.sh" "$WORK/lone.$lib/"
	rm "$WORK/lone.$lib/$lib"
	runScript "$WORK/lone.$lib/radio-test.sh"
	expectStatus "$lib missing" 2 "$rc"
	expectIn "$lib missing says so" "$OUT" "$lib not found"
done

# Without RPIBT_BINDIR: the programs beside the script, else /usr/local/sbin.
mkdir -p "$WORK/beside"
cp "$REPO/tools/radio-test.sh" "$REPO/tools/bt-test-lib.sh" "$REPO/tools/radio-test-lib.sh" "$WORK/beside/"
reset; setenv PIDFILE "$PIDF"
runScript "$WORK/beside/radio-test.sh" -s power -l "$RLOG"
expectIn "no bindir, none beside: /usr/local/sbin" "$OUT" "bindir=/usr/local/sbin "
cp "$BIN/rpibtprobe" "$WORK/beside/"
reset; setenv PIDFILE "$PIDF"
runScript "$WORK/beside/radio-test.sh" -s power -l "$RLOG"
expectIn "no bindir, programs beside: the script's directory" "$OUT" "bindir=$WORK/beside "

reset
sleep 30 & alive=$!
echo "$alive" > "$PIDF"
run
kill "$alive"
expectStatus "rc.d running" 2 "$rc"
expectIn "rc.d refusal says so" "$OUT" "running from rc.d"
expectEq "rc.d refusal touched nothing" "" "$(calls)"
reset
sh -c 'echo $$' > "$PIDF"
run -s power
expectStatus "stale pid file does not refuse" 0 "$rc"

# Usage errors.
for bad in "-s nostage" "-n 0" "-n x" "-z"; do
	reset
	run $bad
	expectStatus "usage: $bad" 2 "$rc"
	expectEq "usage: $bad touched nothing" "" "$(calls)"
done

# -k keeps the module; two cycles load it once.
reset
run -k -n 2
expectStatus "-k, 2 cycles" 0 "$rc"
expectEq "-k: loaded once" 1 "$(grep -c '^kldload' "$LOG")"
expectEq "-k: never unloaded" 0 "$(grep -c '^kldunload' "$LOG")"
expectEq "-k: module still loaded" yes "$([ -e "$WORK/loaded" ] && echo yes)"
expectIn "-k: both cycles ok" "$OUT" "radio-test: 2 of 2 cycles ok"
expectIn "-k shown" "$OUT" "keep=1"

# The same version and address in every cycle; a change is flagged.
reset
run -n 3 -s patch
expectNotIn "same radio every cycle: no MISMATCH" "$OUT" MISMATCH
expectIn "3 of 3" "$OUT" "radio-test: 3 of 3 cycles ok"
reset
sed 's/12:34:56/ff:ff:ff/' > "$WORK/out.rpibtfw.2" <<'FW2'
result=ok
lmpSubversionBefore=0x2209
hciRevisionBefore=0x2209
lmpSubversionAfter=0x4106
hciRevisionAfter=0x4106
recordsSent=174
address=b8:27:eb:12:34:56
timeMs=600
FW2
run -n 3 -s patch
expectIn "address change flagged" "$OUT" "cycle 2: stage=patch result=FAILED:mismatch version=0x2209/0x4106 addr=b8:27:eb:ff:ff:ff time_ms=600 rx=- tx=- errors=- MISMATCH"
expectEq "cycle 3 compares with cycle 1" "cycle 3: stage=patch result=ok version=0x2209/0x4106 addr=b8:27:eb:12:34:56 time_ms=612 rx=- tx=- errors=-" "$(summaryOf 3)"
expectIn "2 of 3" "$OUT" "radio-test: 2 of 3 cycles ok"
expectStatus "mismatch fails the run" 1 "$rc"
reset
printf 'result=ok\nlmpSubversionBefore=0x2209\nlmpSubversionAfter=0x4107\naddress=b8:27:eb:12:34:56\ntimeMs=5\n' > "$WORK/out.rpibtfw.2"
run -n 2 -s patch
expectIn "version change flagged" "$OUT" "version=0x2209/0x4107 addr=b8:27:eb:12:34:56 time_ms=5 rx=- tx=- errors=- MISMATCH"

# Only the -q key=value lines are read: prose, or a key that is only a
# prefix of the line, gives nothing.
reset
printf 'version before: lmp subversion 0x2209, hci revision 0x2209\nversion after:  lmp subversion 0x4106, hci revision 0x4106\naddress: b8:27:eb:12:34:56\ntime: 612 ms\n' > "$WORK/out.rpibtfw"
printf 'lmp:        version 6 subversion 0x2209\naddress:    43:43:B0:12:34:56\nxaddress=ff:ff:ff:ff:ff:ff\n' > "$WORK/out.rpibtprobe"
run -s patch
expectEq "prose is not parsed" "cycle 1: stage=patch result=ok version=-/- addr=- time_ms=- rx=- tx=- errors=-" "$(summaryOf 1)"

# INT, TERM and HUP undo the current cycle and power the radio off.
for sig in TERM INT HUP; do
	reset
	echo $sig > "$WORK/signal.service.onestart"
	run -n 3
	expectStatus "$sig: exit status" 1 "$rc"
	expectEq "$sig: undone in reverse, radio off" "$(lines "service bluetooth onestart ubt8" \
	    "service bluetooth onestop ubt8" "rpibtattach: SIGTERM" "$P off" "kldunload ng_h4")" \
	    "$(calls | sed -n '/onestart/,$p')"
	expectIn "$sig: summary names it" "$OUT" "cycle 1: stage=attach result=FAILED:interrupted"
	expectIn "$sig: final line" "$OUT" "radio-test: 0 of 3 cycles ok"
	expectEq "$sig: no further cycle" 1 "$(grep -c '^rpibtprobe' "$LOG")"
done
finish
