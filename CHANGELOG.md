# Changelog

All notable changes to this project will be documented in this file.

## [Unreleased]

### Added
- `rpibtfw -S auto` reads the board serial number itself (`lib/btboard.c`); `rc.d/rpibt` and `tools/radio-test.sh` no longer parse `ofwdump` output themselves.
- `rpibtfw` refuses a speed above 115200 when `dev.uart.N.rclk` is 0, exits with status 78 and sends nothing to the radio. The new `rpibtfw -c` checks a speed without touching the radio, and `rc.d/rpibt` runs it before the power cycle. Tested on the host against stand-in `ofwdump` and `sysctl`; not run on a board.
- `rpibtfw -q` and `rpibtprobe -q` print `key=value` lines for scripts. Output without `-q` is unchanged.
- Root `GNUmakefile`: `make test`, `make coverage` and `make clean` work from the repository root with GNU make on Linux. Other targets still need BSD make and say so. `tests/sh/test_make.sh` checks this; the BSD part has not been run since this change.
- `tools/radio-test.sh` and `tools/radio-test-lib.sh`: on-board test script for the first sessions against the real radio (stages power, probe, patch, attach, stack; N cycles, each undone in reverse and checked; one summary line per cycle; log flushed before every step; refuses the console UART and a running rc.d start). Installed to `PREFIX/share/rpibt/`. Host tests with stub commands: 156 checks in `tests/sh/test_radio_test.sh` and `test_radio_test_fail.sh`; `tests/sh/test_make.sh` covers the install paths. Not run on a board.
- [docs/uart-speed.md](docs/uart-speed.md) and `dts/rpibt-uart-clock.dtso`: how `rclk` of the PL011 can become non-zero without a kernel rebuild (a `clock-frequency` overlay, nothing else for a non-console UART), divisor table, flow control options, untested procedure for the Zero 2 W. Read from sources only; the overlay is not compiled or booted.
- **Code complete; nothing has run against the real radio (2026-12-03).**
  - `driver/`: module `ng_h4`, netgraph node type `h4`, hooks `tty` (to `ng_tty(4)`) and `hook` (to `ng_hci(4)`), control messages `get_stat`, `reset_stat`, `reset`; pure framer `h4frame.c` shared with userland.
  - `lib/`: HCI encoding and decoding, tty line, command exchange, patch file validation and the bring-up of the radio.
  - `tools/`: `rpibtpower` (power line and optional RTS pin through `libgpio`), `rpibtprobe` (four HCI questions, decoded), `rpibtfw` (patch loader), `rpibtattach` (tty to netgraph, keeps the tty open), `fetch-firmware.sh` and `firmware.list` (verify, or download, the patch files).
  - `rc.d/rpibt`: power, patch, attach, stack, with `rpibt_*` variables in `rc.conf(5)`; a failed stage undoes the earlier ones.
  - `firmware/`: the patch files `BCM43430B0.hcd`, `BCM43430A1.hcd`, `BCM4345C0.hcd` with their licence, separate from BSD-2-Clause.
  - `man/`: `ng_h4(4)`, `rpibt(8)`, `rpibtpower(8)`, `rpibtprobe(8)`, `rpibtfw(8)`, `rpibtattach(8)`; `make install-man` and `make uninstall-man`, wired into `make install` and `make uninstall` (`MANDIR`, default `PREFIX/share/man`).
  - Top-level `Makefile` (module, tools, firmware, install, load, test, coverage) and `tests/`: 16 C test programs with 2749 assertions for `driver/h4frame.c` and `lib/`, 154 shell checks for `fetch-firmware.sh`, `rc.d/rpibt`, `firmware.list` and the Makefiles, 1030 assertions for the FreeBSD-only code on stubs (`rpibtpower` on a stub `libgpio`, `rpibtattach` and `rpibtlink` on a stub `libnetgraph`, the `ng_h4` node on a kernel shim). 100% line coverage in each of the 17 source files. The kernel shim proves the node's logic, not kernel correctness.
  - [docs/testing.md](docs/testing.md): what is proven and what is not.
  - [docs/findings.md](docs/findings.md), [docs/chip.md](docs/chip.md), [docs/hardware.md](docs/hardware.md): the interfaces the node relies on, the radio's framing, commands, patch file and address, and the UART, pins, power line and console of each board.
