#!/bin/sh
# SPDX-License-Identifier: BSD-2-Clause
#
# Copyright (c) 2026 The freebsd-rpi-bt authors
#
# rc.d/rpibt under a fake rc.subr.  The script is copied and its one
# ". /etc/rc.subr" line points at the fake (rc.d/rpibt itself is not
# changed).  rpibtpower, rpibtfw, rpibtattach, service, ngctl, sysctl, stty
# and kenv are stubs that log their arguments; a file fail.<cmd>[.<arg>] in the
# work directory makes a stub fail.  Everything goes into one ordered log,
# except "sysctl -n OID": it prints the file oid.OID, fails without one,
# and is logged to $WORK/reads.
#   sh tests/sh/test_rcd.sh

NAME=rc.d/rpibt
. "$(dirname "$0")/lib.sh"
mktmp
BIN=$WORK/bin
LOG=$WORK/log
FW=/usr/local/share/rpibt/firmware

toolbox "$BIN" sed cat rm
[ -z "${SHCOVER_DIR:-}" ] || toolbox "$BIN" bash
for c in rpibtpower rpibtfw rpibtattach service ngctl sysctl stty kenv; do
	cat > "$BIN/$c" <<STUB
#!/bin/sh
if [ "$c \$1" = "sysctl -n" ]; then
	echo "\$2" >> "$WORK/reads"
	exec cat "$WORK/oid.\$2"
fi
echo "$c \$*" >> "$LOG"
for a in "\$@"; do
	[ ! -e "$WORK/fail.$c.\$a" ] || exit 1
done
[ ! -e "$WORK/fail.$c" ] || exit 1
case $c in
rpibtattach) : > "$WORK/running" ;;
esac
exit 0
STUB
	chmod +x "$BIN/$c"
done

cat > "$WORK/rc.subr" <<FAKE
load_rc_config() { [ ! -r "\$RC_CONF" ] || . "\$RC_CONF"; }
checkyesno() { eval "_v=\\\$\$1"; case \$_v in [Yy][Ee][Ss]) return 0 ;; *) return 1 ;; esac; }
warn() { echo "warn: \$*" >> "$LOG"; }
info() { echo "info: \$*" >> "$LOG"; }
check_pidfile() { [ ! -e "$WORK/running" ] || echo 4242; }
wait_for_pids() { echo "wait_for_pids \$*" >> "$LOG"; }
load_kld() { echo "load_kld \$*" >> "$LOG"; [ ! -e "$WORK/fail.load_kld.\$1" ]; }
kldstat() { [ -e "$WORK/loaded.\$3" ]; }
kill() { echo "kill \$*" >> "$LOG"; rm -f "$WORK/running"; }
run_rc_command() {
	case \$1 in
	start) \$start_cmd ;;
	stop) \$stop_cmd ;;
	status) \$status_cmd ;;
	*) echo "bad action" >&2; return 2 ;;
	esac
}
FAKE
sed "s|/etc/rc.subr|$WORK/rc.subr|" "$REPO/rc.d/rpibt" > "$WORK/rpibt"

# conf var=value...: write the rc.conf the script will read.
conf() {
	: > "$WORK/rc.conf"
	echo "rpibt_bindir=$BIN" >> "$WORK/rc.conf"
	for kv in "$@"; do echo "$kv" >> "$WORK/rc.conf"; done
}

# runRc action: sets rc, OUT; $LOG holds what ran, in order.  With
# SHCOVER_DIR set (shcover.sh) the script runs under bash --posix -x and
# its trace goes there.
runCount=0
runRc() {
	: > "$LOG"
	OUT=$WORK/out
	runCount=$((runCount + 1))
	if [ -n "${SHCOVER_DIR:-}" ]; then
		T=$SHCOVER_DIR/trace.$$.rcd.$runCount
		env T="$T" PS4='@@${BASH_SOURCE[0]}:${LINENO}@@ ' PATH="$BIN" \
		    RC_CONF="$WORK/rc.conf" /bin/sh -c \
		    'exec 9>> "$T"; BASH_XTRACEFD=9; export BASH_XTRACEFD; exec bash --posix -x "$@"' \
		    x "$WORK/rpibt" "$@" >"$OUT" 2>&1
	else
		env PATH="$BIN" RC_CONF="$WORK/rc.conf" /bin/sh "$WORK/rpibt" "$@" >"$OUT" 2>&1
	fi
	rc=$?
}

