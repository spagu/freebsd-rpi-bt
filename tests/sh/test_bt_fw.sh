#!/bin/sh
# SPDX-License-Identifier: BSD-2-Clause
#
# Copyright (c) 2026 The freebsd-rpi-bt authors
#
# tools/fw-test.sh with stub commands (bt-stubs.sh): steps and their order,
# arguments from options and variables, the summary, failing programs,
# refusals, masking, the power-off on exit and on a signal.
#   sh tests/sh/test_bt_fw.sh

NAME=fw-test
. "$(dirname "$0")/lib.sh"
mktmp
W=$WORK
L=$W/log
. "$(dirname "$0")/bt-stubs.sh"
export RPIBT_BINDIR=$BIN

P="rpibtpower -f /dev/gpioc0 -p 42"
FWD=/usr/local/share/rpibt/firmware
PROBE="rpibtprobe -q -d /dev/cuau0 -s 115200"
FW="rpibtfw -q -d /dev/cuau0 -s 115200 -S auto -D $FWD"
cycleLine="result=ok before=0x2209 after=0x4106 patch=BCM43430A1.hcd addr=b8:27:eb:xx:xx:xx records=174"

reset
run fw-test.sh
expectStatus "one cycle" 0 "$rc"
expectEq "steps in order, power off again at exit" "$(lines "sysctl -n kern.console" \
    "service rpibt onestatus" "$P cycle" "$PROBE" "$FW" "$P off" "$P off")" "$(calls)"
expectIn "cycle line, address masked" "$OUT" "cycle 1: $cycleLine timeMs=601"
expectIn "probe check" "$OUT" "check probe: 1 of 1 ok"
expectIn "patch check" "$OUT" "check patch: 1 of 1 ok"
expectIn "consistent check" "$OUT" "check consistent: 1 of 1 ok"
expectIn "closing line" "$OUT" "fw-test: 3 of 3 checks ok"
expectEq "summary" "summary: name=fw-test checksOk=3 checksTotal=3 probe=1/1 patch=1/1 consistent=1/1 probeResetRetries=0 lmpSubversionBefore=0x2209 lmpSubversionAfter=0x4106 patch=BCM43430A1.hcd address=b8:27:eb:xx:xx:xx timeMsMin=601 timeMsMax=601 timeMsAvg=601" "$(summaryLine)"
expectNotIn "no unmasked address" "$OUT" "12:34:56"

reset
run fw-test.sh -n 3
expectStatus "three cycles" 0 "$rc"
expectEq "cycles run" 3 "$(grep -c '^cycle ' "$OUT")"
expectIn "times differ, cycles still consistent" "$OUT" "check consistent: 3 of 3 ok"
expectIn "time keys" "$OUT" "timeMsMin=601 timeMsMax=603 timeMsAvg=602"

reset
run fw-test.sh -A
expectIn "-A shows the address" "$OUT" "addr=b8:27:eb:12:34:56"

reset
run fw-test.sh -d /dev/cuau1 -s 921600 -f /x/BCM.hcd -a 11:22:33:44:55:66
expectEq "options reach the programs" "$(lines "sysctl -n kern.console" \
    "service rpibt onestatus" "$P cycle" "rpibtprobe -q -d /dev/cuau1 -s 921600" \
    "rpibtfw -q -d /dev/cuau1 -s 921600 -S auto -f /x/BCM.hcd -a 11:22:33:44:55:66" "$P off" "$P off")" "$(calls)"

reset
run fw-test.sh -d /dev/cuau1 -r 31
expectEq "-r: the RTS pin goes to every power call" "$(lines "sysctl -n kern.console" \
    "service rpibt onestatus" "$P -R /dev/gpioc0 -r 31 cycle" "rpibtprobe -q -d /dev/cuau1 -s 115200" \
    "rpibtfw -q -d /dev/cuau1 -s 115200 -S auto -D $FWD" "$P -R /dev/gpioc0 -r 31 off" \
    "$P -R /dev/gpioc0 -r 31 off")" "$(calls)"
reset
export RPIBT_RTS_PIN=31 RPIBT_RTS_GPIO_DEVICE=/dev/gpioc1 RPIBT_POWER_FLAGS=-H; run fw-test.sh; unset RPIBT_RTS_PIN RPIBT_RTS_GPIO_DEVICE RPIBT_POWER_FLAGS
expectIn "RTS variables, after the power flags" "$L" "$P -H -R /dev/gpioc1 -r 31 cycle"

reset
run fw-test.sh -D /d
expectIn "-D names the directory" "$L" "-S auto -D /d"

# Without RPIBT_BINDIR the programs come from the script's own directory
# when rpibtprobe is there, else from /usr/local/sbin.
reset
unset RPIBT_BINDIR
mkdir -p "$W/own"
cp "$REPO/tools/fw-test.sh" "$REPO/tools/bt-test-lib.sh" "$W/own/"
for c in rpibtprobe rpibtfw rpibtpower; do ln -s "$BIN/$c" "$W/own/$c"; done
run "$W/own/fw-test.sh"
expectStatus "programs next to the script" 0 "$rc"
expectIn "stub reached" "$L" "rpibtfw -q"
reset
run fw-test.sh
expectStatus "programs in /usr/local/sbin: not here" 1 "$rc"
expectIn "probe fails" "$OUT" "check probe: 0 of 1 FAILED"
export RPIBT_BINDIR=$BIN

