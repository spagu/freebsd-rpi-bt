# Testing: what is proven and what is not

Three kinds of evidence exist: host tests (any POSIX host with a C compiler), a board run against a simulated radio, and nothing yet against the real radio. This document keeps them apart. Marks as in [background.md](background.md): **[R]** read or run on a board with the command named.

## 1. Host tests

```sh
make test       # build and run everything below
make coverage   # the same, plus per-file line coverage of the host-built files
sh tests/run-stub-tests.sh coverage   # (Linux) per-file line coverage of the FreeBSD-only files
```

From the repository root, `make test` works on both hosts. On Linux GNU make reads the root `GNUmakefile`, which runs `make -C tests`; the tests are built with GCC, `--coverage` and `-lgcov`, and `make coverage` checks line coverage per file. On FreeBSD 15.1 BSD make reads `Makefile`, which runs `make -C tests COVFLAGS= COVLIB= test`: base clang and lld build and link the same tests (`-Wl,--wrap` is accepted by lld) without instrumentation, because the base system has no `-lgcov` and a second coverage toolchain would add nothing the Linux run does not already check. `make coverage` needs GCC and gcov. After switching between the two (`COVFLAGS`, `COVLIB`) run `make clean` first. `sh tests/sh/test_make.sh` checks both makefiles: the GNU part runs when `gmake` or GNU `make` is found (or `GMAKE=path`), the BSD part when `bmake` is found (or `BMAKE=path`), and each is skipped with a message otherwise.

FreeBSD differences, each read or measured on a Zero 2 W (FreeBSD 15.1, clang 19, build and test only, nothing loaded): a pty keeps 115200 whatever speed is set, so the tests read the speed back from the pty only on Linux (the call itself is checked on both); `btSleepMs` sleeps to an absolute deadline, because restarting `nanosleep` with the remaining time came back about 7 ms short of 150 ms under a 20 ms timer; the child reaper of the stub runner is `procctl(PROC_REAP_ACQUIRE)` there. `tests/run-stub-tests.sh` (stand-ins for libgpio, libnetgraph and the kernel) is a Linux host aid and is skipped on FreeBSD, where `make tools` builds that code against the real libraries. Run on that board: `make test` 18 of 18 C test programs and all shell tests, exit status 0; the shell tests print `Killed` for the stub board that stops mid-run, which is expected.

A new C unit follows the pattern in the header of `tests/Makefile`: one rule for the object (built with `$(LIBCFLAGS)`), one rule for the test program (linked with `$(WRAP) $(LDLIBS)`), the program in `ALL`, the object in the `coverage` line, and no GCC-only flag outside `COVFLAGS` and `COVLIB`.

`make test` builds with `-Wall -Wextra -Werror`; the Makefile dry-run test also needs BSD make (`bmake`) and is skipped with a message when there is none. Everything runs unprivileged and touches no device, board or network.

| Group | Files | Result on the last run | What it covers |
| --- | --- | --- | --- |
| C tests of pure code, `lib/` and two tools | `tests/test_*.c`, 18 programs | 3072 assertions, 0 failures | `driver/h4frame.c` (framing, resynchronisation, limits, accept mask, idle drop); `lib/bthci.c` (command and event encoding, decoding); `lib/btaddr.c` (parse, format, default-address test, address from the board serial); `lib/hcd.c` (patch file validation, subversion to file name); `lib/btplan.c` (address decision); `lib/btuart*.c` (tty line, command exchange, trace, error and timeout paths, injected I/O faults, against a radio simulated on a pseudo-terminal); `lib/btbringup*.c` and `lib/btpatchfile.c` (every step and every failure of the bring-up, including a full patch file); `lib/btboard.c` (board serial from the `ofwdump` text, tty unit, `dev.uart.N.rclk`, against stand-in `ofwdump` and `sysctl` programs on `PATH`); `tools/rpibtfw.c` and `tools/rpibtprobe.c` run in child processes against the simulated radio (prose output as before, `-q` key=value output, `-S auto`, `-c`, the refusal of a speed above 115200 while `rclk` is 0 with nothing sent to the radio, every failing stage and exit code) |
| Shell tests | `tests/sh/test_*.sh` | 329 checks, 0 failures | `tools/fetch-firmware.sh` (43: verify, copy, download, bad sums, partial files); `tools/firmware.list` against the files in `firmware/` (19); `rc.d/rpibt` with stub programs (stage order, speed check before the power cycle, `-S auto`, undo in reverse, Pi 4 flags, stale stack, no power pin, fixed address, already running, stop, status); `tools/radio-test.sh` with stub commands (157, the stubs answer `-q` with key=value lines and the script reads only those: order of steps per stage, arguments from every variable, summary fields, failing step at each stage, refusals, `-k`, `MISMATCH`, signals, log written ahead of each step); the top-level and `tools/` Makefiles under BSD make, dry run (66: install and uninstall paths with `DESTDIR`, `PREFIX`, `MODDIR`, `MANDIR` moved, help text); the root `GNUmakefile` under GNU make (8: `test` and `coverage` run `-C tests`, other targets refused, help text). The BSD part (66 of 66) was run with FreeBSD 15.1 make on a Zero 2 W, built and tested only (nothing loaded, no radio access); the Linux host has no `bmake` |
| FreeBSD-only code on stubs | `tests/stub/` | 1030 assertions, 0 failures | `tools/rpibtpower.c` on a stub `libgpio` (121); `tools/rpibtattach.c` and `tools/rpibtlink.c` on a stub `libnetgraph`, `libutil` and `kldload` (215); the `ng_h4` node (`driver/ng_h4.c`, `ng_h4_data.c`, `ng_h4_msg.c`) on a kernel shim (694: hooks, receive and transmit paths, counters, control messages, lifetime) |