# lines text...: one argument per line.
lines() { printf '%s\n' "$@"; }

# No stale stack by default: "ngctl info <node>hci:" fails.
reset() {
	rm -f "$WORK"/fail.* "$WORK"/loaded.* "$WORK"/oid.* "$WORK/running" "$WORK/reads"
	: > "$WORK/fail.ngctl.info"
}
# pinFunc oid function: what bcm2835_gpio reports for a pin.
pinFunc() { echo "$2" > "$WORK/oid.$1"; }
POWER="rpibtpower -f /dev/gpioc0 -p 42"
FW1="rpibtfw -d /dev/cuau0 -s 115200 -D $FW -S auto"
ATT="rpibtattach -d /dev/cuau0 -s 115200 -n ubt8 -p /var/run/rpibt.pid"

reset; conf
runRc start
expectStatus "start, defaults" 0 "$rc"
expectEq "start, defaults: stages in order" "$(lines \
    "$POWER cycle" "$FW1" "$ATT" \
    "ngctl info ubt8hci:" "service bluetooth onestart ubt8" "info: rpibt: ubt8 is up")" "$(cat "$LOG")"

# A stack left by a link that died is removed before the new one starts.
reset; rm -f "$WORK/fail.ngctl.info"; conf
runRc start
expectStatus "start over a stale stack" 0 "$rc"
expectEq "start over a stale stack: old stack stopped first" "$(lines \
    "$POWER cycle" "$FW1" "$ATT" \
    "ngctl info ubt8hci:" "service bluetooth onestop ubt8" \
    "service bluetooth onestart ubt8" "info: rpibt: ubt8 is up")" "$(cat "$LOG")"

reset; conf rpibt_gpio_device=/dev/gpioc1 rpibt_power_pin=0 "rpibt_power_flags=\"-H -I\"" \
    rpibt_rts_pin=14 rpibt_firmware_file=/fw/x.hcd rpibt_bdaddr=b8:27:eb:12:34:56 \
    rpibt_node=ubt3 rpibt_tty=/dev/cuau1 rpibt_speed=921600 rpibt_stack=NO
runRc start
expectStatus "start, Pi 4 flags" 0 "$rc"
expectEq "start, Pi 4 flags: arguments" "$(lines \
    "rpibtfw -c -d /dev/cuau1 -s 921600" \
    "rpibtpower -f /dev/gpioc1 -p 0 -H -I -R /dev/gpioc0 -r 14 cycle" \
    "rpibtfw -d /dev/cuau1 -s 921600 -f /fw/x.hcd -a b8:27:eb:12:34:56" \
    "rpibtattach -d /dev/cuau1 -s 921600 -n ubt3 -p /var/run/rpibt.pid" \
    "info: rpibt: ubt3 is up")" "$(cat "$LOG")"

# Pi 5: the tty of rpi5bt.ko, BT_ON is pin 29 of the gpio(4) controller of
# rpigio (spagu/freebsd-rpi-soc), no power flags (docs/pi5.md section 4).
reset; conf rpibt_tty=/dev/cuau1 rpibt_gpio_device=/dev/gpioc0 rpibt_power_pin=29
runRc start
expectStatus "start, Pi 5" 0 "$rc"
expectIn "start, Pi 5: power line" "$LOG" "rpibtpower -f /dev/gpioc0 -p 29 cycle"
expectIn "start, Pi 5: tty" "$LOG" "rpibtfw -d /dev/cuau1 -s 115200"

# Pi 5: RTS held through the tty's own modem lines while the radio powers
# up, a pin and the flow route override it.
reset; conf rpibt_tty=/dev/cuau1 rpibt_gpio_device=/dev/gpioc0 rpibt_power_pin=29 \
    rpibt_rts_tty=YES
runRc start
expectStatus "start, Pi 5 with RTS through the tty" 0 "$rc"
expectIn "start, Pi 5 with RTS through the tty: power" "$LOG" \
    "rpibtpower -f /dev/gpioc0 -p 29 -t /dev/cuau1 -L cycle"