- **Built** with `-Werror` on FreeBSD 15.1-RELEASE-p7 arm64: module and programs on a Pi Zero 2 W and on a Pi 5 (GENERIC). Not built on a Pi 4 (board not reachable).
- **Run on the Pi Zero 2 W against a simulated radio** (a script answering HCI commands on a pseudo-terminal; the real radio is in reset and its UART is the console there): `kldload`/`kldunload` of `ng_h4` 10 of 10; `rpibtprobe` decoded 4 of 4 answers; `rpibtfw` sent 174 of 174 records of `BCM43430B0.hcd`; `service bluetooth onestart ubt8` built the stack unchanged; `hccontrol -n ubt8hci read_bd_addr` 10 of 10; `kldunload` with the node in use refused; link torn down under 200 running `hccontrol` commands without a panic; 10 of 10 full cycles with no node left; `rc.d/rpibt` `onestart`, `onestatus`, `onestop` 3 of 3.
- **Not run:** anything against the real radio: the `config.txt` change that frees its UART, the power line, the first HCI exchange, the patch load on the chip, inquiry, `l2ping`, pairing, Low Energy, coexistence measurements, any run on a Pi 4. The Pi 5 cannot be reached at all: FreeBSD 15.1 has no driver for its radio's UART.

- **First run against the real radio (Zero 2 W): no answer.** With `disable-bt` removed the radio leaves reset and signals ready, the clock overlay sets `rclk`, but the PL011 transmits nothing under FreeBSD when it is not the firmware's console UART. Cause open; [docs/testing.md](docs/testing.md), section 2a.
- `dts/rpibt-miniuart.dtso`: overlay putting the radio on the mini UART and keeping the PL011 as the console. **On the Zero 2 W, with `core_freq=250`, the kernel stops after `armv8crypto0`, 3 of 3 boots**; the overlay itself applies (`uart0` console, `uart1` mini UART attached). Cause open; [docs/testing.md](docs/testing.md), section 2b. Pi 4 not tried.
- Built from `28403f1` with `-Werror` on the Pi 4 for the first time (module and four programs, same `ng_h4.ko` SHA-256 as on the Zero 2 W); the Pi 5 was not reachable.

### Changed
- [docs/plan.md](docs/plan.md): decisions recorded (route, names, node name `ubt8`, 115200 without `CRTSCTS`, tty kept open, patch files in the repository), each working assumption marked held, not held or open, parts brought in line with the code.
- [README.md](README.md) rewritten for the present state.
- [docs/findings.md](docs/findings.md), [docs/chip.md](docs/chip.md), [docs/hardware.md](docs/hardware.md): items settled by read-only reads on the Zero 2 W marked **[R]**: `rclk` is 0 on the only UART (a speed change through termios does nothing there), `ng_tty.ko` and `ng_hci.ko` exist, one GPIO controller, pin 42 reads 0, pins 30 to 33 are inputs and pin 43 is alt0 with `disable-bt`, `kern.console` is `ttyu0,ttyv0`, format of `ofwdump -P serial-number /`.
- [docs/chip.md](docs/chip.md): the resynchronisation rule the framer implements (drop non-indicator bytes, skip packets by declared length, drop a stalled partial packet; it sends nothing) is stated; the earlier reset-based rule is marked proposed, not implemented.
- `.gitattributes`: LF for shell scripts, the rc script and manual pages.

### Fixed
- `rc.d/rpibt`: a link that dies without `stop` leaves `ubt8hci` and `ubt8l2cap` behind and the next start failed; a start now removes a stale stack first.

### Earlier
- **Repository created (2026-11-29). No code.** README, licence and three documents.
  - [docs/background.md](docs/background.md): what FreeBSD 15.1 has and lacks for the Bluetooth radio of the Raspberry Pi Zero 2 W, Pi 4 and Pi 5 (no HCI transport over a UART, no loader for the patch file, no control of the power line), with file and line. Read from the FreeBSD sources and on the Zero 2 W; the radio was in reset.
  - [docs/coexistence.md](docs/coexistence.md): the Wi-Fi firmware's coexistence variables, their NVRAM defaults and what two other drivers do with them. Nothing measured.
  - [docs/plan.md](docs/plan.md): goal, constraints, assumptions to verify, planned parts.