Line coverage is measured per source file: 100% of the lines of each of the 20 files (12 in `driver/h4frame.c` and `lib/`, 2 host-built tools, 6 FreeBSD-only files on stubs). The host-built files also have the limit enforced by `make coverage` (100% for `h4frame`, `bthci`, `btaddr`, `hcd`, `btplan`; 98% for the rest, `btboard`, `rpibtfw` and `rpibtprobe` included); the stub coverage run enforces 98%.

What the host tests do not prove:

- The stubs and the kernel shim are written to the documented interfaces of `libgpio(3)`, `libnetgraph(3)` and netgraph. They prove the logic of the node and the programs, not kernel correctness: locking, mbuf handling and netgraph item rules are shown only by the board run below.
- The simulated radio answers what the project expects. It is not the chip: timing, byte patterns and quirks of the real radio are not tested.

## 2. Board run of 2026-12-03, simulated radio

Board: Pi Zero 2 W, FreeBSD 15.1-RELEASE-p7, GENERIC, with the owner's consent. The radio itself was in reset and its UART is the system console there, so a script answering HCI commands on a pseudo-terminal stood in for it. Everything above the tty was real: `ng_tty`, `ng_h4`, `ng_hci`, `ng_l2cap`, `hccontrol`, `rc.d/bluetooth`.

| Check | Result |
| --- | --- |
| Build of `ng_h4.ko` and the four programs with `-Werror` | built on the Zero 2 W and on a Pi 5 (GENERIC); not built on a Pi 4 (board not reachable) |
| `kldload` and `kldunload` of `ng_h4` | 10 of 10 |
| `rpibtprobe`: reset, version, address, name decoded | 4 of 4 |
| `rpibtfw` sends `BCM43430B0.hcd` | 174 of 174 records, address written, about 0.6 s on the pty |
| `rpibtattach` builds tty to `h4` | node state 0x3 |
| `service bluetooth onestart ubt8` builds the stack on the node, unchanged | 1 of 1 |
| `hccontrol -n ubt8hci read_bd_addr` | 10 of 10 answered |
| `hccontrol -n ubt8hci read_local_version_information` | decoded |
| `kldunload ng_h4` with the node in use | refused (EBUSY) |
| Link torn down under 200 running `hccontrol` commands | no panic |
| Full cycles: load, attach, stack, read, stop, unload | 10 of 10, no node left |
| `rc.d/rpibt` `onestart`, `onestatus`, `onestop`, pty as the tty, no power pin | 3 of 3 |
| `rc.d/rpibt` start with a tty that does not exist | "stage patch failed", nothing left behind |
| Counters after one cycle | `bytesRecv` 97, `pcktsRecv` 10, `bytesSent` 294, `pcktsSent` 10, no error counter set |

One defect found by this run is fixed: a link that dies without `stop` leaves `ubt8hci` and `ubt8l2cap` behind and the next start failed. `rc.d/rpibt` now removes a stale stack before it starts.