reset; conf rpibt_tty=/dev/cuau1 rpibt_gpio_device=/dev/gpioc0 rpibt_power_pin=29 \
    rpibt_rts_tty=YES rpibt_rts_pin=7
runRc start
expectIn "RTS pin wins over the tty" "$LOG" "rpibtpower -f /dev/gpioc0 -p 29 -R /dev/gpioc0 -r 7 cycle"
expectNotIn "RTS pin wins over the tty: no -t" "$LOG" " -t "

# Pi 5 at boot without loader.conf: the tunables, then the modules, in
# order, before the pin guard and the power cycle; stop leaves them loaded.
P5MODS="rpibt_kenv=\"hw.rpigio.write=1 hw.rpi5bt.uart=2\" rpibt_modules=\"rpigio rpi5bt\""
reset; conf rpibt_tty=/dev/cuau1 rpibt_power_pin=29 rpibt_rts_tty=YES "$P5MODS"
runRc start
expectStatus "start, Pi 5 modules" 0 "$rc"
expectEq "start, Pi 5 modules: kenv and load_kld first" "$(lines \
    "kenv hw.rpigio.write=1" "kenv hw.rpi5bt.uart=2" "load_kld rpigio" "load_kld rpi5bt" \
    "rpibtpower -f /dev/gpioc0 -p 29 -t /dev/cuau1 -L cycle")" "$(head -n 5 "$LOG")"
reset; conf "$P5MODS"
runRc stop
expectNotIn "stop, Pi 5 modules: none loaded or unloaded" "$LOG" "kld"
reset; : > "$WORK/fail.kenv"; conf "$P5MODS"
runRc start
expectStatus "kenv fails" 1 "$rc"
expectEq "kenv fails: named, nothing loaded or powered" "$(lines \
    "kenv hw.rpigio.write=1" "warn: rpibt: kenv hw.rpigio.write=1 failed")" "$(cat "$LOG")"
reset; : > "$WORK/fail.load_kld.rpi5bt"; conf "$P5MODS"
runRc start
expectStatus "module load fails" 1 "$rc"
expectEq "module load fails: stops there, nothing powered" "$(lines \
    "kenv hw.rpigio.write=1" "kenv hw.rpi5bt.uart=2" "load_kld rpigio" "load_kld rpi5bt")" \
    "$(cat "$LOG")"
reset; : > "$WORK/loaded.rpigio"; conf "$P5MODS"
runRc start
expectStatus "module loaded already" 0 "$rc"
expectNotIn "module loaded already: not loaded again" "$LOG" "load_kld rpigio"
expectIn "module loaded already: the other one is" "$LOG" "load_kld rpi5bt"
reset; conf "rpibt_modules=rpi5bt"
runRc start
expectStatus "modules without kenv" 0 "$rc"
expectNotIn "modules without kenv: no kenv" "$LOG" "kenv"

reset; conf rpibt_rts_gpio_device=/dev/gpioc2 rpibt_rts_pin=7 rpibt_firmware_dir=/d
runRc start
expectIn "rts device and pin" "$LOG" "$POWER -R /dev/gpioc2 -r 7 cycle"
expectIn "firmware dir" "$LOG" "-D /d -S auto"

reset; conf rpibt_power_pin=
runRc start
expectNotIn "no power pin: no rpibtpower" "$LOG" rpibtpower
expectStatus "no power pin" 0 "$rc"

# A fixed address: no serial lookup is asked for.
reset; conf rpibt_bdaddr=b8:27:eb:12:34:56
runRc start
expectNotIn "bdaddr: no -S" "$LOG" " -S "

# A speed above 115200 is checked first, before the radio is powered.
reset; conf rpibt_speed=921600
runRc start
expectStatus "speed above 115200" 0 "$rc"
expectEq "speed above 115200: checked before the power cycle" \
    "rpibtfw -c -d /dev/cuau0 -s 921600" "$(head -n 1 "$LOG")"
reset; conf rpibt_speed=921600
: > "$WORK/fail.rpibtfw.-c"
runRc start
expectStatus "speed refused" 1 "$rc"
expectEq "speed refused: nothing powered, the line driven off" "$(lines \
    "rpibtfw -c -d /dev/cuau0 -s 921600" "warn: rpibt: stage speed failed" \
    "$POWER off")" "$(cat "$LOG")"