reset
export RPIBT_POWER_PIN= RPIBT_FIRMWARE_DIR=/fw RPIBT_BDADDR=aa:bb:cc:dd:ee:ff RPIBT_TTY=/dev/cuau2 RPIBT_SPEED=460800; run fw-test.sh; unset RPIBT_POWER_PIN RPIBT_FIRMWARE_DIR RPIBT_BDADDR RPIBT_TTY RPIBT_SPEED
expectEq "no power pin: no power calls; variables used" "$(lines "sysctl -n kern.console" \
    "service rpibt onestatus" "rpibtprobe -q -d /dev/cuau2 -s 460800" \
    "rpibtfw -q -d /dev/cuau2 -s 460800 -S auto -D /fw -a aa:bb:cc:dd:ee:ff")" "$(calls)"

reset
export RPIBT_FIRMWARE_FILE=/f.hcd RPIBT_POWER_PIN=0 RPIBT_POWER_FLAGS="-H -I" RPIBT_GPIO_DEVICE=/dev/gpioc1; run fw-test.sh; unset RPIBT_FIRMWARE_FILE RPIBT_POWER_PIN RPIBT_POWER_FLAGS RPIBT_GPIO_DEVICE
expectIn "file variable, Pi 4 power flags" "$L" "rpibtpower -f /dev/gpioc1 -p 0 -H -I cycle"
expectIn "firmware file instead of directory" "$L" "-S auto -f /f.hcd"

# A failing patch load is a result; the radio is still powered off.
reset
printf 'result=failed\nstage=patch\nrecord=7\nerror=timeout\n' > "$W/out.rpibtfw"
run fw-test.sh
expectStatus "failed patch" 1 "$rc"
expectIn "patch check fails" "$OUT" "check patch: 0 of 1 FAILED"
expectIn "cycle line shows the failure" "$OUT" "cycle 1: result=failed before="
expectIn "no time keys" "$OUT" "timeMs=-"
expectNotIn "no time summary" "$OUT" "timeMsMin"
expectEq "power off after the failure" "$P off" "$(grep "^rpibtpower.* off" "$L" | head -n 1)"

# The first Reset unanswered, the second answered: ok, and counted.
reset
printf 'resetTries=2\nreset=ok\nlmpSubversion=0x2209\npatch=BCM43430A1.hcd\n' > "$W/out.rpibtprobe.-q.2"
run fw-test.sh -n 3
expectStatus "a retried Reset passes" 0 "$rc"
expectIn "probe check" "$OUT" "check probe: 3 of 3 ok"
expectIn "retries counted" "$OUT" "probeResetRetries=1 "

reset
printf 'reset=failed\nversion=failed\n' > "$W/out.rpibtprobe"
run fw-test.sh
expectStatus "failed probe" 1 "$rc"
expectIn "probe check fails" "$OUT" "check probe: 0 of 1 FAILED"

# Cycles that disagree.
reset
printf 'result=ok\nlmpSubversionBefore=0x2209\nlmpSubversionAfter=0x4106\nrecordsSent=174\naddress=b8:27:eb:99:99:99\ntimeMs=500\n' > "$W/out.rpibtfw.-q.2"
run fw-test.sh -n 2
expectStatus "address differs between cycles" 1 "$rc"
expectIn "consistent fails" "$OUT" "check consistent: 1 of 2 FAILED"

# Refusals before anything is touched.
reset
echo ttyu0,ttyv0 > "$W/sysctl.kern.console"
run fw-test.sh
expectStatus "tty is the console" 2 "$rc"
expectIn "says so" "$OUT" "is the system console"
expectNotIn "nothing touched" "$L" "rpibtpower"
reset
echo ttyu0,ttyv0 > "$W/sysctl.kern.console"
export RPIBT_ALLOW_CONSOLE=1; run fw-test.sh; unset RPIBT_ALLOW_CONSOLE
expectStatus "RPIBT_ALLOW_CONSOLE overrides" 0 "$rc"
reset
echo ttyv0/ttyu0 > "$W/sysctl.kern.console"
run fw-test.sh -d /dev/ttyu0
expectStatus "console listed after the slash is not in use" 0 "$rc"

reset
: > "$W/up"
run fw-test.sh
expectStatus "rpibt running" 2 "$rc"
expectIn "says so" "$OUT" "rpibt is running"
expectNotIn "nothing touched" "$L" "rpibtpower"

reset
run fw-test.sh -x
expectStatus "bad option" 2 "$rc"
expectIn "usage text" "$OUT" "usage: fw-test.sh"
for bad in "-n 0" "-n x" "-s 0" "-r x" "extra"; do
	reset
	run fw-test.sh $bad
	expectStatus "bad argument: $bad" 2 "$rc"
done

# A signal during the patch load: the radio is powered off, status 130.
reset
: > "$W/hang.rpibtfw"
runBg fw-test.sh
waitFor "$W/hang.pid"
kill -TERM "$(cat "$W/script.pid")"
kill "$(cat "$W/hang.pid")"
wait "$SPID"
expectStatus "TERM during the load" 130 "$?"
expectEq "powered off after the signal" "$P off" "$(tail -n 1 "$L")"

# The library must sit next to the script.
mkdir -p "$W/lone"
cp "$REPO/tools/fw-test.sh" "$W/lone/"
run "$W/lone/fw-test.sh" 
expectStatus "no library" 2 "$rc"
expectIn "says so" "$W/out" "bt-test-lib.sh not found"

# A work directory that cannot be made.
reset
TESTTMP=$W/nonexistent
run fw-test.sh
expectStatus "no work directory" 2 "$rc"

finish