Read-only reads on the same board that day settled items of [hardware.md](hardware.md), [findings.md](findings.md) and [chip.md](chip.md): `sysctl dev.uart.0.rclk` is 0 (PL011, the only UART, `/dev/ttyu0` and `/dev/cuau0`); `/boot/kernel/ng_tty.ko` and `ng_hci.ko` exist; one GPIO controller `/dev/gpioc0`; pin 42 reads 0; pins 30 to 33 are inputs and pin 43 is alt0 with `dtoverlay=disable-bt`; `kern.console` is `ttyu0,ttyv0`; `ofwdump -P serial-number /` prints the node, the property name, a hex dump and the value as a quoted string.

## 2a. Board run of 2026-12-03, real radio: no answer yet

Pi Zero 2 W, FreeBSD 15.1-RELEASE-p7 GENERIC, with the owner's consent to change `config.txt`. The stock file was restored afterwards.

Configuration tried: `dtoverlay=disable-bt` removed, `enable_uart=1` added (route B of [hardware.md](hardware.md)), later with the overlay of [uart-speed.md](uart-speed.md) (`clock-frequency` 48000000 on `/soc/serial@7e201000`).

| Check | Result |
| --- | --- |
| Board restarts with the change, Wi-Fi up | 2 of 2 |
| PL011 is `uart0` (`/dev/cuau0`) and no longer the console; the mini UART is `uart1`, `kern.console` `ttyu1` | read |
| Pins 30 to 33 at `alt3`, pin 42 (power line) output high after boot, pin 43 `alt0` | read |
| `dev.uart.0.rclk` with the overlay | 48000000 (0 without it) |
| Firmware's view of the UART clock (mailbox property through `/dev/vcio`) | on, 48000000 Hz |
| `rpibtpower -r 31 cycle`: pin 31 driven low, then pin 30 (the radio's ready line) reads 0 | the radio is powered and signals ready |
| `rpibtprobe` at 115200, with and without the overlay, with and without `-r 31`, 150 ms and 2 s after power-up | no answer, 0 of 4 commands |
| `rpibtprobe` at nominal 9600, 57600, 230400, 460800, 921600, 1843200, 3000000 | no answer |
| Transmit pin 32 sampled as a GPIO (about 750000 samples in 1.5 s) while 200 zero bytes are written at 1200 baud | never low: the PL011 sends nothing |
| Interrupt count of `uart0` (`vmstat -i`, `intc0,65`) after these writes | 0 |

Reading: the radio leaves reset and waits, but the PL011 does not transmit under FreeBSD when it is not the UART the boot firmware used as its console. The cause is not known **[U]**. Ruled out: the line speed, the `rclk` value, the firmware's clock state. Reads of the PL011 and clock-manager registers through `/dev/mem` returned repeating values and are not trusted. Probes still open: the same exchange with the radio on the mini UART (which works as the console in this configuration), and a kernel-side read of the PL011 registers (`CR`, `IBRD`, `FR`) after an open.

Left on the board for the next run: `/boot/msdos/config.txt.rpibt-bak` (stock file), `/boot/msdos/config.txt.rpibt-pl011` (the configuration above), `/boot/msdos/overlays/rpibt-uart-clock.dtbo` (unused while no `dtoverlay=` line names it).

## 2b. Board run of 2026-12-03, radio on the mini UART: the kernel stops

Pi Zero 2 W, FreeBSD 15.1-RELEASE-p7 GENERIC, with the owner's consent to change `config.txt`. Route A of [hardware.md](hardware.md) section 5, through the project's own overlay because `miniuart-bt.dtbo` is not on the board's boot partition: [dts/rpibt-miniuart.dtso](../dts/rpibt-miniuart.dtso) (PL011 on GPIO 14/15 and `serial0`, the radio's node under it disabled, mini UART on GPIO 32/33 alt5, pins 30/31 left alone), compiled on the board with its `dtc` (BSD dtc 0.5.0, `-@`). In `config.txt` `dtoverlay=disable-bt` was replaced by `dtoverlay=rpibt-miniuart` and `core_freq=250` (FreeBSD's `uart_mu` divides a fixed 250 MHz, `dev/uart/uart_dev_mu.c:158-197`).

| Check | Result |
| --- | --- |
| Overlay applied | yes: `uart0` is the PL011 and the console (`uart0: console (115200,n,8,1)`), `uart1: <BCM2835 Mini-UART>` attaches at `0x7e215040`, irq 14 **[R: console log]** |
| Boot | **stops, 3 of 3 power-ons**: the last line is `armv8crypto0: CPU lacks AES instructions`; the stock boot continues there with `Timecounters tick every 1.000 msec`, `usbus0` and `mmcsd0`. No panic message, no network, the console takes no input |
| Way back | an rc.d script armed by a marker file never ran (the boot does not reach rc); `config.txt` was restored on the SD card from another computer, then the stock boot came back with Wi-Fi in 50 s |

Reading: the stop comes where the kernel starts taking interrupts, right after both changes. Which of the two causes it is not known **[U]**. Candidates: an interrupt storm on the shared AUX interrupt (irq 14), since `uart_mu` never sets the mini UART's enable bit in `AUX_ENABLES` (`0x7e215004`) and relies on the firmware for it; or `core_freq=250` (route B ran with the same core clock fixed by `enable_uart=1` and booted, which speaks against it).

The FreeBSD loader's prompt is on the PL011 (the stock boot prints `Booting [/boot/kernel/kernel]` and `Using DTB provided by EFI` there), so the next try can be stopped at the loader with a listener started before power-on: `set hint.uart.1.disabled=1` tells the two candidates apart, and a boot that stops again can be undone without taking the card out.

Left on the board: `/boot/msdos/overlays/rpibt-miniuart.dtbo` (unused while no `dtoverlay=` line names it) and `/boot/msdos/config.txt.rpibt-mini` (the configuration above). `config.txt` is the stock file.

## 3. Not run yet

Nothing has run against the real radio. Each row is one board session still needed.

| Session | What it needs |
| --- | --- |
| `config.txt` change that frees the radio's UART and moves the console (route in [hardware.md](hardware.md) section 5) | the owner at the board, a second way in (the Zero 2 W has no network, so a silent console means editing the SD card elsewhere), one line changed at a time |
| Power line: `rpibtpower` on GPIO 42, level seen, radio leaves reset | the owner at the board; the `config.txt` change |
| First HCI exchange: `rpibtprobe` at 115200, the RTS question (U6 in [hardware.md](hardware.md)) | the owner at the board; the two rows above |
| Patch load on the chip: `rpibtfw`, version before and after, which file the reported subversion selects, name string, default address | as above |
| The real radio behind `ng_h4`: `hccontrol read_bd_addr`, node counters, error counters under real traffic | as above |
| Speed change above 115200 | as above; on the Zero 2 W `rclk` is 0, so a change through termios does nothing there and the UART keeps the speed the boot firmware set |
| Inquiry | as above and a second Bluetooth device in range |
| `l2ping` | as above and a second Bluetooth device that answers |
| Pairing | as above and a second Bluetooth device |
| Low Energy | as above and a second Bluetooth device with Low Energy |
| Start at boot with `rpibt_enable="YES"` (only `onestart` has run) | the board, a reboot |
| Coexistence with Wi-Fi: throughput and latency of each side alone and together | the board with the Wi-Fi driver of the sibling project loaded, a second Bluetooth device, a Wi-Fi peer; the open questions are in [coexistence.md](coexistence.md) section 3, no method is fixed yet |
| Pi 4: build, `config.txt`, the power line on the firmware expander (`/dev/gpioc1` pin 0, `-H -I`), the UART name, the pins 30 and 31 mux | the owner at the board; the module and the four programs build there (`-Werror`, same `ng_h4.ko` as on the Zero 2 W); the radio's UART route is the open question of section 2b |
| Pi 5 | nothing to run: FreeBSD 15.1 has no driver for the UART the radio sits on |

## 4. On-board test script

`tools/radio-test.sh` (installed as `PREFIX/share/rpibt/radio-test.sh` with `radio-test-lib.sh` beside it) is what the sessions of section 3 run. Written and host-tested on stub commands (`tests/sh/test_radio_test.sh`, `test_radio_test_fail.sh`); **not run on a board**. As root, one person at the board:

```sh
sh tools/radio-test.sh -s power                 # power line only
sh tools/radio-test.sh -s probe -n 10           # + rpibtprobe, 10 cycles
sh tools/radio-test.sh -n 10 -l /root/rt.log    # all stages (default stage: stack)
RPIBT_POWER_PIN=0 RPIBT_POWER_FLAGS="-H -I" RPIBT_GPIO_DEVICE=/dev/gpioc1 sh tools/radio-test.sh   # Pi 4
```

The serial number for the address rule is looked up by `rpibtfw -S auto`, the same way as in `rc.d/rpibt`. Options: `-n cycles` (default 1), `-s stage`, `-l logfile` (default `/root/radio-test.log`, appended), `-k` (keep `ng_h4` loaded). Settings come from `RPIBT_TTY`, `RPIBT_SPEED`, `RPIBT_GPIO_DEVICE`, `RPIBT_POWER_PIN`, `RPIBT_POWER_FLAGS`, `RPIBT_RTS_PIN`, `RPIBT_RTS_GPIO_DEVICE`, `RPIBT_FIRMWARE_DIR`, `RPIBT_FIRMWARE_FILE`, `RPIBT_BDADDR`, `RPIBT_NODE`, `RPIBT_BINDIR`, `RPIBT_MODULE` with the defaults of `rc.d/rpibt`, plus `RPIBT_PIDFILE` (`/var/run/rpibt.pid`) and `RPIBT_ALLOW_CONSOLE`. The first output line lists every setting in effect, `uname -r` and the module file; the second names the log.

| Stage | Steps (each includes the stages above it) |
| --- | --- |
| `power` | `rpibtpower cycle`, `status` must read 1 |
| `probe` | `rpibtprobe`: reset, version, address, name |
| `patch` | `rpibtfw`: version before and after, records, time |
| `attach` | load `ng_h4` if absent, `rpibtattach`, node present, `get_stat` counters |
| `stack` | `service bluetooth onestart <node>`, `hccontrol read_bd_addr` and `read_local_version_information`, counters again |

Each cycle ends by undoing what it did in reverse (`onestop`, SIGTERM to `rpibtattach` through its pid file, power off, `kldunload ng_h4` unless `-k`) and checks that nothing is left (no node named `<node>*`, pid file gone, module unloaded unless `-k`; the last two only from stage `attach`). A failed step is a result: the cycle undoes everything and the next one runs. Every step is written to the log before it runs and its result after, and the log is synced to disk in between, so after a stop the last `step` line without a `result` line names the step that hung.

Summary line, one per cycle:

```
cycle 3: stage=stack result=ok version=0x2209/0x4106 addr=b8:27:eb:12:34:56 time_ms=612 rx=20 tx=20 errors=0
radio-test: 10 of 10 cycles ok
```

| Field | Meaning |
| --- | --- |
| `stage` | last stage that completed (`none` if the first failed) |
| `result` | `ok`, or `FAILED:<step>` of the first failed step (`power-cycle`, `power-line`, `probe`, `patch`, `module-load`, `attach`, `node-present`, `counters`, `counters-parse`, `stack-start`, `read-bd-addr`, `read-version`, `stack-stop`, `attach-stop`, `power-off`, `module-unload`, `clean-check`, `interrupted`, `mismatch`) |
| `version` | LMP subversion before and after the patch (`-` if not reached); before comes from `rpibtfw`, else from `rpibtprobe` |
| `addr` | last address seen: `rpibtprobe`, then `rpibtfw`, then `hccontrol read_bd_addr` |
| `time_ms` | patch time reported by `rpibtfw` |
| `rx`, `tx` | `pcktsRecv`, `pcktsSent` of the last `get_stat` |
| `errors` | sum of `badIndicator`, `oversize`, `skipped`, `idleResets`, `dropsIn`, `dropsOut`, `errorsOut` |

The first passing cycle is the reference: a later passing cycle with another version or address is `FAILED:mismatch` and the line ends with `MISMATCH`. Exit status 0 only if every cycle is ok.

**Gate:** `N of N cycles ok` with `errors=0` in every line, and the same `version` and `addr` in all of them. Anything else is a finding, not a pass.

Safety: exit 2 before anything is touched if `RPIBT_TTY` is the system console (`kern.console` names `ttyu0` for `/dev/cuau0`; HCI bytes would mix with kernel messages) unless `RPIBT_ALLOW_CONSOLE=1`, or if `rpibt` is running from `rc.d` (live pid in the pid file). INT, TERM and HUP undo the current cycle and power the radio off. The script never edits `config.txt` or any boot file.

Output it parses, to check on the board: `rpibtprobe -q` and `rpibtfw -q` (the script passes `-q`) print one `key=value` line per fact, and the script reads only those: `lmpSubversion` and `address` from `rpibtprobe`; `lmpSubversionBefore`, `lmpSubversionAfter`, `address` and `timeMs` from `rpibtfw`. The prose output of the two tools is not read. `ngctl msg <node>: get_stat` fields `name=number` separated by blanks (`bytesRecv=97 pcktsRecv=10 ...`), any layout around them is ignored; `hccontrol read_bd_addr` the last `xx:xx:xx:xx:xx:xx` on any line. A get_stat reply without the eleven names fails the cycle as `counters-parse`. The key names are read in `tools/rpibtprobe.c` and `tools/rpibtfw.c` and checked against stand-in tools in the host tests; not yet compared with a real radio run.