reset; conf rpibt_speed=921600 rpibt_power_pin=
: > "$WORK/fail.rpibtfw.-c"
runRc start
expectStatus "speed refused, no power pin" 1 "$rc"
expectNotIn "speed refused, no power pin: no rpibtpower" "$LOG" rpibtpower
reset; conf rpibt_speed=115200
runRc start
expectNotIn "default speed: no check" "$LOG" "rpibtfw -c"
reset; conf rpibt_speed=fast
runRc start
expectIn "speed that is no number is left to rpibtfw -c" "$LOG" "rpibtfw -c -d /dev/cuau0 -s fast"

# Failing stages: reported by name, undone in reverse, powered off at the end.
reset; conf
: > "$WORK/fail.rpibtpower.cycle"
runRc start
expectStatus "power stage fails" 1 "$rc"
expectEq "power stage: reported, powered off" "$(lines "$POWER cycle" \
    "warn: rpibt: stage power failed" "$POWER off")" "$(cat "$LOG")"

reset; conf
: > "$WORK/fail.rpibtfw"
runRc start
expectStatus "patch stage fails" 1 "$rc"
expectEq "patch stage: reported, powered off" "$(lines "$POWER cycle" \
    "$FW1" "warn: rpibt: stage patch failed" \
    "$POWER off")" "$(cat "$LOG")"

reset; conf
: > "$WORK/fail.rpibtattach"
runRc start
expectStatus "attach stage fails" 1 "$rc"
expectEq "attach stage: reported, powered off" "$(lines "$POWER cycle" \
    "$FW1" "$ATT" "warn: rpibt: stage attach failed" \
    "$POWER off")" "$(cat "$LOG")"

reset; conf
: > "$WORK/fail.service.onestart"
runRc start
expectStatus "stack stage fails" 1 "$rc"
expectEq "stack stage: undone in reverse" "$(lines "$POWER cycle" \
    "$FW1" "$ATT" "ngctl info ubt8hci:" "service bluetooth onestart ubt8" \
    "warn: rpibt: stage stack failed" "service bluetooth onestop ubt8" \
    "kill -TERM 4242" "wait_for_pids 4242" "$POWER off")" "$(cat "$LOG")"

reset; conf rpibt_stack=NO
: > "$WORK/fail.rpibtattach"
runRc start
expectNotIn "stack NO: nothing to stop" "$LOG" onestop

reset; conf
: > "$WORK/running"
runRc start
expectStatus "already running" 1 "$rc"
expectEq "already running: nothing started" "warn: rpibt: already running" "$(cat "$LOG")"

reset; conf
: > "$WORK/running"
runRc stop
expectStatus "stop" 0 "$rc"
expectEq "stop: reverse order" "$(lines "service bluetooth onestop ubt8" \
    "kill -TERM 4242" "wait_for_pids 4242" "$POWER off")" "$(cat "$LOG")"

reset; conf
runRc stop
expectEq "stop when nothing is up" "$(lines "service bluetooth onestop ubt8" "$POWER off")" "$(cat "$LOG")"

reset; conf
: > "$WORK/running"
runRc status
expectStatus "status running" 0 "$rc"
expectIn "status names the pid" "$OUT" "rpibt is running as pid 4242 (node ubt8)."
expectIn "status asks for the counters" "$LOG" "ngctl msg ubt8: get_stat"

reset; conf
runRc status
expectStatus "status not running" 1 "$rc"
expectIn "status says so" "$OUT" "rpibt is not running."
runRc bogus
expectStatus "unknown action" 2 "$rc"

# Mini UART route: the receiver is quieted before every power-off and
# power cycle; if that fails the radio stays powered.
QUIET="sysctl hw.rpibtaux.quiet=1"
reset; conf rpibt_rx_quiet=YES
runRc start
expectStatus "rx quiet: start" 0 "$rc"
expectEq "rx quiet: quieted before the power cycle" "$(lines "$QUIET" \
    "$POWER cycle")" "$(head -n 2 "$LOG")"

reset; conf rpibt_rx_quiet=YES
: > "$WORK/running"
runRc stop
expectStatus "rx quiet: stop" 0 "$rc"
expectEq "rx quiet: stop quiets after the tty is closed" "$(lines \
    "service bluetooth onestop ubt8" "kill -TERM 4242" "wait_for_pids 4242" \
    "$QUIET" "$POWER off")" "$(cat "$LOG")"

reset; conf rpibt_rx_quiet=YES
: > "$WORK/fail.sysctl"
runRc stop
expectStatus "rx quiet refused: stop fails" 1 "$rc"
expectEq "rx quiet refused: radio left powered" "$(lines \
    "service bluetooth onestop ubt8" "$QUIET" \
    "warn: rpibt: receiver not quieted, radio left powered")" "$(cat "$LOG")"

reset; conf rpibt_rx_quiet=YES
: > "$WORK/fail.sysctl"
runRc start
expectStatus "rx quiet refused: start fails" 1 "$rc"
expectEq "rx quiet refused: no power cycle, radio left as it was" "$(lines \
    "$QUIET" "warn: rpibt: stage power failed" "$QUIET" \
    "warn: rpibt: receiver not quieted, radio left powered")" "$(cat "$LOG")"

reset; conf rpibt_rx_quiet=YES
: > "$WORK/fail.rpibtfw"
runRc start
expectEq "rx quiet: failed start quiets before power-off" "$(lines \
    "$QUIET" "$POWER cycle" "$FW1" "warn: rpibt: stage patch failed" \
    "$QUIET" "$POWER off")" "$(cat "$LOG")"

reset; conf rpibt_rx_quiet=YES rpibt_power_pin=
runRc stop
expectNotIn "rx quiet without a power line: no sysctl" "$LOG" sysctl

reset; conf
runRc stop
expectNotIn "rx quiet off by default" "$LOG" sysctl

# Pin guard: a power pin the firmware gave to an alternate function is
# refused (pin 42 on a Pi 3 B is alt0, the USB and Ethernet clock).
PIN42=dev.gpio.0.pin.42.function
GUARD="warn: rpibt: /dev/gpioc0 pin 42 is alt0, not a power line; set rpibt_power_pin"
reset; conf; pinFunc $PIN42 alt0
runRc start
expectStatus "pin guard: start refused" 1 "$rc"
expectEq "pin guard: start touches nothing" "$GUARD" "$(cat "$LOG")"

reset; conf rpibt_rx_quiet=YES; pinFunc $PIN42 alt0
: > "$WORK/running"
runRc stop
expectStatus "pin guard: stop fails" 1 "$rc"
expectEq "pin guard: stop leaves the pin alone" "$(lines \
    "service bluetooth onestop ubt8" "kill -TERM 4242" "wait_for_pids 4242" \
    "$QUIET" "$GUARD")" "$(cat "$LOG")"

for f in input output; do
	reset; conf; pinFunc $PIN42 $f
	runRc start
	expectStatus "pin guard: $f pin is driven" 0 "$rc"
	expectIn "pin guard: $f pin cycled" "$LOG" "$POWER cycle"
done
expectEq "pin guard: the SoC pin is asked for" "$(lines $PIN42 $PIN42)" \
    "$(cat "$WORK/reads")"

reset; conf; pinFunc dev.gpio.1.pin.0.function alt5
conf rpibt_gpio_device=/dev/gpioc1 rpibt_power_pin=0
runRc start
expectStatus "pin guard: unit from the device name" 1 "$rc"
expectIn "pin guard: names the device" "$LOG" "/dev/gpioc1 pin 0 is alt5"

reset; conf rpibt_gpio_device=/dev/gpioc1 rpibt_power_pin=0
runRc start
expectStatus "pin guard: no sysctl (expander), not checked" 0 "$rc"

reset; conf rpibt_gpio_device=/dev/gpio rpibt_power_pin=42
runRc start
expectStatus "pin guard: device without a unit, not checked" 0 "$rc"
expectEq "pin guard: no read without a unit" "" "$(cat "$WORK/reads" 2>/dev/null)"

reset; conf rpibt_power_pin=
runRc start
expectEq "pin guard: no read without a power pin" "" "$(cat "$WORK/reads" 2>/dev/null)"

# Flow control route: CRTSCTS locked on the tty while started, the RTS pin
# and -L left to the UART with one warning, everything undone at the end.
FLOWON="stty -f /dev/cuau1.init crtscts
stty -f /dev/cuau1.lock crtscts"
FLOWOFF="stty -f /dev/cuau1.lock -crtscts
stty -f /dev/cuau1.init -crtscts"
FW1M="rpibtfw -d /dev/cuau1 -s 115200 -D $FW -S auto"
ATTM="rpibtattach -d /dev/cuau1 -s 115200 -n ubt8 -p /var/run/rpibt.pid"
IGNORED="warn: rpibt: rpibt_flow: the UART drives RTS; rpibt_rts_pin and -L ignored"
PI4="rpibtpower -f /dev/gpioc1 -p 0 -H -I"
flowConf() {
	conf rpibt_flow=YES rpibt_tty=/dev/cuau1 rpibt_gpio_device=/dev/gpioc1 \
	    rpibt_power_pin=0 "$@"
}

reset; flowConf "rpibt_power_flags=\"-H -I -L\"" rpibt_rts_pin=31
runRc start
expectStatus "flow: start" 0 "$rc"
expectEq "flow: one warning, CRTSCTS locked first, no RTS pin or -L" "$(lines \
    "$IGNORED" "$FLOWON" "$PI4 cycle" "$FW1M" "$ATTM" \
    "ngctl info ubt8hci:" "service bluetooth onestart ubt8" \
    "info: rpibt: ubt8 is up")" "$(cat "$LOG")"

reset; flowConf rpibt_rts_tty=YES
runRc start
expectNotIn "flow: no RTS through the tty" "$LOG" " -t "
expectNotIn "flow: RTS through the tty is dropped without a warning" "$LOG" "warn:"

reset; flowConf "rpibt_power_flags=\"-L\""
runRc start
expectIn "flow: -L alone is warned about" "$LOG" "$IGNORED"
expectIn "flow: -L alone dropped" "$LOG" "rpibtpower -f /dev/gpioc1 -p 0 cycle"

reset; flowConf "rpibt_power_flags=\"-H -I\""
runRc start
expectNotIn "flow: nothing to ignore, no warning" "$LOG" "warn:"
expectIn "flow: flags kept" "$LOG" "$PI4 cycle"

reset; flowConf "rpibt_power_flags=\"-H -I\"" rpibt_speed=921600
runRc start
expectEq "flow: speed check still first" \
    "rpibtfw -c -d /dev/cuau1 -s 921600" "$(head -n 1 "$LOG")"

reset; flowConf "rpibt_power_flags=\"-H -I\""
: > "$WORK/fail.rpibtfw"
runRc start
expectStatus "flow: patch stage fails" 1 "$rc"
expectEq "flow: failed start powers off, then clears CRTSCTS" "$(lines \
    "$FLOWON" "$PI4 cycle" "$FW1M" "warn: rpibt: stage patch failed" \
    "$PI4 off" "$FLOWOFF")" "$(cat "$LOG")"

reset; flowConf "rpibt_power_flags=\"-H -I\""
: > "$WORK/fail.stty.crtscts"
runRc start
expectStatus "flow: stty refused" 1 "$rc"
expectEq "flow: stty refused, nothing powered" "$(lines \
    "stty -f /dev/cuau1.init crtscts" "warn: rpibt: stage flow failed" \
    "$PI4 off" "$FLOWOFF")" "$(cat "$LOG")"

reset; flowConf "rpibt_power_flags=\"-H -I -L\"" rpibt_rts_pin=31
: > "$WORK/running"
runRc stop
expectStatus "flow: stop" 0 "$rc"
expectEq "flow: stop without a warning, CRTSCTS cleared last" "$(lines \
    "service bluetooth onestop ubt8" "kill -TERM 4242" "wait_for_pids 4242" \
    "$PI4 off" "$FLOWOFF")" "$(cat "$LOG")"

reset; flowConf rpibt_rx_quiet=YES
: > "$WORK/fail.sysctl"
: > "$WORK/fail.stty"
runRc stop
expectStatus "flow: stop with the radio left powered fails" 1 "$rc"
expectEq "flow: CRTSCTS cleared all the same, stty errors ignored" "$(lines \
    "service bluetooth onestop ubt8" "sysctl hw.rpibtaux.quiet=1" \
    "warn: rpibt: receiver not quieted, radio left powered" \
    "$FLOWOFF")" "$(cat "$LOG")"

reset; conf
runRc start
runRc stop
expectNotIn "flow off by default: no stty" "$LOG" stty
finish
