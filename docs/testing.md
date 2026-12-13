# Testing: what is proven and what is not

Three kinds of evidence exist: host tests (any POSIX host with a C compiler), a board run against a simulated radio, and board runs against the real radio (so far the Zero 2 W on the mini UART route, section 2e). This document keeps them apart. Marks as in [background.md](background.md): **[R]** read or run on a board with the command named, **[F]** read in source, **[U]** unverified or inferred.

## 1. Host tests

```sh
make test       # build and run everything below
make coverage   # the same, plus per-file line coverage of the host-built files
sh tests/run-stub-tests.sh coverage   # (Linux) per-file line coverage of the FreeBSD-only files
```

From the repository root, `make test` works on both hosts. On Linux GNU make reads the root `GNUmakefile`, which runs `make -C tests`; the tests are built with GCC, `--coverage` and `-lgcov`, and `make coverage` checks line coverage per file. On FreeBSD 15.1 BSD make reads `Makefile`, which runs `make -C tests COVFLAGS= COVLIB= test`: base clang and lld build and link the same tests (`-Wl,--wrap` is accepted by lld) without instrumentation, because the base system has no `-lgcov` and a second coverage toolchain would add nothing the Linux run does not already check. `make coverage` needs GCC and gcov. After switching between the two (`COVFLAGS`, `COVLIB`) run `make clean` first, and also after an in-tree `make` of `tools/` and `driver/`: the leftover `driver/ng_h4.ko` and objects change what `test_make.sh` and `test_radio_test*.sh` see and 11 of their checks fail. `sh tests/sh/test_make.sh` checks both makefiles: the GNU part runs when `gmake` or GNU `make` is found (or `GMAKE=path`), the BSD part when `bmake` is found (or `BMAKE=path`), and each is skipped with a message otherwise.

FreeBSD differences, each read or measured on a Zero 2 W (FreeBSD 15.1, clang 19, build and test only, nothing loaded): a pty keeps 115200 whatever speed is set, so the tests read the speed back from the pty only on Linux (the call itself is checked on both); `btSleepMs` sleeps to an absolute deadline, because restarting `nanosleep` with the remaining time came back about 7 ms short of 150 ms under a 20 ms timer; the child reaper of the stub runner is `procctl(PROC_REAP_ACQUIRE)` there. `tests/run-stub-tests.sh` (stand-ins for libgpio, libnetgraph and the kernel) is a Linux host aid and is skipped on FreeBSD, where `make tools` builds that code against the real libraries. Run on that board: `make test` 18 of 18 C test programs and all shell tests, exit status 0; the shell tests print `Killed` for the stub board that stops mid-run, which is expected.

On a Pi 2 Model B (FreeBSD 15.2 armv7, clang 21) `make test` passes from a clean tree: 24 C programs with 4107 assertions, 813 shell checks, the H4 framing tests included; the stub tests are skipped there, and coverage needs GCC, which that board has not. The tools, `ng_h4`, `rpibtaux`, `rpibtmu` and `rpibtuart` build with `-Werror` and no warning; `rpi5bt` is arm64 only and does not build. `ng_h4` and `rpibtaux` load and unload 10 of 10 there; the board has no radio, so nothing Bluetooth ran.

A new C unit follows the pattern in the header of `tests/Makefile`: one rule for the object (built with `$(LIBCFLAGS)`), one rule for the test program (linked with `$(WRAP) $(LDLIBS)`), the program in `ALL`, the object in the `coverage` line, and no GCC-only flag outside `COVFLAGS` and `COVLIB`.

`make test` builds with `-Wall -Wextra -Werror`; the Makefile dry-run test also needs BSD make (`bmake`) and is skipped with a message when there is none. Everything runs unprivileged and touches no device, board or network.

| Group | Files | Result on the last run | What it covers |
| --- | --- | --- | --- |
| C tests of pure code, `lib/` and two tools | `tests/test_*.c`, 24 programs | 4085 assertions, 0 failures | `driver/h4frame.c` (framing, resynchronisation, limits, accept mask, idle drop); `driver/auxmu.c` (board match, the `rpibtaux` verdicts and register values, mini UART baud arithmetic against the manual's formula); `driver/rpi5bt/rpi5btrule.c` and `rpi5btregs.c` (`test_rpi5btrule`, 98: ACPI addresses and GSI from the board's DTB values, MCR clearing, divisors at 96 MHz, tunable values, each guard, SMBIOS SKU revision codes, the GIO layout check, data word, read-back check, pin caps and flags, state texts); `driver/pl011regs.c` (PL011 register snapshot: baud from the divisor, findings, text and its longest form, truncation); `lib/btatt.c` (ATT requests, responses, Error Response, sorting of what a peer sends while a request waits, error names); `lib/bthci.c` (command and event encoding, decoding); `lib/btaddr.c` (parse, format, default-address test, address from the board serial); `lib/hcd.c` (patch file validation, subversion to file name); `lib/btplan.c` (address decision); `lib/btwait.c` (the accepted range and refused forms of the wait options); `lib/btuart*.c` (tty line, command exchange, trace, error and timeout paths, injected I/O faults, against a radio simulated on a pseudo-terminal); `lib/btbringup*.c` and `lib/btpatchfile.c` (every step and every failure of the bring-up, including a full patch file and the three settable waits); `lib/btgpio.c` (gpioc unit, description of the firmware expander, the decision to invert the read-back); `lib/btboard.c` (board serial from the `ofwdump` text, tty unit, `dev.uart.N.rclk`, mini UART from `dev.uart.N.%desc`, against stand-in `ofwdump` and `sysctl` programs on `PATH`); `tools/rpibtfw.c` and `tools/rpibtprobe.c` run in child processes against the simulated radio (prose output as before, `-q` key=value output, `-S auto`, `-c`, the refusal of a speed above 115200 while `rclk` is 0 with nothing sent to the radio, on the mini UART the refusal of a speed its divisor misses by more than 2%, every failing stage and exit code, the wait options `-r`, `-m`, `-l` as gaps between commands at the simulated radio, and their refusal when out of range) |
| Shell tests | `tests/sh/test_*.sh` | 644 checks, 0 failures | `tools/fetch-firmware.sh` (43: verify, copy, download, bad sums, partial files); `tools/firmware.list` against the files in `firmware/` (19); `rc.d/rpibt` with stub programs (stage order, speed check before the power cycle, `-S auto`, undo in reverse, Pi 4 flags, stale stack, no power pin, fixed address, already running, stop, status, `rpibt_flow`: `CRTSCTS` locked before the power cycle and cleared at the end, RTS pin and `-L` dropped with one warning); `tools/radio-test.sh` with stub commands (166, the stubs answer `-q` with key=value lines and the script reads only those: order of steps per stage, arguments from every variable, summary fields, failing step at each stage, refusals, a missing library, the program directory without `RPIBT_BINDIR`, an `rpibtattach` that outlives SIGTERM, `-k`, `MISMATCH`, signals, log written ahead of each step); the five scripts of section 4a with stub commands (`test_bt_fw.sh`, `test_bt_stack.sh`, `test_bt_link.sh`, `test_bt_le.sh`, `test_bt_coex.sh`: 315 checks, one per branch and failure, including the median of the `coex-test.sh` runs; `make coverage` adds line coverage of these scripts, `bt-test-lib.sh`, `radio-test.sh` and `radio-test-lib.sh`, 100% of every file from bash's execution trace (`tests/shcover.sh`), skipped with a message when there is no bash); the top-level and `tools/` Makefiles under BSD make, dry run (78: install and uninstall paths of every script and library in `PREFIX/share/rpibt`, other paths with `DESTDIR`, `PREFIX`, `MODDIR`, `MANDIR` moved, help text); the root `GNUmakefile` under GNU make (8: `test` and `coverage` run `-C tests`, other targets refused, help text). The BSD part (66 of 66 before the install list grew to the eight scripts and libraries) was run with FreeBSD 15.1 make on a Zero 2 W, built and tested only (nothing loaded, no radio access); the 12 added expectations are reasoned from the Makefile, not run under BSD make, because the Linux host has no `bmake` |
| FreeBSD-only code on stubs | `tests/stub/` | 1660 assertions, 0 failures | `tools/rpibtpower.c` on a stub `libgpio` and a stand-in `sysctl` (229, including the `-w` settle wait and its refusals); `tools/rpibtattach.c` and `tools/rpibtlink.c` on a stub `libnetgraph`, `libutil` and `kldload` (215); the `ng_h4` node (`driver/ng_h4.c`, `ng_h4_data.c`, `ng_h4_msg.c`) on a kernel shim (694: hooks, receive and transmit paths, counters, control messages, lifetime); the diagnostic module `driver/rpibtuart.c` on its own kernel shim, `tests/stub/uartkern/` (243: device lookup and refusals, registers read under the lock and never DR, firmware queries and their errors, the power-on write, module events); the `rpibtaux` module (`driver/rpibtaux/rpibtaux.c`) on its own shim of the device tree, loader environment and AUX registers (93: every verdict, the console rules, writes only with the enable bit set, mappings released, unload); `tools/rpibtatt.c` with `socket`, `connect`, `send`, `recv` and `poll` replaced by a scripted peer and a stand-in `<bluetooth.h>` (129: socket address, PDUs sent, answers and ATT errors, peer PDUs in between, malformed PDUs, timeout, closed channel, every failing call, usage) |

Line coverage is measured per source file: 100% of the lines of each of the 22 files (13 in `driver/h4frame.c`, `driver/pl011regs.c`, `driver/auxmu.c` and `lib/` (with `lib/btatt.c`), 2 in `driver/rpi5bt/`, 2 host-built tools, 7 FreeBSD-only files on stubs (with `tools/rpibtatt.c`)). The host-built files also have the limit enforced by `make coverage` (100% for `h4frame`, `auxmu`, `pl011regs`, `bthci`, `btaddr`, `hcd`, `btplan`; 98% for the rest, `btboard`, `rpibtfw` and `rpibtprobe` included); the stub coverage run enforces 98%. `make coverage` also counts the lines of the on-board test scripts and of `rc.d/rpibt` (98%; 100% each on the last run).

What the host tests do not prove:

- The stubs and the kernel shim are written to the documented interfaces of `libgpio(3)`, `libnetgraph(3)` and netgraph. They prove the logic of the node and the programs, not kernel correctness: locking, mbuf handling and netgraph item rules are shown only by the board run below.
- The kernel side of `rpi5bt.ko` (`driver/rpi5bt/rpi5bt*.c` other than the two rule files, `rpi5bt_afe.c` included) has no host test: it was only parsed against the 15.1 headers with a host compiler ([pi5.md](pi5.md) section 4).
- The simulated radio answers what the project expects. It is not the chip: timing, byte patterns and quirks of the real radio are not tested.

## 2. Board run of 2026-12-03, simulated radio

Board: Pi Zero 2 W, FreeBSD 15.1-RELEASE-p7, GENERIC, with the owner's consent. The radio itself was in reset and its UART is the system console there, so a script answering HCI commands on a pseudo-terminal stood in for it. Everything above the tty was real: `ng_tty`, `ng_h4`, `ng_hci`, `ng_l2cap`, `hccontrol`, `rc.d/bluetooth`.

| Check | Result |
| --- | --- |
| Build of `ng_h4.ko` and the four programs with `-Werror` | built on the Zero 2 W and on a Pi 5 (GENERIC); on a Pi 4 in a later run (section 2c) |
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

Reading: the stop comes where the kernel starts taking interrupts, right after both changes. Section 2e separates the two: the boot stops only when `uart_mu` attaches to the mini UART, and `core_freq=250` with the overlay alone boots.

The FreeBSD loader's prompt is on the PL011 (the stock boot prints `Booting [/boot/kernel/kernel]` and `Using DTB provided by EFI` there), so a boot that stops can be stopped at the loader with a listener started before power-on and undone without taking the card out.

Left on the board: `/boot/msdos/overlays/rpibt-miniuart.dtbo` (unused while no `dtoverlay=` line names it) and `/boot/msdos/config.txt.rpibt-mini` (the configuration above). `config.txt` is the stock file.

## 2c. Board run on the Pi 4: build, power line, no radio UART yet

Pi 4 Model B, FreeBSD 15.1-RELEASE-p7 GENERIC, `config.txt` unchanged (`dtoverlay=disable-bt`), with the owner's consent to load modules. The board's only network is Wi-Fi through the sibling project's driver `cywfm`, which stayed loaded and untouched throughout. Another project was building modules on the board at the time; nothing of it ran during the steps below.

| Check | Result |
| --- | --- |
| Build of `ng_h4.ko` (`make SYSDIR=/root/src151/sys`) and the four programs with `-Werror` | built, no warning |
| `kldload` and `kldunload` of `ng_h4` | 5 of 5 |
| `rpibtpower -f /dev/gpioc1 -p 0 -H -I`: `on`, `status` 1, `off`, `status` 0 | 1 of 1 |
| `rpibtpower ... cycle`, `status` 1, `off`, `status` 0 | 5 of 5 |
| The same with `-R /dev/gpioc0 -r 31`: pin 30 (the radio's RTS) low while powered, high after `off` | 5 of 5 |
| `radio-test.sh -s power -n 5` with `RPIBT_POWER_PIN=0 RPIBT_POWER_FLAGS="-H -I" RPIBT_GPIO_DEVICE=/dev/gpioc1 RPIBT_RTS_PIN=31` | 5 of 5 cycles ok (first board run of the script); without `RPIBT_ALLOW_CONSOLE=1` it refuses, exit 2, since `/dev/cuau0` is the console |
| Wi-Fi before and after every block: `wlan0` associated, address kept, `hw.cywfm.restarts` 0, `recover` 0, `fault` none, ping to the gateway | unharmed, 5 of 5 blocks. Two ping sets of 5 lost 2 and 3 packets, one of them before the power line was touched; the link was at RSSI -66 to -69 on channel 11 |

Two facts from the run are in [hardware.md](hardware.md) section 3.2: the off state of the power line is an output driven low, since an input lets the radio power up; and the UART, pin and `rclk` reads of section 8.

Not run: `rpibtprobe`, `rpibtfw`, `rpibtattach`, `rc.d/rpibt`. With `disable-bt` the radio's PL011 is the console and pins 30 to 33 are inputs, so no byte can reach the radio. Freeing the UART needs a `config.txt` change and a reboot, and that is done on this board only while its serial console answers: the board has no other way in if Wi-Fi does not come back. The console adapter was not connected to the host during this run.

## 2d. Why the PL011 sends nothing (not run)

Settles U12 and U13 of [uart-speed.md](uart-speed.md) section 6 with the diagnostic module `rpibtuart` (section 5c there). Needs the owner's consent for the `config.txt` change and for loading a module. Built on the Zero 2 W with `-Werror` against its `/usr/src/sys`; never loaded.

1. Route B with the clock overlay, as in section 2a: `cp /boot/msdos/config.txt.rpibt-pl011 /boot/msdos/config.txt` (stock copy in `config.txt.rpibt-bak`), reboot. Check `sysctl kern.console` names `ttyu1` and `dev.uart.0.rclk` is 48000000.
2. Build and load: `make module-uart && kldload driver/rpibtuart/rpibtuart.ko` ([rpibtuart(4)](../man/rpibtuart.4)).
3. Before any open: `sysctl hw.rpibtuart.regs hw.rpibtuart.fw`. Note `fw.power`, `ibrd`, `cr`.
4. Radio on and one exchange: `rpibtpower -f /dev/gpioc0 -p 42 -R /dev/gpioc0 -r 31 cycle`, then `rpibtprobe -d /dev/cuau0` (expected to time out as before).
5. Right after, twice one second apart: `sysctl hw.rpibtuart.regs`. Reading: `ibrd=26 fbrd=2` and `uarten=1 txe=1` confirm FreeBSD's settings (rows 1 and 2 of section 5b); `txfe=0` in both reads with `txpend` means bytes are stuck in the FIFO; `txfe=1` means they left it.
6. If step 3 showed `fw.power=... on=0`: `sysctl hw.rpibtuart.poweron=1`, then `sysctl hw.rpibtuart.fw` and steps 4 and 5 again. Bytes leaving now is the workaround of [uart-speed.md](uart-speed.md) section 7.
7. `kldunload rpibtuart`, `rpibtpower ... off`, restore `config.txt` from `config.txt.rpibt-bak`, reboot.

Record for each step the full sysctl output; the line `findings=` is the short answer.

## 2e. Board run: the mini UART route on the Zero 2 W

Pi Zero 2 W, FreeBSD 15.1-RELEASE-p7 GENERIC, route A of [hardware.md](hardware.md) section 5 ([dts/rpibt-miniuart.dtso](../dts/rpibt-miniuart.dtso) and `core_freq=250` in `config.txt`), with the owner at the board and a listener on the PL011 console (GPIO 14/15) started before every power-on. Every boot of the B rows was stopped at the loader's `OK` prompt; the N rows further down are normal boots. Results are measured on the board **[R]** unless marked. This is the first exchange with the real radio in the project. The reasoning behind the steps is in [hardware.md](hardware.md) section 5, "Route A and `uart_mu`" (U17).

The FreeBSD loader shows "Hit [Enter] to boot immediately, or any other key for command prompt." (`stand/common/boot.c:216`) or, with the boot menu, the entry "Escape to loader prompt" (`stand/lua/menu.lua:320-327`) **[F]**. Everything set at its `OK` prompt lasts for that boot only. A loader variable set with `set` reaches the kernel environment, so `hint.uart.1.disabled=1` keeps `uart` off unit 1 (`kern/subr_bus.c:2608`) and `hw.rpibtaux.mode` sets the tunable **[F]**.

Load the module with `load /boot/modules/rpibtaux.ko`. `enable-module rpibtaux` prints "rpibtaux will be loaded", but a following `boot` starts without it: the Lua loader has loaded the kernel and the configured modules before the countdown (the "Loading kernel..." and "Loading configured modules..." lines come before "Hit [Enter] to boot immediately") **[R: console]**. The loader on this board drops characters typed in a burst on the serial console: type slowly.

**Before the first reboot** (stock `config.txt`, Wi-Fi up):

| # | Step | Expected | Result |
| --- | --- | --- | --- |
| P1 | build from the commit: `cd driver/rpibtaux && make > build.log 2>&1; tail -n 3 build.log` | `rpibtaux.ko`, no warning (`-Werror`) | built, no warning. Also built on the Pi 4 and the Pi 5; `ng_h4`, `rpibtaux`, `rpibtuart`, `rpi5bt` and the five programs build on all three boards |
| P2 | `kldload ./rpibtaux.ko; dmesg \| tail -n 1; kldunload rpibtaux`, 10 times | 10 of 10 `rpibtaux: verdict=late mode=0`, nothing else touched | 10 of 10 |
| P3 | `make install` at the root, as root (puts `rpibtaux.ko` and `ng_h4.ko` in `/boot/modules`; owner's consent: files there, inert unless loaded at the prompt) | file present, `loader.conf` unchanged | present |
| P4 | `ls /boot/msdos/config.txt.rpibt-bak /boot/msdos/config.txt.rpibt-mini /boot/msdos/overlays/rpibt-miniuart.dtbo` | all three present (left by section 2b) | present |

**Boots with the overlay** (`cp /boot/msdos/config.txt.rpibt-mini /boot/msdos/config.txt`, then `shutdown -r now`). Each row is one power-on, stopped at the loader prompt:

| # | At the `OK` prompt | Expected | Result | Way back |
| --- | --- | --- | --- | --- |
| B1 | `set hint.uart.1.disabled=1`, `boot` | boots: the stop needs `uart_mu` attached, so `core_freq=250` and the overlay alone are fine. Stops: the cause is elsewhere; end the session | boots, 1 of 1, Wi-Fi associated, `uart0` (PL011) the console | boots: next step, or `cp /boot/msdos/config.txt.rpibt-bak /boot/msdos/config.txt`. Stops: the SD card in another computer, restore `config.txt.rpibt-bak` as in 2b |
| B2 | `set hint.uart.1.disabled=1`, `load /boot/modules/rpibtaux.ko`, `boot` | `dmesg \| grep rpibtaux`: `verdict=report`; `enables` bit 0 (is the mini UART on), `stat` bits 19-16 (bytes in the receive FIFO), bit 4 (overrun), `baud` (0 = 31.25 Mbaud) | `rpibtaux: verdict=report mode=0 irq=0x0/0x0 enables=0x0/0x0 ier=0x0 cntl=0x0/0x0 stat=0x0/0x0 baud=0 rate=31250000`: the enable bit is clear, nothing in the FIFO | as B1 |
| B3 | `load /boot/modules/rpibtaux.ko`, `set hw.rpibtaux.mode=1`, `boot` | boots with `uart1` attached; `verdict=quiet`, `cntl` bit 0 cleared (`0x3/0x2`) | **not run, on purpose**: mode 1 acts only when the enable bit is set ([rpibtaux(4)](../man/rpibtaux.4)); with it clear the boot would stop as in 2b, and only a power cut gets out | stops: power-off, then B1 to get in and restore `config.txt` |
| B4 | `load /boot/modules/rpibtaux.ko`, `set hw.rpibtaux.mode=2`, `boot` (`uart1` attached) | `verdict=enable+quiet`, `enables=0x0/0x1`, `cntl=.../0x2` | boots; `rpibtaux: verdict=enable+quiet mode=2 irq=0x0/0x0 enables=0x0/0x1 ier=0x0 cntl=0x0/0x2 stat=0x0/0x1034f baud=0 rate=31250000`, then `uart1: <BCM2835 Mini-UART> mem 0x7e215040-0x7e21507f irq 14 on simplebus0`; Wi-Fi associated | stops: power-off, then B1 |
| B5 | after B4 booted: `rpibtpower -f /dev/gpioc0 -p 42 on`, then `rpibtprobe -d /dev/cuau1`; then `rpibtpower -f /dev/gpioc0 -p 42 -R /dev/gpioc0 -r 31 cycle` and the probe again | the first HCI exchange on the mini UART | without RTS: no answer, 0 of 4 commands (`uart1` took 415 interrupts). With pin 31 driven low across the power cycle the radio answers: reset ok, HCI version 7, revision 0x0000, LMP 7 subversion 0x2209, company 0x000f, patch file `BCM43430A1.hcd`, name `BCM43430A1`, default address (the radio has none of its own) | `rpibtpower -f /dev/gpioc0 -p 42 off` |
| B6 | the B4 configuration three times in a row (three power-ons) | 3 of 3 boots, same register line | 3 of 3 boots, the same `rpibtaux` line each time, the radio answers `reset=ok` after each | as B4 |
| B7 | after B5, nothing holding `/dev/cuau1`: `vmstat -i \| grep uart1`, `rpibtpower -f /dev/gpioc0 -p 42 off`, `sleep 10`, `vmstat -i \| grep uart1` | a rise of about 115200 / 10 per second means the radio pulls RX low when off (U17); no rise means the guard below is not needed | count 1120 before and 10 s after, rise 0 | `rpibtpower ... on` |
| B8 | `rpibtpower -f /dev/gpioc0 -p 42 on`, `rpibtprobe -d /dev/cuau1`, then `sysctl hw.rpibtaux.quiet=1`, `dmesg \| tail -n 1`, `rpibtpower ... off`, `vmstat -i` twice 10 s apart; then a second power cycle and probe | `rpibtaux: quiet cntl=0x3/0x2`; the `uart1` count stays; the second probe answers (the open turns the receiver on again) | the probe answers; `rpibtaux: quiet cntl=0x3/0x2`; count 1812 and 1812 over 10 s with the radio off; the probe after the second power cycle answers | power on and reboot |
| B9 | `/etc/rc.conf.d/rpibt` with `rpibt_tty="/dev/cuau1"`, `rpibt_rx_quiet="YES"`, `rpibt_rts_pin="31"` (the owner writes it); `service rpibt onestart`, `hccontrol -n ubt8hci read_bd_addr`, `service rpibt onestop`, five times | 5 of 5 cycles; after each `onestop` a `rpibtaux: quiet` line and no rise of the `uart1` count | see below | `service rpibt onestop`, `rm /etc/rc.conf.d/rpibt` |

**What B9 showed.** `service rpibt onestart` loads the patch: LMP subversion 0x2209 and HCI revision 0x0000 before, 0x2209 and 0x01fc after, 121 records sent in 3272 to 3278 ms, address set. `service rpibt onestatus` shows node `ubt8` and the `get_stat` counters. `hccontrol -n ubt8hci read_bd_addr` answers, and `read_local_version_information` reports HCI 4.1 [0x7], revision 0x1fc, LMP 4.1 [0x7], sub-version 0x2209, Broadcom [0x0f]. Six start and stop cycles in all: start, `read_bd_addr` and stop 5 of 5 in the counted block (one more before it), a `rpibtaux: quiet` line after each stop 5 of 5, the `uart1` count flat for 5 s after each stop 5 of 5. Modules loaded while it runs: `rpibtaux`, `ng_h4`, `ng_hci`.

**What the run settles** (U17 of [hardware.md](hardware.md)):

- On route A the firmware leaves the mini UART's enable bit in `AUX_ENABLES` clear at boot (B2; measured).
- The boot stop of section 2b needs `uart_mu` attached: with `uart1` disabled the same configuration boots (B1; measured).
- With `rpibtaux` in mode 2 (set the enable bit, then turn the receiver off) the boot passes, 4 of 4 boots with B6 (B4, B6; measured). Which half of mode 2 removes the stop was not separated **[U]**: the reading that the stop comes from `uart_mu` attaching while the enable bit is clear is an inference, not proven.
- With the radio off its TX line does not pull the mini UART's RX low: the `uart1` count did not rise in 10 s (B7; measured). The receive storm of the earlier hypothesis does not happen on this board.
- The radio answers on the mini UART only with RTS (pin 31) low (B5; measured). `rc.d/rpibt` needs `rpibt_rts_pin="31"` on this route.

Opening `/dev/cuau1` turns the receiver on (`uart_mu_param`, `uart_dev_mu.c:201`), and the close does not turn it off again. `uart_tty_close` only drops flow control and the modem lines (`uart_tty.c:177-195`), `uart_mu`'s `setsig` is empty (`uart_dev_mu.c:452-457`), the receive interrupt stays enabled from attach (`:313-316`), and while the tty is closed `uart_intr_rxready` throws every byte away (`uart_core.c:359-362`) **[F]**. After the last close, `sysctl hw.rpibtaux.quiet=1` turns the receiver off again (B8, measured; [rpibtaux(4)](../man/rpibtaux.4)), and `rc.d/rpibt` with `rpibt_rx_quiet="YES"` does that before every power-off (B9, measured; [rpibt(8)](../man/rpibt.8)). On this board the guard is not needed to keep the interrupt count flat (B7); it is kept as a precaution.

**A permanent mini UART route.** With the overlay in `config.txt` and no loader entries, a normal boot attaches `uart1` without `rpibtaux` and stops as in 2b **[U]**: not run, read from B1 and B4. The route needs two lines in `/boot/loader.conf`: `rpibtaux_load="YES"` and `hw.rpibtaux.mode="2"`. With the owner's consent they are on the board, together with the overlay and `core_freq=250` in `config.txt` and an `/etc/rc.conf.d/rpibt` holding `rpibt_enable="YES"`, `rpibt_tty="/dev/cuau1"`, `rpibt_rts_pin="31"` and `rpibt_rx_quiet="YES"`. All three files were written in one step, so the first boot ran the configuration of B4. Measured **[R]**, nothing sent to the console during the boots:

| # | Step | Expected | Result |
| --- | --- | --- | --- |
| N1 | `shutdown -r now`, six times, the loader left to count down | the loader lists `/boot/modules/rpibtaux.ko` under "Loading configured modules...", the boot reaches `login:`, `rpibtaux: verdict=enable+quiet mode=2`, `uart1` attached, the PL011 the console | 6 of 6 (five counted, one more to leave the board in this state); the same `rpibtaux` line as in B4 each time; `kern.console` `ttyu0`; Wi-Fi associated 6 of 6; about 35 s from the kernel start to an ssh login |
| N2 | after each boot, without starting anything by hand: `service rpibt status`, `hccontrol -n ubt8hci read_bd_addr`, `read_local_version_information` | `rc.d/rpibt` has started the radio at boot | 6 of 6: `rpibt is running (node ubt8)`, the address read, HCI revision 0x1fc, LMP sub-version 0x2209 |
| N3 | `/var/log/messages` around each shutdown | a `rpibtaux: quiet cntl=0x3/0x2` line from the stop | 5 of 5 shutdowns that had the module loaded. The shutdown out of the stock configuration (module not loaded yet, `rpibt_rx_quiet="YES"` already written) warned "receiver not quieted, radio left powered", as [rpibt(8)](../man/rpibt.8) says it does |
| N4 | `vmstat -i \| grep uart1` twice 10 s apart: stack running, after `service rpibt stop`, after `start` | no rise while nothing is sent | rise 0 in each of the three. One stop and start, patch load included, adds about 418 thousand `uart1` interrupts: the transmit path of `uart_mu`, see below |
| N5 | way back: stop the next boot at the `OK` prompt, `set hint.uart.1.disabled=1`, `boot` | boots without `uart1`; `rpibt` does not start; the files can be restored | 1 of 1: `login:` reached, no `uart1` line, only `/dev/cuau0`, `rpibt is not running`, Wi-Fi associated. The normal boot after it is the sixth of N1 |

**Where the `uart1` interrupts come from.** Stack running, radio patched, 115200 bit/s. Bytes from `ngctl msg ubt8: get_stat` (H4 indicator included), interrupts from `vmstat -i`, then the same loops once more under `dtrace` (`fbt` on `uart_mu_bus_ipend` return value, `uart_mu_bus_transmit`, `uart_mu_bus_receive`, `uart_intr`; `dtraceall` loaded for the run and unloaded after it) **[R]**:

| Load | Sent, bytes | Received, bytes | `uart1` interrupts | Under `dtrace`: `transmit`, `receive`, `ipend` = 0 |
| --- | --- | --- | --- | --- |
| nothing, 10 s | 0 | 0 | 0 | not run |
| 100 × `hccontrol read_bd_addr` | 400 (4 each) | 1300 (13 each) | 11423 | 100, 1300, 2897 |
| 20 × `hccontrol change_local_name` with 248 characters | 5040 (252 each) | 140 (7 each) | 68794 | 640, 140, 12139 |

Under `dtrace` every `uart_intr` call ends with one `ipend` of 0, and the counts of `uart_intr` and of `vmstat -i` agree. Each received byte takes one interrupt and one `receive` call. Each `transmit` call (up to 8 bytes, the FIFO size `uart_mu_bus_probe` sets) is followed by one `ipend` returning `SER_INT_TXIDLE`. Everything else is an interrupt with nothing to do: about 100 for each transmit batch of 4 bytes and about 106 for each batch of 8 bytes (without `dtrace`; 15 and 18 with it, since the probes slow each pass). The count per batch does not grow with the batch, so the empty interrupts fill a fixed time after each batch, not one byte time each.

The source says which time **[F]**: `uart_mu_bus_ipend` reads `AUX_MU_IIR_REG`; on the transmit cause it reports `SER_INT_TXIDLE` and turns the transmit interrupt off only when `AUX_MU_LSR_REG` has `LSR_TXIDLE` (bit 6: FIFO empty and the shifter idle), and otherwise returns 0 with the interrupt left on (`uart_dev_mu.c:386-395`). `uart_intr` returns on the first `ipend` of 0 (`uart_core.c:433`), and the level interrupt is taken again at once. Between the FIFO running empty (`LSR_TXEMPTY`, bit 5) and the last stop bit, one frame time (10 bits, 87 µs at 115200), the handler runs about 100 times, under 1 µs a pass (derived). `uart_dev_ns8250.c:820-821` reports `SER_INT_TXIDLE` on the transmit cause without waiting for the shifter.

Reading: a cost of `uart_mu`, not of this project and not an error. No byte is lost and the H4 counters show no error; the CPU spends one frame time in the handler per 8 bytes sent, about one eighth of a core while the radio is sent data at 115200 (derived). A patch load sends about 30 KB in about 3800 batches, so about 400 thousand empty interrupts, which agrees with the 413 to 419 thousand per start measured in N4, 2f and 2g (derived). The cost per byte falls with the speed, since the frame time shrinks. Testing `LSR_TXEMPTY` instead removes the empty interrupts but breaks the link to a peer; that change was tried on the board and withdrawn (section 2j).

**State left on the board:** the permanent route above. To undo it: `cp /boot/loader.conf.pre-miniuart-perm /boot/loader.conf`, `cp /boot/msdos/config.txt.rpibt-bak /boot/msdos/config.txt`, `rm /etc/rc.conf.d/rpibt`, `shutdown -r now`; restore `config.txt` first or together with `loader.conf`, never `loader.conf` alone. If a boot stops, N5 gets in.

**Pi 4 and Pi 5.** Everything installed with `make install` (the Pi 5 also `make install-pi5`); `kldload` and `kldunload` of `ng_h4` 10 of 10 on each of the three boards. The Pi 4's radio ran later on the same route (section 2m); the Pi 5's has not.

## 2f. Board run: ten patch loads with fw-test.sh on the Zero 2 W

Same board and route as 2e (FreeBSD 15.1-RELEASE-p7 GENERIC, radio on the mini UART, `/dev/cuau1`, 115200 bit/s), the installed programs, `service rpibt` stopped for the run and started again after it. Measured **[R]**.

`sh fw-test.sh -n 10 -d /dev/cuau1 -r 31`: each cycle powers the radio with pin 31 low, runs `rpibtprobe -q` and `rpibtfw -q -S auto`, and powers it off.

| Check | Result |
| --- | --- |
| `probe` | 10 of 10 `reset=ok` |
| `patch` | 10 of 10 `result=ok`, 121 records each, file `BCM43430A1.hcd` |
| `consistent` | 10 of 10: LMP subversion 0x2209 before and after, the same file, record count and address in every cycle |
| time | 3272 ms minimum, 3273 ms maximum |
| address | under the prefix d8:3a:dd, the same in every cycle |

Three more loads by hand, outside the count: one with `rpibtfw -v` (3547 ms with the trace printed), one with `rpibtfw -q` (3284 ms), and the start of `service rpibt` afterwards (3272 ms). All `result=ok`.

What the trace and the probes around it add ([chip.md](chip.md) section 10 has the bytes):

- `rpibtprobe` before the patch: HCI revision 0x0000, name `BCM43430A1`, address aa:aa:aa:aa:aa:aa, reported as a default. After the patch: HCI revision 0x01fc, name `BCM43438A1 37.4MHz Raspberry Pi 3-0141`, `addressDefault=0`.
- `rpibtfw` sent no Write_BD_ADDR: the address after the patch is the radio's own. `-S auto` looked up the serial and had nothing to do with it. "Address set" in the B9 text of 2e reads the same line of `rpibtfw`, so it was this address then too.
- After 10 s with nothing sent, pin 31 still low, the radio answered `rpibtprobe`, 1 of 1.
- The `-q` keys the scripts read are the ones the programs print against the real radio. `rpibtprobe -q`: `reset`, `hciVersion`, `hciRevision`, `lmpVersion`, `lmpSubversion`, `company`, `patch`, `address`, `addressDefault`, `name`. `rpibtfw -q`: `result`, `lmpSubversionBefore`, `hciRevisionBefore`, `lmpSubversionAfter`, `hciRevisionAfter`, `recordsSent`, `address`, `timeMs`.
- The `uart1` interrupt count rose by 4134647 over the ten cycles, about 413 thousand a cycle, and by 0 in 10 s once the stack ran again. The cause is the transmit path of `uart_mu` (2e, "Where the `uart1` interrupts come from").

After the run: `rpibt is running (node ubt8)`, `hccontrol -n ubt8hci read_bd_addr` answers, HCI revision 0x1fc, Wi-Fi associated.

## 2g. Board run: stack-test.sh and the first inquiry on the Zero 2 W

Same board and route as 2e and 2f, with the permanent configuration: the stack started at boot, `/etc/rc.conf.d/rpibt` as in 2e. Measured **[R]**.

`sh stack-test.sh -I`, twice: `service rpibt onestart`, ten `hccontrol read_bd_addr`, `get_stat`, ten cycles of `onestop`, `onestart` and one read each, `get_stat` again, then one `hccontrol inquiry`. The first run used the scripts as installed, the second the corrected counter reader described below.

| Check | Run 1 | Run 2 |
| --- | --- | --- |
| `start` | 1 of 1 | 1 of 1 |
| `readBdAddr`, `addressStable` | 10 of 10, 10 of 10 | 10 of 10, 10 of 10 |
| `stopClean` (node gone after `onestop`) | 10 of 10 | 10 of 10 |
| `cycle` (`read_bd_addr` after `onestart`) | 10 of 10 | 10 of 10 |
| `counters`, `countersAfter` | 1 of 1, 1 of 1 | 1 of 1, 1 of 1 |
| error counters before and after | 0 and 0 | 0 and 0 |
| `inquiry`, responses | 1 of 1, 2 | 1 of 1, 2 |
| time | 57.6 s | 57.8 s |

Eleven starts per run, 22 in all, each ending with a controller that answers `read_bd_addr`; the address stays the same (prefix d8:3a:dd). The inquiry finds two phones in the room, class 5a:02:0c, `Inquiry complete. Status: No error [00]`; the same answer once more by hand between the runs. Packets after the last start: 10 received and 10 sent; before the cycles 19 and 19.

**What `ngctl` prints.** The `get_stat` reply on the board leaves out every counter that is zero: `Args: { bytesRecv=144 pcktsRecv=14 bytesSent=303 pcktsSent=11 }`, and after `reset_stat` only `Args: {}`. The scripts expected all eleven names. In run 1 `stack-test.sh` printed empty `DropsIn` and `DropsOut` keys, `link-test.sh` would have failed its counter checks on a clean link, and `radio-test.sh` would have failed every `attach` cycle as `counters-parse`. Now one reader in `tools/bt-test-lib.sh` takes an absent counter as 0 and needs only the `Args:` line; run 2 shows `beforeDropsIn=0 beforeDropsOut=0`.

The `uart1` interrupt count rose by 4612494 over the eleven starts of run 2, about 419 thousand per start, the same rate as in 2e and 2f; the cause is in 2e, "Where the `uart1` interrupts come from".

After the runs: `rpibt is running (node ubt8)`, no new kernel messages besides the `rpibtaux: quiet` lines, Wi-Fi associated.

## 2h. Board run: a data link to a phone on the Zero 2 W

Same board, route and permanent configuration as 2g. The peer is an Android phone (prefix 48:01:c5) that the inquiry finds; the owner at the phone. Measured **[R]**.

**`link-test.sh` with pairing.** `RPIBT_L2PING_FLAGS=-f sh link-test.sh -a <phone>`: `start`, `countersBefore` and `pairing` pass. The pairing ping, with authentication on, gets its reply after 17.3 s: `hcsecd` answers the `PIN_Code_Request` with `0000`, the owner types `0000` on the phone, and a `Link_Key_Notification` follows. The 1000-packet `l2ping` after it does not finish. Every 8 to 10 replies the phone closes the link: one reply comes back as `0 bytes ... result=0x13` (remote user terminated connection), the next one after 5 to 10 s. On each new connection the controller asks for the link key, `hcsecd` sends the stored key, the phone rejects it and a new `PIN_Code_Request` follows, and the phone asks its owner for the PIN again. Over about ten minutes: 152 replies, 15 disconnects, 30 PIN requests. The phone does not keep the bond; the cause was the missing SDP server on the board (section 2i). The run was stopped by hand (exit 130). The script cleaned up only after its foreground `l2ping` was killed, because `sh` defers a trap until the foreground command exits. After that the board had no `hcsecd`, no `l2ping` and no work directory, and the stack was running as before.

**Without authentication**, by hand, with `write_authentication_enable 0` and no `hcsecd`:

| Step | Result |
| --- | --- |
| `l2ping -c 1000 -f` | 1000 of 1000 replies, `result=0`; round trip mean 34.1 ms, median 30.0, 95th percentile 76.2, maximum 804.1 |
| `ng_h4` packets over the run | 1509 received, 1005 sent |
| `sdpcontrol browse` | 14 records |
| 10 cycles: `l2ping -f` in the background for 4 s, `get_stat`, `onestop`, `onestart`, `read_bd_addr` | 10 of 10, same address each time; 0 to 127 replies in the 4 s before each stop (0 when the connection was not up yet) |
| `l2ping -c 20 -f` after the cycles | 20 of 20 |
| `badIndicator`, `oversize`, `skipped`, `idleResets`, `dropsIn`, `dropsOut`, `errorsOut` | absent from every `get_stat` reply, that is 0 (see 2g) |

During the stops the kernel logs `ng_l2cap_lp_con_req: ubt8l2cap - hook "hci" is not connected or valid` and `unable to send LP_ConnectReq message, error=57` for the background `l2ping`: the stack below the L2CAP node has gone, which is expected. Nothing else besides the `rpibtaux: quiet` lines.

Not run in this session: a pairing that holds, and the serial link (`rfcomm_sppd`) with 1 MB each way.

## 2i. Board run: a pairing that holds, and the RFCOMM listener

Same board, route, configuration and phone as 2h; the owner at the phone. Measured **[R]** unless marked.

**Why the phone dropped the bond.** The board ran no `sdpd`. After pairing, the phone runs a service search over SDP; with no SDP server on the board it gets no answer and removes the bond, and the next connection fails with 0x06 (key missing). A Secure Simple Pairing without `sdpd` ended the same way: key stored on the board, then 0x06 on the next connection, the board gone from the phone's list. With `sdpd -d` running, the same phone keeps the bond. Two pairings, the phone's entry for the board forgotten before each:

| Pairing | Result |
| --- | --- |
| Secure Simple Pairing (numeric comparison, driven by a test program over the raw HCI socket; `hcsecd` stores the key) | key type 0x05; the phone runs its SDP search and closes the link (0x13); the next connection authenticates with the stored key (status 0); `l2ping -c 5 -f` 5 of 5 |
| Legacy PIN through `hcsecd` (`write_authentication_enable 1`, PIN typed on the phone) | one `PIN_Code_Request` in all; reconnects served by `Link_Key_Reply`; `l2ping -c 30 -f` 30 of 30 |

So the pairing method was not the cause, and `hcsecd` with a PIN is enough. Two facts from the SSP attempt: `hcsecd` of 15.1 handles only `PIN_Code_Request`, `Link_Key_Request` and `Link_Key_Notification` (its strings; no IO capability or user confirmation), and once simple pairing is on, the controller pairs only when the host sends `Authentication_Requested` on the connection: `write_authentication_enable 1` alone gave a connection without pairing.

**`link-test.sh` with pairing**, now starting `sdpd` itself: `RPIBT_L2PING_FLAGS=-f sh link-test.sh -a <phone>`, the key from the legacy pairing stored: 9 of 9 checks, `sdpServer=started`, `pairing` 1 of 1 without a prompt on the phone, `l2ping` 1000 of 1000 (mean 39.3 ms), `sdpRecords=14`, `cycleUnderTraffic` 10 of 10, `dropsIn`, `dropsOut` and the cycle sums 0.

**`rfcomm_sppd -S -c 3` (board as server): the phone cannot connect.** The service record is in `sdpd` (Serial Port 0x1101) and the phone finds it, but every attempt fails. `btsockstat -p l2cap` shows one L2CAP socket on PSM 3 per attempt, OPEN or CLOSED, each with 4 bytes in Recv-Q (the size of an RFCOMM SABM frame on DLCI 0), and `btsockstat -p rfcomm` shows the listener with no session. The RFCOMM layer never accepts these connections. Read in the source **[F]**: `ng_btsocket_rfcomm_session_create()` sets the upcall with `soupcall_set(l2so, SO_RCV, ...)` (`sys/netgraph/bluetooth/socket/ng_btsocket_rfcomm.c:1290`) and then calls `solisten()` on the same socket (`:1344`). `solisten_proto()` turns the socket into a listener, whose receive buffer shares a union with the listen fields, and sets `sol_upcall = NULL` (`sys/kern/uipc_socket.c:1478-1535`, `sys/sys/socketvar.h:158-210`). The listener therefore gets no upcall when a connection arrives, and the RFCOMM task, which runs only on upcalls, never calls `ng_btsocket_rfcomm_session_accept()`. The same union explains the nonsense Recv-Q that `btsockstat` prints for the listening socket. The fix would be `solisten_upcall_set()` after `solisten()` (`uipc_socket.c:4945`), and no `soupcall_clear(SO_RCV)` on a listening socket (`ng_btsocket_rfcomm.c:1052,1376`); not written or built. The board as client (`rfcomm_sppd -a`) does not go through the listener; that run follows.

**`rfcomm_sppd -a` (board as client), 1 MB each way.** On the phone, a test program (built for this run, driven over ADB) listens on the Serial Port service, sends a 1 MB file of random bytes and writes what it receives to another file; its RFCOMM channel is read from the phone's SDP record (`sdpcontrol -a <phone> search SP`) before each run, because the phone assigns it anew at each listen. On the board, `rfcomm_sppd -a <phone> -c <channel>` with stdin and stdout on files; 1 MB of `/dev/random` from the board. Both sides compared with SHA-256:

| Direction | Result |
| --- | --- |
| phone to board alone | 1 048 576 bytes in 95 s, identical; `ng_h4` error counters stay 0 |
| board to phone alone | 1 048 576 bytes in 95 s, identical; `ng_h4` error counters stay 0 |
| both at once, twice | stalls: the board receives 18 432 bytes, the phone 24 369, both times; `ng_h4` counts `badIndicator` 346 and 127, `skipped` 2 and 3, `oversize` 1 and 0. The board's `ubt8hci` then answers, but the next `rfcomm_sppd` fails with `Device busy` until the stack is stopped and started |

About 11 KB/s in one direction is close to the 11.5 KB/s that 115200 bit/s carries. The duplex loss is bytes lost on the board's receive side while it also transmits, which fits the mini UART route: no flow control, an 8-byte receive FIFO, and the transmit interrupt that `uart_mu` leaves on for about 100 empty passes per batch (section 2e). That the loss happens in the UART and not higher up is an inference **[U]**. Section 2j repeats the run on the patched driver and finds the same stall.

`rfcomm_sppd` in stdin/stdout mode writes `(null)` and a newline to stdout when the link closes: 7 bytes at the end of every received file, after the data (the first 1 048 576 bytes match). The cause is in section 2l.

Afterwards: no `hcsecd`, `sdpd`, `l2ping` or `rfcomm_sppd` left running, debug levels back to 3, the stack stopped and started again and answering, the phone's key kept in `/var/db/hcsecd.keys`.

## 2j. Board run: the mini UART patch as a module, and the duplex stall again

Same board, route and phone as 2i. Measured **[R]** unless marked.

**The patch as a module.** uart(4) and `uart_mu` are compiled into GENERIC (`kldstat -v` lists `simplebus/uart`), so the stock `uart.ko` cannot be loaded beside them. [rpibtmu(4)](../man/rpibtmu.4) is `uart_dev_mu.c` from the board's source tree with [patches/uart_dev_mu.diff](../patches/uart_dev_mu.diff) applied at build time, under a driver name of its own. The built-in driver wins every normal probe (both return 0 and the first driver in the list takes the device, `kern/subr_bus.c:747,1738` **[F]**), so the module probes with `BUS_PROBE_NOWILDCARD` and takes the mini UART only when told to:

```sh
service rpibt onestop
kldload ./rpibtmu.ko
devctl set driver -f uart1 rpibtmu
devctl detach rpibtmu1 && devctl attach rpibtmu1   # the tty, see below
service rpibt onestart
```

The first attach creates no `/dev/cuau1`: the name of the old tty is still in devfs within the same `devctl` call, and `tty_makedevf()` asks for `MAKEDEV_CHECKNAME` (`kern/tty.c:1406` **[F]**) and `uart_tty_attach()` ignores the error. The device keeps its fixed class across `devctl detach`, and the second attach creates `cuau1`: 7 of 7 switches to the module, 3 of 3 back. Way back: `devctl set driver -f rpibtmu1 uart`, then the same detach and attach of `uart1`, then `kldunload rpibtmu`. While the radio is on `rpibtmu1`, `hw.rpibtaux.quiet` finds no `uart` unit and `rc.d/rpibt` with `rpibt_rx_quiet="YES"` refuses to power the radio (`stage power failed`); the runs below used `rpibt_rx_quiet="NO"` for the session.

**Three changes, measured one at a time.** The patch first carried three changes: the receiver off at attach (1), the divisor as the BCM2835 manual gives it (2), and a third in `uart_mu_bus_ipend()` that reported the transmitter idle on `LSR_TXEMPTY` instead of `LSR_TXIDLE`. With all three:

| Load | Built-in driver (2e to 2g) | With the third change |
| --- | --- | --- |
| one start, patch load included (121 records) | 413 to 419 thousand interrupts, 3272 ms | 4901 interrupts, 3245 ms |
| 100 × `hccontrol read_bd_addr` | 11423 | 1400 |
| 20 × `hccontrol change_local_name`, 248 characters | 68794 | 780 |
| `stack-test.sh -I` | 4.6 million, 8 of 8 | 54222, 8 of 8, error counters 0 |
| `l2ping -c 20 -f` to the phone | 20 of 20 | 0 of 20, three runs |

`change_local_name` and `read_local_name` agree for names of 1 to 100 characters, so commands reach the radio intact. Once an ACL connection carries data, the radio stops answering: the connection comes up (handle assigned, the first echo request reported sent by the radio), then nothing more arrives, and every HCI command times out with one transmit interrupt and no receive interrupt each. Even `l2ping -s 1` (14 bytes on the wire) gets no reply. The same `l2ping` on the built-in driver right after: 20 of 20. With changes 1 and 2 only: 20 of 20, `read_bd_addr` answers, 3262 ms per patch load. The third change was taken out of the patch. Why it breaks the link is not known **[U]**. With it, the next batch follows the last byte with no gap; this route has no flow control (the overlay muxes only pins 32 and 33 to the mini UART and leaves CTS and RTS on 30 and 31 alone, [dts/rpibt-miniuart.dtso](../dts/rpibt-miniuart.dtso)), so the radio may lose bytes it cannot take while it serves a link.

**Duplex on changes 1 and 2.** `rfcomm_sppd -a` with 1 MB each way at once, as in 2i: the board receives 18 432 bytes, the phone 24 369, the same numbers as both runs on the built-in driver; `ng_h4` counts `badIndicator` 129 and `skipped` 3, `dev.rpibtmu.1.rx_overruns` stays 0. Both received files match the sent data byte for byte up to where they end: nothing arrives corrupted, the stream stops. The divisor and the receiver change do not affect the stall. Whether the empty transmit interrupts cause it is still open **[U]**: removing them needs a change that leaves a gap between batches, or flow control on this route.

Afterwards: the mini UART back on the built-in `uart1`, `rpibtmu` unloaded, `/etc/rc.conf.d/rpibt` restored, the stack running, Wi-Fi associated.

## 2k. Board run: hardware flow control on the mini UART route

Same board, route and phone as 2j, `rpibtmu` with two test switches (rpibtmu(4)): `hw.rpibtmu.flow` holds bits 2 to 7 of `AUX_MU_CNTL_REG`, ORed in where the driver turns the UART on, so it takes effect at the next open; `hw.rpibtmu.txempty=1` brings back the withdrawn third change of the patch, read at every interrupt. Pins 30 and 31 were muxed by hand with `sysctl dev.gpio.0.pin.30.function=alt5` and the same for 31, and `rpibt_rts_pin` was left empty for the session so that `rpibtpower` does not take pin 31 back as a GPIO. Measured **[R]** unless marked.

**Polarity.** Bit 2 (receive auto flow on RTS) and bit 3 (transmit auto flow on CTS) with each setting of the two assert-level bits, one `service rpibt onestart` each:

| `hw.rpibtmu.flow` | Bits 6, 7 (RTS, CTS level) | Radio start | Pins 30, 31 after |
| --- | --- | --- | --- |
| 0x0c | clear, clear | no answer to Reset | 1, 1 |
| 0x4c | set, clear | no answer to Reset | 1, 0 |
| 0x8c | clear, set | no answer to Reset | 1, 1 |
| 0xcc | set, set | patch loaded, 3262 ms; `read_bd_addr` answers | 0, 0 |

Only 0xcc works: both lines asserted low, as the radio expects. With bit 6 clear the board's RTS (pin 31) stays high and the radio holds its answer; with bit 7 clear the board holds its own transmission. The BCM2835 manual's wording of bits 6 and 7 is easy to read the other way round; the table is the measurement.

**Under flow control (0xcc), the patch without its third change:** a radio start costs 397 thousand interrupts (413 to 419 thousand without flow control, 2e to 2g), `l2ping -c 20 -f` to the phone 20 of 20 in three runs, `rx_overruns` 0.

**The third change under flow control (0xcc, `txempty=1`):** 4901 interrupts per start, 3245 ms, `read_bd_addr` answers, and `l2ping` 0 of 20 in three runs, as without flow control in 2j. Flow control does not explain the dead link. A reading from the source **[F]**: `uart_mu_bus_transmit()` writes the whole batch, up to `sc_txfifosz` = 8 bytes, without checking the FIFO (`dev/uart/uart_dev_mu.c:470-473`), and `LSR_TXEMPTY` (bit 5) means only that the transmit FIFO has room for at least one byte (BCM2835 ARM Peripherals 2.2.2). When a receive interrupt comes during a transmission, `uart_mu_bus_ipend()` with the change reports the transmitter idle, `uart_core` sends the next batch into a FIFO that is not empty, and the bytes beyond its room are lost. A command and its answer do not overlap, so short command traffic survives; on an ACL link both directions are busy. That this is the cause is an inference **[U]**: it fits the data, and no run counted the lost bytes.

**Duplex under flow control (0xcc).** `rfcomm_sppd -a` with 1 MB each way at once, as in 2i and 2j, once: no stall at 18 432 bytes. The board's `rfcomm_sppd` ends on its own after 139 s with 507 784 bytes received (plus the `(null)` and newline it appends), the first 18 432 identical to the earlier run's file. The `ng_h4` node counts 1 082 773 bytes received and 1 050 596 sent in that time and no framing error (`get_stat` shows no error field above zero), `rx_overruns` 0. About 1 MB with ACL, L2CAP and RFCOMM headers reached the board's HCI node, and about half of it reached `rfcomm_sppd`. Section 2l finds where the rest goes. The phone's side could not be read: the ADB link to it dropped during the run.

Afterwards: pin 30 back to input, the mini UART back on the built-in `uart1`, `rpibtmu` unloaded, `/etc/rc.conf.d/rpibt` restored (pin 31 again driven by `rpibtpower`), the stack running, Wi-Fi associated.

## 2l. Board run: where the duplex data goes under flow control

Same board, route and setup as 2k: `rpibtmu`, `hw.rpibtmu.flow=0xcc`, pins 30 and 31 in alt5, `rpibt_rts_pin` empty and `rpibt_rx_quiet="NO"` for the session, `hcsecd` and `sdpd` running. The phone runs the same test program, insecure RFCOMM, and is read over ADB after each run. `rfcomm_sppd -a <phone> -c 5`, stdin fed with 1 MB of random bytes, stdout to a file, 1 MB from the phone at the same time. Every 2 s the script logs `btsockstat` for RFCOMM sockets, sessions and L2CAP sockets. Measured **[R]** unless marked.

| Run | Board to phone | Phone to board | `ng_h4` | `rx_overruns` |
| --- | --- | --- | --- | --- |
| 1 | 1 048 576 bytes, identical, 147 s | 505 786 bytes, then nothing for 40 s | 1 082 462 bytes received, 1 075 579 sent, no error field | 0 |
| 2 | 1 048 576 bytes, identical, 147 s | 505 786 bytes, same SHA-256 as run 1 | 1 082 475 received, 1 075 579 sent, no error field | 0 |
| 3 | not read: the phone's ADB link dropped before the run ended | 505 786 bytes, same SHA-256 as run 1 | 1 082 423 received, 1 075 579 sent, no error field | 0 |

`hccontrol read_node_stat` over run 1: 1861 ACL packets received, 1933 sent; `net.bluetooth.l2cap.sockets.seq.queue_drops` and `net.bluetooth.hci.sockets.raw.queue_drops` stay 0, and the log has no `Dropping L2CAP` line. The UART, HCI and L2CAP layers carry the phone's whole megabyte.

**The loss is in the RFCOMM socket.** The board's file, aligned against the phone's: the first 71 262 bytes arrive, then 108 gaps follow, each a multiple of 666 bytes, 542 790 bytes in all, which is 815 RFCOMM frames of 666 data bytes; every byte between the gaps matches, and the received data ends on the last byte of the phone's file. The stream does not stall: whole frames are thrown away. The kernel logs `ng_btsocket_rfcomm_receive_uih: Not enough space in socket receive queue. Dropping UIH ... len=666, space=<530 and less>` 81 times per run, at most once a second, because the RFCOMM error message goes through `ppsratecheck(..., 1)` (`sys/netgraph/bluetooth/socket/ng_btsocket_rfcomm.c:87-90` **[F]**); 81 lines stand for 815 drops. The same pattern, three times, gives the same file.

`btsockstat` explains the queue. From the 6th to the 84th second, in all three runs, the RFCOMM socket's Recv-Q stays between 48 616 and 53 320 bytes and its Send-Q between 52 347 and 53 327; the phone's data ends at about 96 s: both queues full (`NG_BTSOCKET_RFCOMM_RECVSPACE` and `SENDSPACE` are 40 × 667 × 2 = 53 360, `ng_btsocket_rfcomm.h:221-224` **[F]**). Read in the source **[F]**:

- `rfcomm_sppd` runs one loop: `select()` on stdin and the socket, then a blocking `write()` of what it read (`usr.bin/bluetooth/rfcomm_sppd/rfcomm_sppd.c:297-351`, `sppd_write()` at `:411-436`). While its write to the socket waits for room in the send queue, it does not read the socket, so the receive queue fills. One direction at a time this never happens, which is why each direction alone passes (2i).
- RFCOMM has credit-based flow control, which should make the phone wait, not lose data. `ng_btsocket_rfcomm_send_credits()` gives the peer `sbspace(&so->so_rcv) / mtu` new credits, capped so that the total stays at 40 (`ng_btsocket_rfcomm.c:3186-3189`), without subtracting the credits the peer still holds (`rx_cred`). It runs when a data frame arrives and `rx_cred` has fallen to 20 or below (`:2332-2333`). With part of the queue taken, the peer then holds credits for more frames than the queue has room for, and the frames beyond it are dropped at `:2349`.
- The RFCOMM `protosw` has no `pr_rcvd` (`ng_btsocket.c:128-146`), so reading from the socket gives no credits back; only an arriving frame does. Subtracting `rx_cred` alone would therefore risk a link that stops once the peer runs out of credits while the queue is full. A fix needs both changes.

**The fix, built, not yet run.** [patches/ng_btsocket_rfcomm_credits.diff](../patches/ng_btsocket_rfcomm_credits.diff) does both. `ng_btsocket_rfcomm_send_credits()` offers `sbspace / mtu - rx_cred`; `ng_btsocket_rfcomm_receive_uih()` queues the frame before it decides on credits, so the room that frame takes is not offered again; RFCOMM gets `PR_WANTRCVD` and a `pr_rcvd` that, when the peer holds 20 credits or fewer, marks the DLC and wakes the RFCOMM task, which sends the credits under the session and DLC locks like any other frame. With this the peer can never hold credits for more bytes than the queue has room for. `ng_btsocket.ko` from releng/15.1 with the patch builds on the Zero 2 W without a warning **[R]**. It was not loaded: `ng_btsocket` refuses to unload (`MOD_UNLOAD` returns `EBUSY`, `ng_btsocket.c:236-238` **[F]**), and `rc.d/bluetooth` loads the stock module by name from `/boot/kernel` (`required_modules`, `/etc/rc.d/bluetooth:39` **[F]**), so the patched module needs a boot in which it is loaded by path before the stack starts.

**The patched module loaded, without the duplex peer.** A boot with `rpibt_enable="NO"` in `/etc/rc.conf.d/rpibt` (copy beside it) loads no Bluetooth module, then `kldload /root/rfcred/ng_btsocket.ko` by path; `kldstat -v` names that file, and `service rpibt onestart` on the built-in mini UART route (no flow control) leaves it in place, because rc.subr loads a required module only when `kldstat -q -m` does not find it. The radio starts (patch load 3279 ms, `read_bd_addr` answers). The phone's test program is started only over ADB and takes one connection, and the phone was not on ADB, so no duplex run; what ran on the patched module **[R]**: `l2ping -c 20 -f` to the phone 20 of 20 twice, an SDP browse, and an RFCOMM data exchange in both directions with the phone's Object Push server (channel 12): `rfcomm_sppd` sends OBEX CONNECT and DISCONNECT, the phone answers success (`0xa0`) to both, 5 of 5, no `Dropping UIH` line, no `ng_btsocket_rfcomm` message. The phone's Headset Audio Gateway (channel 2) opens the RFCOMM session and then refuses the channel (`Connection refused`), a decision on the phone's side. After the stack stops, `kldunload ng_btsocket` fails with `Device busy`, as read in the source. The duplex runs that the patch is for are still to do.

That the duplex loss on this route is entirely this RFCOMM drop is measured for these runs: the 815 frames account for every missing byte. The mini UART with flow control carries both directions intact.

`(null)` at the end of each file: `rfcomm_sppd` prints the tty name to stdout for wrapper scripts (`rfcomm_sppd.c:293-295`), and with stdin/stdout mode that name is a NULL pointer, which FreeBSD's `printf` prints as `(null)`. Stdout is a file here, so the line is buffered and appears only when the program exits.

Afterwards: `hcsecd` and `sdpd` stopped, pin 30 back to input, the mini UART back on the built-in `uart1`, `rpibtmu` unloaded, `/etc/rc.conf.d/rpibt` restored from the copy, the stack started (patch load 3271 ms, `read_bd_addr` answers), Wi-Fi associated.

## 2m. Board run: the radio on the Pi 4's mini UART

Pi 4 Model B, FreeBSD 15.1-RELEASE-p7 GENERIC, route A of [hardware.md](hardware.md) section 5 with the project's overlay. The Wi-Fi driver of the sibling project stayed loaded and was the only way in over the network; the serial console (PL011, GPIO 14/15) was read from the host during every boot and answered before the change. Measured **[R]** unless marked.

**Setup.** In `config.txt`, `dtoverlay=disable-bt` became `dtoverlay=rpibt-miniuart`, `core_freq=250` and `core_freq_min=250`. The Pi 4's core clock moves between 200 and 250 MHz without the second line (the cpufreq driver reports 200 MHz at boot with the stock file), and `uart_mu` computes its divisor from a fixed 250 MHz; with both lines `hw.cpufreq.core_freq` reads 250000000 with the CPU at 1500 MHz. The overlay's labels (`uart0`, `uart1`, `bt`, `bt_pins`, `uart0_pins`, `gpio`) are all in the firmware's `bcm2711-rpi-4-b.dtb`, and `dtc` on the board compiles the overlay. The first boot got `rpibtaux` through `nextboot -e rpibtaux_load=YES -e hw.rpibtaux.mode=2`; the later boots through the same two lines in `/boot/loader.conf`.

| # | Step | Result |
| --- | --- | --- |
| A1 | build at the root: `make module`, `make module-mu`, `make tools` (`SYSDIR=/root/src151/sys`), `make install` | no warning (`-Werror`) |
| A2 | first boot with the overlay and `rpibtaux` | `rpibtaux: verdict=enable+quiet mode=2 ... enables=0x0/0x1 ... cntl=0x0/0x2`, `uart1: <BCM2835 Mini-UART> ... irq 21`, `uart0: console`; pins 32 and 33 `alt5`, Wi-Fi associated |
| A3 | `rpibtpower -f /dev/gpioc1 -p 0 -H -I -R /dev/gpioc0 -r 31 cycle`, then `rpibtprobe -d /dev/cuau1 -v` | Reset answered, then nothing: Read_Local_Version, Read_BD_ADDR and Read_Local_Name time out, twice; `rx_overruns` 0 |
| A4 | by hand on the raw tty, 1 s between commands | Reset answered every time, also twice in a row (14 bytes, more than the 8-byte FIFO); Read_Local_Version alone, Read_Buffer_Size, Read_Local_Supported_Features, Read_Local_Supported_Commands and Read_Scan_Enable get no answer; Download_Minidriver (`0xfc2e`) is answered |
| A5 | power on with pin 31 driven high, 0.5 s, pin 31 low, then the probe | full answer: HCI version 7, revision 0x0000, LMP 7 subversion 0x6119, company 0x000f, name `BCM4345C0`, patch file `BCM4345C0.hcd`, default address |
| A6 | as A5 but pin 31 low right after the 150 ms settle wait of `rpibtpower on` | 5 of 5 probes answered |
| A7 | `service rpibt onestart` with power and RTS done by hand | patch loaded: 323 records, 6397 ms, HCI revision 0x0000 before and 0x017e after, LMP subversion 0x6119; address set from the board serial; `read_local_version_information`: HCI 5.0, LMP 5.0, Cypress [0x131]; inquiry finds 1 device; Wi-Fi associated, ping to the gateway 3 of 3 |
| A8 | `rpibtpower` with the new `-L` (`rpibt_power_flags="-H -I -L"`, `rpibt_rts_pin="31"`, `rpibt_rx_quiet="YES"`): `onestart`, `read_bd_addr`, `onestop`, five times | 5 of 5, patch load 6390 to 6392 ms, a `rpibtaux: quiet` line after each stop, the `uart1` count flat over 5 s after the last stop |
| A9 | `rpibt_enable="YES"` and the two lines in `loader.conf`, three reboots, nothing started by hand | 3 of 3: the same `rpibtaux` line, `kern.console` `ttyu0`, `rpibt is running (node ubt8)`, `read_bd_addr` answers, HCI revision 0x17e, Wi-Fi associated |

**What the run settles.**

- The Pi 4's radio (CYW43455) needs its CTS **released** while it powers up and asserted after: powered with pin 31 already low it answers only HCI_Reset and vendor commands (A3, A4), powered with pin 31 high and lowered 150 ms later it answers everything (A5, A6). The Zero 2 W's radio is the other way round: with pin 31 not held low across the power-up it does not answer at all (section 2e, B5). Why the two chips differ is **[U]**; that the Pi 4 radio's state in A4 is a boot ROM mode is an inference from the commands it answers, not read anywhere. `rpibtpower -L` does the Pi 4's order.
- Route A works on the Pi 4 as on the Zero 2 W: the same `rpibtaux` register line at boot (the firmware leaves the enable bit clear there too), `uart1` attaches with `rpibtaux` in mode 2. A boot with the overlay and without `rpibtaux` was not tried on the Pi 4 **[U]**.
- Without `disable-bt` the firmware's tree points `serial0` at the mini UART and `serial1` at the PL011, and both `bluetooth` nodes are `disabled` (`dtc` of the card's `bcm2711-rpi-4-b.dtb`) **[R]**: U15 of [hardware.md](hardware.md) for the Pi 4.

The Wi-Fi driver logged three `flow control stall ... re-joining` lines during the first boot of the session (A2 to A7) and none in the three boots of A9. Whether the core clock change or the radio's traffic has anything to do with it is not known **[U]**; the Wi-Fi driver is not part of this project.

**State left on the board:** the permanent route of A9. Way back: `cp /boot/loader.conf.pre-pi4bt /boot/loader.conf`, `cp /boot/msdos/config.txt.pre-pi4bt /boot/msdos/config.txt`, `rm /etc/rc.conf.d/rpibt`, `shutdown -r now`; restore `config.txt` together with `loader.conf`, never `loader.conf` alone. If a boot stops: `set hint.uart.1.disabled=1` at the loader's `OK` prompt, as in section 2e (N5).

**Data link to a phone on route A.** The board as left above, `rpibt` running, the Wi-Fi driver of the sibling project associated. The peer is the Android phone of sections 2h and 2i (prefix 48:01:c5), in range with Bluetooth on and no owner at it. The board held no link key for it. Measured **[R]**.

| Step | Result |
| --- | --- |
| `tools/stack-test.sh`, no `-I` | 7 of 7 checks: `start` 1 of 1, `read_bd_addr` 10 of 10 with a stable address, `stopClean` 10 of 10, `cycle` 10 of 10, `ng_h4` counters read before and after, `dropsIn`, `dropsOut` and the error counters 0 |
| `read_local_version_information`, `read_buffer_size` | HCI and LMP 5.0, LMP subversion 0x6119, revision 0x017e, Cypress [0x131]; 1021-byte ACL packets, 8 of them; 64-byte SCO packets, 1 |
| local `sdpd -d`, `sdpcontrol -l browse` | 2 records (the SDP server and the browse group) |
| `tools/stack-test.sh -I`, first try | 8 of 8 checks, `inquiryResponses` 2 (two devices of the phone class 0x5a020c) |
| `l2ping -a <phone> -c 20 -f`, authentication off | 20 of 20, `result=0`; round trip mean 57.9 ms, minimum 15.0, maximum 649.4 |
| `sdpcontrol -a <phone> browse` | 14 records, as in section 2h |
| `RPIBT_L2PING_FLAGS=-f tools/link-test.sh -a <phone> -P` | 8 of 8 checks: `l2ping` 1000 of 1000 (mean 33.8 ms), `sdp` 14 records, `cycleUnderTraffic` 10 of 10, `dropsIn`, `dropsOut` and the cycle sums 0 |

Without pairing the data link on route A behaves as on the Zero 2 W in section 2h: 1000 of 1000 replies, 14 SDP records, mean round trip 33.8 ms against 34.1 ms there. Pairing on the Pi 4 is in section 2p.

Two things the run showed about the tools:

- `link-test.sh` enabled authentication for its pairing step and did not turn it off again at exit. After a pairing that failed (nobody typed the PIN on the phone), `read_authentication_enable` still read Enabled, and the next ping would have needed a key; a stop and start of the stack also clears it **[R]**. The script now sets `write_authentication_enable 0` at exit, on every exit path, when it was the one that turned authentication on; a setting that was already enabled is left alone.
- Running `tools/stack-test.sh` under `timeout` puts the `rpibtattach` daemon, which the script's exit starts again, into the process group of `timeout`. Terminating `timeout` then kills the daemon: the board was left with an `ubt8hci` node and no `ng_h4` node, `service rpibt status` said not running, and every `hccontrol` call timed out until `onestop` and `onestart`. The scripts now refuse to start under `timeout` (section 4a); run them from the foreground or under `nohup`.

**State left on the board:** as found. `rpibt` running (patch loaded, 323 records, 6391 ms, `read_bd_addr` answers), authentication disabled, no `hcsecd`, `sdpd` or `l2ping` running (the board ran none at the start), no `/var/db/hcsecd.keys`, no work directory, Wi-Fi associated. No file in `/etc` or `/boot` was changed.

## 2n. Board run: the radio on the Pi 3 Model B's mini UART

Pi 3 Model B Rev 1.2 (BCM2837), FreeBSD 15.1-RELEASE-p7 GENERIC, booted from the Zero 2 W's card: route A as left by section 2e (overlay, `core_freq=250`, `rpibtaux` in `loader.conf`, `rpibt_enable="YES"`). The Wi-Fi driver of the sibling project was loaded and associated throughout. Measured **[R]** unless marked.

**What the Zero 2 W's settings did on this board.** The card's `/etc/rc.conf.d/rpibt` left `rpibt_power_pin` at its default, 42, on `/dev/gpioc0`. The firmware's `bcm2710-rpi-3-b.dtb` names SoC GPIO 42 `ETH_CLK` and the radio's power line `BT_ON`, line 0 of the firmware expander (`/soc/firmware/expgpio`, `gpioc1` pin 0), as on the Pi 4; `bt_pins` is GPIO 43, as on the Zero 2 W. At boot `rc.d/rpibt` made pin 42 an output and drove it, and in the same second the kernel logged `smsc0: detached` and `uhub1: detached`: the USB hub and the Ethernet chip lost their clock. The radio started anyway (patch loaded, HCI revision 0x1fc), because `BT_ON` was left an input, which powers the radio as on the Pi 4 (section 2c). With pin 42 set back to `alt0` (`sysctl dev.gpio.0.pin.42.function=alt0`) and `usbconfig -d ugen0.2 reset`, the hub, the Ethernet adapter and `ue0` came back.

| # | Step | Result |
| --- | --- | --- |
| P1 | `rpibtpower -f /dev/gpioc1 -p 0 -H -I -R /dev/gpioc0 -r 31 cycle`, `rpibtprobe -d /dev/cuau1` (pin 31 low from power-up) | 3 of 3: HCI 7, revision 0x0000, LMP subversion 0x2209, company 0x000f, name `BCM43430A1`, patch file `BCM43430A1.hcd` |
| P2 | the same with pin 31 high through power-up and low after (the order of `rpibtpower -L`) | 3 of 3 |
| P3 | `/etc/rc.conf.d/rpibt` with `rpibt_gpio_device="/dev/gpioc1"`, `rpibt_power_pin="0"`, `rpibt_power_flags="-H -I"`, `rpibt_rts_pin="31"`, `rpibt_rx_quiet="YES"`; `onestart`, `read_bd_addr`, `onestop`, five times | 5 of 5, patch load 3268 to 3269 ms; pin 42 stays `alt0`, the Ethernet adapter stays |
| P4 | inquiry | 2 devices |
| P5 | three reboots, nothing started by hand | 3 of 3: `rpibtaux: verdict=enable+quiet`, `rpibt is running (node ubt8)`, `read_bd_addr` answers, HCI revision 0x1fc, Wi-Fi associated, pin 42 `alt0`, `ue0` present, no `smsc0: detached` line |

The Pi 3 B's radio answers with either RTS order, unlike the Pi 4's (section 2m). A card moved between boards keeps `rpibt_power_pin`: on any board but the Zero 2 W the default 42 drives a pin that belongs to something else.

**The pin guard.** `rc.d/rpibt` of this tree refuses a power pin that the firmware gave to another block (the `rpibt_pin_guard` function; it reads `dev.gpio.N.pin.P.function`). On this board `dev.gpio.0.pin.42.function` reads `alt0` before and after every step below. The default pin was tested with a configuration that sets no `rpibt_power_pin`, and with `rpibt_bindir` pointing at stub programs that print a line when called, so that no pin could be driven if the guard failed:

| Step | Result |
| --- | --- |
| `service rpibt onestart` with the default pin 42 on `/dev/gpioc0` | refused 3 of 3: `pin 42 is alt0, not a power line; set rpibt_power_pin`, exit 1, no stub called, `ue0` and the USB hub still there |
| `service rpibt onestart` with the board's own configuration (`gpioc1` pin 0, `-H -I`, pin 31), stop between | started 3 of 3: patch load 3267 to 3268 ms, `read_bd_addr` answers, pin 42 still `alt0`, `ue0` present |

**The data link, no pairing.** The peer is the phone of sections 2h to 2m (prefix 48:01:c5, Bluetooth on, no one at it, no link key stored); a second device (prefix 40:45:da) also answers inquiries.

| Step | Result |
| --- | --- |
| `tools/stack-test.sh -I` | 8 of 8 checks: `read_bd_addr` 10 of 10, stable address, `cycle` 10 of 10, error counters 0, `inquiryResponses` 2 |
| `hccontrol inquiry`, by hand | the phone answered 4 of 4 in one series; one single inquiry before it missed it |
| `l2ping -c 20 -f`, authentication off | 20 of 20, `result=0`; mean 44.8 ms |
| `sdpcontrol browse` | 14 records, as in sections 2h and 2m |
| `RPIBT_L2PING_FLAGS=-f tools/link-test.sh -P` | 8 of 8 checks: `l2ping` 1000 of 1000 (mean 32.5 ms), `sdp` 14 records, `cycleUnderTraffic` 10 of 10, `dropsIn`, `dropsOut` and the cycle sums 0 |

**Pairing with the phone.** The phone did not answer three inquiries (they found only the second device), so it is addressed by its BD address; `l2ping` to it answers 5 of 5 without authentication. `RPIBT_L2PING_FLAGS=-f sh tools/link-test.sh -a <phone>` on the route above, with no link key stored on the board:

| Step | Result |
| --- | --- |
| pairing | the phone shows its pairing-code dialog, the PIN `0000` is typed at the phone, `hcsecd` stores a link key; `pairing` 1 of 1 |
| `l2ping -c 1000 -f` with authentication on | 999 of 1000 (one reply missing, mean 35.8 ms); the missing reply is not explained **[U]** |
| `sdp` | 14 records; `sdpd` started by the script |
| `cycleUnderTraffic` | 10 of 10; `dropsIn`, `dropsOut` and the cycle sums 0 |
| the script's verdict | 8 of 9 checks; the failed one is the 999 of 1000 |
| `hcsecd` restarted on the stored key, `write_authentication_enable 1`, `l2ping -c 20 -f` | 20 of 20 |
| the same after 40 s idle, twice | 20 of 20 each time; `hcsecd` logs `Link_Key_Request` and `Link_Key_Reply` 3 times in all and no `PIN_Code_Request` |

So the bond holds on this board: the phone keeps it after its service search, the key survives a restart of `hcsecd`, and reconnects are served by the stored key without the PIN.

**The mini UART patch on this board.** `make module-mu` on the board builds `rpibtmu.ko` from the tree's patch and the board's `uart_dev_mu.c` without a compiler warning (`-Werror`). It was loaded as in section 2j; `rpibt_rx_quiet="NO"` for the session, because `rpibtaux` finds no `uart` unit while `rpibtmu` holds the device. Interrupts are the `rpibtmu1` count in `vmstat -i` over one `service rpibt onestart`, patch load included (121 records).

| Setting | Interrupts per start | Patch load | `l2ping -c 20 -f` |
| --- | --- | --- | --- |
| part 3 of the patch (default, `hw.rpibtmu.txdone=0`) | 4901, 3 of 3 starts | 3243 to 3244 ms | 20 of 20 after each of 3 starts |
| `hw.rpibtmu.txdone=1` (the unpatched timing) | 439 513 to 439 782, 3 of 3 | 3263 to 3264 ms | 20 of 20 after each of 3 starts |

With part 3 the board's count matches the 4901 that the withdrawn change gave in section 2j, and the link carries data: `link-test.sh -P` 8 of 8 (1000 of 1000, mean 36.9 ms, cycles under traffic 10 of 10) and `stack-test.sh -I` 8 of 8, `rx_overruns` 0. The reading in section 2k, that the withdrawn change broke the link by letting a batch into a FIFO that was not empty, fits this: part 3 sends the next batch only once the FIFO is empty, and the `l2ping` that failed 0 of 20 with the withdrawn change passes. The unpatched timing costs about 90 times the interrupts, as on the Zero 2 W (413 to 419 thousand, sections 2e to 2g).

**Flow control from the patch (`rpibt_flow="YES"`).** Pins 30 and 31 were muxed with `sysctl dev.gpio.0.pin.30.function=alt5` and the same for 31; the overlay on the card still muxes only 32 and 33. `/etc/rc.conf.d/rpibt` had `rpibt_rts_pin` removed and `rpibt_flow="YES"` added. `service rpibt onestart` runs with the radio's CTS released at power-up: the UART holds RTS high while its tty is closed.

| Step | Result |
| --- | --- |
| radio start by `service rpibt onestart` | 5 of 5 starts answer, patch load 3243 to 3244 ms; 4901 interrupts in each of the 4 counted |
| `stty -f /dev/cuau1.lock` | `crtscts` while started, `-crtscts` after each of 4 stops; `.init` the same |
| pins 30 and 31 after a stop | `alt5`: `rpibtpower` does not take pin 31 back |
| `l2ping -c 20 -f`, 3 starts | 20 of 20 each time; `l2ping -s 600 -c 20 -f` 20 of 20 each time |
| `l2ping -c 1000 -f`, 3 runs | 1000 of 1000 each time; `ng_h4` 183 233 bytes received and 171 425 sent over the three runs, no error field in `get_stat` |
| `tools/link-test.sh -P` | 7 of 8 checks: `l2ping` 999 of 1000 (one reply missing, mean 46.6 ms), `sdp` 14 records, `cycleUnderTraffic` 10 of 10, `dropsIn`, `dropsOut` and the cycle sums 0. The cause of the one missing reply is not known **[U]**; the three 1000-packet runs above lost none |
| `tools/stack-test.sh -I` | 8 of 8 checks |
| `dev.rpibtmu.1.rx_overruns` | 0 |

The attach line `RTS iflow, CTS oflow` is printed at every attach of `rpibtmu`, with or without flow control on the tty, so it does not show that flow control is on; the `stty` reading does. The radio of the Pi 3 B answers with RTS released at power-up, as P2 already showed with the GPIO route; the order needs no `-L`.

**Not run on this board:** the duplex run with 1 MB each way (it needs the phone's test program started over ADB); `config.txt` and the overlay with pins 30 and 31 in `alt5` after a boot. The overlay was compiled with `dtc` on the board without error; no reboot was made, because that overlay has not booted on any board yet and no serial console is attached to this one.

**State left on the board:** route A as in section 2e, `/etc/rc.conf.d/rpibt` as in P3 (the Zero 2 W's version beside it as `rpibt.pre-rpi3bt`), `rpibtmu` unloaded and the mini UART on the built-in `uart1`, pins 30 and 31 as at the start, `rc.d/rpibt` of this tree installed (the previous copy beside it), `rpibt` running, Wi-Fi associated, `config.txt` and `loader.conf` untouched.

## 2o. Board run: why the Pi 4's power line powers the radio as an input

Pi 4 Model B, FreeBSD 15.1-RELEASE-p7 GENERIC, route A as left by section 2m, `rpibt` running at the start. The Wi-Fi driver of the sibling project stayed loaded and associated. Measured **[R]** unless marked.

**The line.** In the booted tree, `/soc/firmware/gpio` (`raspberrypi,firmware-gpio`, phandle 0x0a, `okay`) names its eight lines `BT_ON`, `WL_ON`, `PWR_LED_OFF`, `GLOBAL_RESET`, `VDD_SD_IO_SEL`, `CAM_GPIO`, `SD_PWR_ON`, `SD_OC_N` (`ofwdump -p /soc/firmware/gpio`). The `bluetooth` node under the mini UART has `shutdown-gpios` `<0x0a 0 0>`: line 0, active high. FreeBSD attaches `raspberrypi_gpio` to the node as `gpio1` (`gpioc1`, parent `bcm2835_firmware0`). The driver turns every request into a mailbox message for GPIO 128 plus the line number (`raspberrypi_gpio.c:51,80,90`), and the firmware drives the expander. Configuring a line as an input sends `dir` 0 and `state` 0, with `term_en` and `term_pull_up` both 0 (`:91-94,122-123`), so FreeBSD asks for no pull.

**How it was read.** `gpioctl` shows FreeBSD's own copy: the direction FreeBSD last set (`:186`) and the inverse of the firmware state (`:296`). To see the firmware's side, a diagnostic module built for this run (not in the repository) sent `GET_GPIO_CONFIG` and `GET_GPIO_STATE` for lines 0 to 7 and printed the raw answers. It could also send one `SET_GPIO_CONFIG` for line 0 with every field chosen by hand (tags in `bcm2835_firmware.h:143-146`). Two signals showed whether the radio had power. Pin 30, the radio's RTS, is low while the radio is powered with pin 31 low (section 2c). `rpibtprobe -d /dev/cuau1` either gets an answer (name `BCM4345C0`, LMP subversion 0x6119) or times out.

`service rpibt stop` ran before the series. Each trial then drove line 0 low for 0.5 s, set pin 31 high, put line 0 in the state of the table, waited 0.2 s, set pin 31 low (the order of `rpibtpower -L`), and took the reads and the probe.

| # | Line 0 set by | Firmware: dir, term_en, term_pull_up, state | Pin 30 | Probe answered |
| --- | --- | --- | --- | --- |
| L1 | `rpibtpower -f /dev/gpioc1 -p 0 -H -I on` (output, preset high) | out, 0, 0, 1 | 0 | 5 of 5 |
| L2 | left driven low (`rpibtpower ... off`) | out, 0, 0, 0 | 1 | 0 of 5 |
| L3 | `gpioctl -f /dev/gpioc1 -c 0 IN` | in, 0, 0, 1 | 0 | 5 of 5 |
| L4 | module: input, `term_en` 1, `term_pull_up` 0 (pull-down asked) | in, 1, 0, 1 | 0 | 5 of 5 |
| L5 | module: input, `term_en` 1, `term_pull_up` 1 | in, 1, 1, 1 | 0 | 3 of 3 |
| L6 | module: input without termination (the message of L3) | in, 0, 0, 1 | 0 | 3 of 3 |
| L7 | module: output, state 0 | out, 0, 0, 0 | 1 | 0 of 3 |
| L8 | as L3, held 10 s, read after 1, 5 and 10 s | state 1 in every read | 0 in every read | 3 of 3 |

Pin 30 read 1 before the change in every trial. In all 29 trials of L1 to L7 `gpioctl -f /dev/gpioc1 0` returned the inverse of the firmware state.

**What the run settles.**

- As an input, line 0 reads high in the firmware's own view, and the radio powers up: 16 of 16 trials in L3 to L6, and the level holds for 10 s (L8).
- Asking the firmware for a pull-down changes nothing (L4). Either the firmware or the expander ignores the termination, or something on the board pulls the net up harder than the expander's pull-down. Which of the two is **[U]**: no document read for this run names the expander part or a resistor on `BT_ON`. The explanation that fits all eight rows: the net rises whenever the expander stops driving it, and only an output driven low keeps the radio in reset.
- The firmware state is the line's real level: 1 when driven high (the radio answers, pin 30 low), 1 as an input, 0 when driven low. `rpi_fw_gpio_pin_get` returns the inverse (`raspberrypi_gpio.c:296`), so `gpioctl` reads 0 for a line that is high. The inversion comes from FreeBSD; `rpibtpower status` corrects for it.
- The direction FreeBSD lists for the expander lines can differ from the firmware's. At the start of the run, shortly after a boot, `gpioctl -f /dev/gpioc1 -l` listed lines 3, 5 and 6 (`GLOBAL_RESET`, `CAM_GPIO`, `SD_PWR_ON`) as inputs, and nothing in FreeBSD had configured them. The firmware reported all three as outputs, `SD_PWR_ON` driven high. FreeBSD reads the direction once at attach and falls back to input when the message fails (`:393-404`); which of the two happened at this boot is **[U]**. The earlier finding that line 0 is an input after boot (section 2c, [hardware.md](hardware.md) section 3.2) came from that same list. Since the line reads high whenever the firmware makes it an input, and the radio was in reset after boot, the firmware most likely leaves it an output driven low. Reading the firmware's view at boot needs a reboot with `rpibt_enable="NO"` **[U]**.

**What it means for `rpibtpower` and `rc.d/rpibt`.** The fix holds. An output driven low is the only off state on this board, and no command leaves the line an input. Two details rely on FreeBSD's copy instead of the firmware. `status` reads the direction with `GPIOGETCONFIG`, which returns FreeBSD's cached flags (`raspberrypi_gpio.c:186`), so before the first configure after a boot it can warn about an input the firmware drives as an output. And the correction exists only because of the inverted read at `:296`: `status` inverts for the controller whose `dev.gpio.N.%desc` is "Raspberry Pi Firmware GPIO controller" (`-I` forces it), and both would give the wrong level once FreeBSD fixes that read. The `%desc` of `gpioc1` was read on the Pi 4, and the detection ran there (section 2p).

**State left on the board:** as found. `rpibt` running again (patch loaded, 323 records, 6391 ms, HCI revision 0x017e, `read_bd_addr` answers), line 0 an output driven high, pin 31 an output driven low, pin 30 an input, Wi-Fi associated. The diagnostic module was unloaded and its build directory removed; no file on the board was changed.

## 2p. Board run: chip facts, Low Energy, pairing and coexistence on the Pi 4

Pi 4 Model B, FreeBSD 15.1-RELEASE-p7 GENERIC, route A as left by section 2m, `rpibt` running at the start. The tools were built on the board from the tree and run from the build directory, not installed. The Wi-Fi driver of the sibling project stayed loaded and associated throughout, and no module was unloaded. `service rpibt stop` ran for the radio steps and the service was started again for the Low Energy and coexistence steps. Measured **[R]** unless marked.

**Power line status.** `dev.gpio.0.%desc` reads "BCM2708/2835 GPIO controller" and `dev.gpio.1.%desc` reads "Raspberry Pi Firmware GPIO controller" (`gpioc1`, the expander).

| # | Step | Result |
| --- | --- | --- |
| S1 | `rpibtpower -f /dev/gpioc1 -p 0 -H status` against the same with `-I`, radio on | 10 of 10 reads agree, all 1, exit 0 |
| S2 | the same, radio off (`rpibtpower off`, `rpibt` stopped) | 10 of 10 reads agree, all 0, exit 0 |
| S3 | `status` on `/dev/gpioc0` pin 30 (an SoC pin that is an input), no `-I` | warns that the pin is not an output, exit 1 |

Without `-I` the program recognises the expander by its description and inverts the read itself, with the same result as `-I`.

**The radio's own facts.** `rpibtpower -f /dev/gpioc1 -p 0 -H -I -R /dev/gpioc0 -r 31 -L`, then `rpibtprobe -d /dev/cuau1 -q`. A step passes when Reset is answered and the version read gives LMP subversion 0x6119.

| # | Step | Result |
| --- | --- | --- |
| R1 | low time between `off` and `on` of 100, 50, 20, 10 and 0 ms (the last is only the gap between two program starts), 10 power-ups each, two sweeps in opposite order | 10 and 20 ms: 20 of 20 each. 0 ms: 29 of 30. 50 ms: 18 of 20. 100 ms: 26 of 30. Every miss was a Reset answer lost while the version read right after was answered; in the first sweep they were the first four power-ups at 100 ms and the first two at 50 ms, in the second one of 70 |
| R2 | wait after the line goes high (`rpibtpower -w`) of 150, 100, 50, 20, 10 and 0 ms, 10 power-ups each | 150 ms: 9 of 10. 100 and 50 ms: 10 of 10. 20, 10 and 0 ms: 0 of 10 each |
| R3 | wait after HCI_Reset (`rpibtprobe -r`) of 100, 50, 20, 10 and 0 ms, 10 power-ups each | 7, 10, 9, 8 and 10 of 10; the misses are the lost Reset answers of R1 |
| R4 | wait after Download Minidriver (`rpibtfw -m`) of 50, 20, 10 and 0 ms, 3 loads each | 3 of 3 complete loads at each value |
| R5 | wait after Launch RAM (`rpibtfw -l`) of 250, 100, 50, 20 and 0 ms, 3 loads each | 250 ms: 3 of 3. 100 ms: 2 of 3. 50, 20 and 0 ms: 0 of 3 |
| R6 | `rpibtprobe` and `rpibtfw -v` around one load | before: HCI version 7, revision 0x0000, LMP version 7, subversion 0x6119, company 0x000f, name `BCM4345C0`, address AA:AA:AA:AA:AA:AA, file `BCM4345C0.hcd`. After: HCI version 9 (5.0), revision 0x017e, LMP version 9, subversion 0x6119, company 0x0131, name `BCM43455 37.4MHz Raspberry Pi 3+-0190`, an address under the Raspberry Pi vendor prefix. 323 records, 6855 ms with the trace printed; no Write_BD_ADDR in the 665 trace lines |
| R7 | `tools/fw-test.sh -n 20 -d /dev/cuau1 -r 31` with the Pi 4's power settings | `rpibtprobe` sends Reset a second time when the first gets no answer. The first Reset was lost in 19 of 20 power-ups (`probeResetRetries=19`), and in 2 of them the radio answered nothing at all, so `probe`, `patch` and `consistent` passed 18 of 20 (323 records, `BCM4345C0.hcd`, 6390 to 6427 ms, mean 6411 ms). The same `rpibtpower` cycle and `rpibtprobe` typed in a loop got the first Reset answered 20 of 20, and 10 of 10 with `rpibtfw` before each power-off. The patch load is not what loses the answer; why the script's power-ups do is not known **[U]** ([chip.md](chip.md) section 3) |
| R8 | 10 s with nothing sent, pin 31 low, then `rpibtprobe` | unpatched radio 3 of 3 answered (revision 0x0000); patched radio 1 of 1 (revision 0x017e) |

The wait defaults (150, 100, 50, 250 ms) are all at or above what the Pi 4's radio needed; the Launch RAM wait has the least margin (R5). R1 to R3 do not separate the Reset misses from any setting; their cause is not known **[U]**. The numbers go into [chip.md](chip.md) sections 3, 4, 7 and 8.

**Low Energy.** `rpibt` started, the radio's own stack, `tools/le-test.sh -s 10` and base `hccontrol`. The sequence and the raw cache are in [low-energy.md](low-energy.md) section 9.

| # | Step | Result |
| --- | --- | --- |
| L1 | `le-test.sh -s 10`, five runs | 17 of 17 checks in each run; `scanReports=2` in each; no connection step (no peer) |
| L2 | `read_neighbor_cache` by hand after a scan | two entries; the script's count matches the entries in the raw output |
| L3 | `le_set_advertising_param`, `le_set_advertising_data -n rpibt -f 06`, `le_set_advertising_enable enable` and `disable`, each under `timeout 10` | exit 0 each; `LE Advertising enabled` and `LE Advertising disabled`; advertising switched off again, `le_enable disable` last |

A connection to a Zero 2 W did not come up in either direction (0 of 15), so the ATT step has not run; the attempts and the source read are in [low-energy.md](low-energy.md) section 9. `rpibtatt` builds with `-Werror` on the board.

**Coexistence.** `tools/coex-test.sh` was not run: it needs a Bluetooth peer that answers `l2ping`, and the one phone in reach answered every `l2ping` with `result=0x6` in about 9.5 ms (a key it does not have, see the pairing step), and the PC used as the TCP peer does not answer ICMP. The same measurement was made by hand: three transfers of 50 MB over TCP to the PC and 30 pings at 0.2 s to the router, with the Bluetooth stack stopped, then running with `hccontrol inquiry` repeated back to back, then stopped again. Nothing was written to the Wi-Fi firmware; `hw.cywfm.btc_mode` reads 0. The table is in [coexistence.md](coexistence.md) section 4: TCP 34.5 to 36.9 Mbit/s without Bluetooth (median 36.7 of six), 16.6, 35.4 and 35.2 with the inquiry load (the median with load is 96 percent of the median without); ping mean 12.8 and 15.2 ms without, 216 ms with, no loss in any set.

**Device tree.** `dtc -I dtb -O dts` of the card's `bcm2711-rpi-4-b.dtb` and of `disable-bt.dtbo`, `miniuart-bt.dtbo` and `rpibt-miniuart.dtbo` (read only):

- Aliases: `serial0` is the mini UART (`/soc/serial@7e215040`), `serial1` the PL011 (`/soc/serial@7e201000`), `uart0` the PL011, `uart1` the mini UART. Both `bluetooth` nodes are `disabled`. They carry `compatible` `brcm,bcm43438-bt`, `max-speed` (3000000 under the PL011, 460800 under the mini UART) and `shutdown-gpios` `<0x0a 0 0>`, and nothing else: no host-wake or device-wakeup line.
- The PL011 takes `pinctrl-0` `<uart0_pins bt_pins>`: `uart0_pins` is pins 32 and 33 (alt3, pull none and up), `bt_pins` has no pins. The mini UART's `uart1_pins` has none. Pins 30 and 31 are muxed by nothing in the firmware's tree.
- `disable-bt.dtbo` disables the mini UART and the `bluetooth` node under the PL011, enables the PL011 with `uart0_pins`, empties `uart0_pins` and `bt_pins`, and swaps `serial0` and `serial1` in `/aliases` to PL011 and mini UART.
- `miniuart-bt.dtbo` disables the `bluetooth` node under the PL011, enables the mini UART with `uart1_pins` (pins 32 and 33, alt5) and `bt_pins`, adds `fake_bt_cts` on pin 31 (function 1), points `serial0` at the PL011 and `serial1` at the mini UART, and takes a `krnbt` parameter for the status of the node under the mini UART. `rpibt-miniuart.dtbo` (this project's) enables the mini UART with its own pin group (32 and 33, alt5) and empties `uart0_pins`.

This settles the device-tree questions of [hardware.md](hardware.md) for the Pi 4. The Zero 2 W's tree and overlays were not read, and what `disable-bt` does on the Pi 5 is still open.

**Pairing.** Peer: a Zero 2 W with `rpibt` running and `hcsecd` in the foreground (entry for the Pi 4 with `key nokey` and PIN 0000). `RPIBT_L2PING_FLAGS=-f sh tools/link-test.sh -a <zero>` with pairing passed 8 of 9 checks: `pairing` 1 of 1, `l2ping` 1000 of 1000 with authentication on (mean 51.4 ms), `cycleUnderTraffic` 10 of 10, `dropsIn`, `dropsOut` and the cycle sums 0; `sdp` failed only because no `sdpd` ran on the peer. The peer's `hcsecd` answered one PIN_Code_Request and stored one link key. Then `hcsecd` on the Pi 4 with that key and `write_authentication_enable 1`: three times `l2ping -a <zero> -c 20 -f` after 40 s idle, 20 of 20 each (about 50 ms per reply), served by Link_Key_Reply with no PIN_Code_Request. With `sdpd` on the peer, `sdpcontrol -a <zero> browse` returned 2 records, 3 of 3. Pairing with the phone of section 2m was not completed earlier: it answered `result=0x6` (a key it holds and the board lacks) and nothing could be entered on it; the Zero 2 W is the peer that works.

**State left on the board:** as found. `rpibt` running (patch loaded, 323 records, 6.4 s, `read_bd_addr` answers, HCI revision 0x017e), authentication disabled, no `hcsecd`, `sdpd`, `l2ping` or inquiry loop running, no `/var/db/hcsecd.keys`, Wi-Fi associated. The power line is an output driven high, pin 31 an output driven low. No file in `/etc` or `/boot` was changed. The build and measurement directory under `/root` stays.

## 2q. Board run: Bluetooth installed from scratch on the Zero 2 W's image

Pi Zero 2 W, FreeBSD 15.1-RELEASE-p8 GENERIC from a pkgbase image whose FAT partition is mounted at `/boot/efi`. The image has the kernel Bluetooth modules (`ng_hci`, `ng_l2cap`, `ng_btsocket`, `ng_bluetooth`) and no Bluetooth userland. Measured **[R]**.

**Install.** The `FreeBSD-base` repository is disabled by default: with it enabled for one `pkg update` and `pkg install FreeBSD-bluetooth FreeBSD-bluetooth-lib FreeBSD-bluetooth-dev` (three packages, 291 KiB) the board gets `hccontrol`, `hcsecd`, `l2control`, `l2ping`, `sdpd`, `sdpcontrol`, `rfcomm_sppd`, `bluetooth-config`, `/etc/rc.d/bluetooth`, `/etc/bluetooth/*`, `libbluetooth` and `libsdp`. The packages are 15.1; the board runs -p8, with no problem seen. The board has `cc`, `dtc` and `/usr/src/sys`, so `make module tools` and `make install` run on it, and `dtc -@ -I dts -O dtb -o /boot/efi/overlays/rpibt-miniuart.dtbo dts/rpibt-miniuart.dtso` builds the overlay. `config.txt` has `dtoverlay=disable-bt` in the `[pi3]`, `[pi02]` and `[pi4]` sections; on this board only the `[pi02]` line becomes `dtoverlay=rpibt-miniuart`, with `core_freq=250` and `core_freq_min=250` under `[all]`. `loader.conf` gets `rpibtaux_load="YES"` and `hw.rpibtaux.mode="2"`; `/etc/rc.conf.d/rpibt` gets `rpibt_enable="YES"`, `rpibt_tty="/dev/cuau1"`, `rpibt_rts_pin="31"` and `rpibt_rx_quiet="YES"`. The default power pin 42 works on this board.

| Step | Result |
| --- | --- |
| reboot after the install | back in under 60 s; `rpibtaux: verdict=enable+quiet mode=2`, `rpibt` running, Wi-Fi associated; patch 121 records, HCI revision 0x0000 to 0x01fc, LMP subversion 0x2209, 3272 ms |
| start at boot | 3 of 3 (the first reboot plus two more), each with `rpibt` running and Wi-Fi associated |
| `tools/stack-test.sh -I` | 8 of 8 checks: `read_bd_addr` 10 of 10, stable address, `stopClean` 10 of 10, `cycle` 10 of 10, error counters 0, `inquiryResponses` 2 |
| `tools/radio-test.sh -n 10` | 10 of 10 cycles, 3272 to 3273 ms, errors 0 |

The first stop at shutdown after the install, before `rpibtaux` was loaded, printed `rpibt: receiver not quieted, radio left powered`; nothing had been started, and the warning did not come back on the next two reboots ([rpibt(8)](../man/rpibt.8)).

**Flow control from the patch (`rpibt_flow="YES"`), enabled at run time.** `make module-mu`, `service rpibt stop`, then `kldload rpibtmu`, `devctl set driver -f uart1 rpibtmu`, detach and attach `rpibtmu1`, and `sysctl dev.gpio.0.pin.31.function=alt5` (pin 30 was already alt5 from the overlay; pin 31 was an output driven by `rpibtpower`). `/etc/rc.conf.d/rpibt` had `rpibt_flow="YES"`, `rpibt_rx_quiet="NO"` and no `rpibt_rts_pin`. Start 1 of 1, patch 3245 ms, HCI revision 0x01fc; `tools/stack-test.sh -I` 8 of 8 (inquiry 2 devices); `dev.rpibtmu.1.rx_overruns` 0. The interrupt count of `rpibtmu1` was 422 727 after the first start and about 4.9 thousand for each of the next 11 starts; why the first start is so much higher is not known **[U]**. Not run: a data link under flow control (no peer), and a start at boot with flow control, which needs `rpibtmu` loaded and rebound and pin 31 in alt5 before `rc.d/rpibt`; the overlay leaves pin 31 alone. The board was put back to the stock `uart1` driver and `rpibt_flow` off afterwards.

**State left on the board:** `rpibt` running and enabled at boot, `rpibtaux` loaded, Wi-Fi associated, `uart1` on the stock driver; copies of `config.txt`, `loader.conf` and the `rpibtaux` hints beside the originals.

## 3. Not run yet

Run against the real radio so far: on the Pi 3 Model B, five start and stop cycles and three unattended boots on the mini UART, the pin guard of `rc.d/rpibt` (refused 3 of 3, started 3 of 3), a data link to a phone (`l2ping` 20 of 20 and 1000 of 1000, SDP browse, `tools/link-test.sh -P` 8 of 8, `tools/stack-test.sh -I` 8 of 8), a pairing that holds (reconnects served by the stored key, `l2ping` 20 of 20 three times), and `rpibtmu` with parts 3 and 4 of the mini UART patch: 4901 interrupts per start, `l2ping` 20 of 20 with and without flow control (section 2n); on the Pi 4 with the radio on the mini UART, the patch load, `rc.d/rpibt` 5 stop and start cycles, three unattended boots and an inquiry, and without pairing a data link to a phone: `l2ping` 20 of 20 and 1000 of 1000, SDP browse, `tools/link-test.sh -P` 8 of 8, `tools/stack-test.sh -I` 8 of 8 (section 2m); on the Zero 2 W with the radio on the mini UART (section 2e): the power line, the first HCI exchange, the patch load through `rc.d/rpibt` and ten times through `tools/fw-test.sh` (section 2f), `hccontrol read_bd_addr` and `read_local_version_information` behind `ng_h4`, six unattended boots with the route in `loader.conf` and `rpibt_enable="YES"`, a reinstall on the project's pkgbase image with 3 unattended boots and `tools/stack-test.sh -I` 8 of 8 (section 2q), `rpibt_flow="YES"` enabled at run time (section 2q), and `tools/stack-test.sh -I` twice: 22 starts and stops and an inquiry that finds two devices (section 2g), and a data link to a phone: 1000 `l2ping` replies without authentication, SDP browse, ten stop and start cycles under `l2ping`, with the error counters of the `ng_h4` node at zero (section 2h), and a pairing that holds with `tools/link-test.sh` 9 of 9 including the pairing check, and `rfcomm_sppd` with 1 MB in each direction alone, byte for byte (section 2i); on the Pi 4, the LE reads, a passive scan that saw 22 advertisers and advertising switched on and off, with `tools/le-test.sh` 5 of 5 ([low-energy.md](low-energy.md) section 9), the radio's wait times and power-line limits, ten patch loads, the device tree of the Pi 4 and Wi-Fi with and without Bluetooth inquiry (section 2p); on the Pi 5 (radio on the UART that `rpi5bt` attaches), start and stop, `tools/stack-test.sh -I`, `tools/le-test.sh`, a data link, pairing with a PIN, reconnects on the stored key, inquiry and SDP, all at 115200 and 3000000 ([pi5.md](pi5.md) section 6), `tools/fw-test.sh` on the Pi 4 with the Reset retry, and a pairing with a Zero 2 W as peer: `tools/link-test.sh` 8 of 9 with `l2ping` 1000 of 1000 authenticated, reconnects on the stored key 20 of 20 three times, SDP 3 of 3 (section 2p). Each row below is one board session still needed.

| Session | What it needs |
| --- | --- |
| `tools/radio-test.sh` stages beyond `power` on the real radio | the board on the mini UART route; `RPIBT_RTS_PIN=31` |
| PL011 transmit under route B: register snapshot and firmware power state (section 2d) | the owner at the board; consent to change `config.txt` and to load `rpibtuart` |
| Speed change above 115200 | as above; on the Zero 2 W `rclk` is 0 without the clock overlay, so a change through termios does nothing there and the UART keeps the speed the boot firmware set; on the mini UART route `rpibtfw` refuses a speed whose divisor misses by more than 2% |
| Serial link both ways at once, and the board as RFCOMM server | without flow control duplex stalls with `ng_h4` framing errors (sections 2i, 2j); with flow control the UART carries both directions intact, and the RFCOMM socket layer drops whole frames when `rfcomm_sppd` reads slower than the peer sends (sections 2k, 2l): the three duplex runs of 2l on `ng_btsocket.ko` built with `patches/ng_btsocket_rfcomm_credits.diff` (the boot and load procedure and plain RFCOMM traffic on it are done, 2l); the phone on ADB to start its test program; the server side needs the RFCOMM listener fixed in the kernel first |
| Low Energy: a connection and the ATT step | reads, a passive scan, advertising on and off and `tools/le-test.sh` have run on the Pi 4; a connection between the Pi 4 and a Zero 2 W did not come up, 0 of 15 ([low-energy.md](low-energy.md) section 9); needed: a way to make the connection (LE Create Connection Cancel before each try, a longer scan window), then `rpibtatt` 10 of 10 both ways and the name probe above 251 octets |
| Coexistence with Wi-Fi: a Bluetooth data link or audio link running, and `btc_mode` changed | the Pi 4 was measured with Bluetooth inquiry as the load and `btc_mode` untouched ([coexistence.md](coexistence.md) section 4); still needed: a Bluetooth peer that answers `l2ping`, a Wi-Fi peer that answers ICMP and TCP, and, for the `btc_mode` comparison, the owner's consent (the write needs a Wi-Fi driver that offers it); the open questions are in [coexistence.md](coexistence.md) section 3; method as in `tools/coex-test.sh` (section 4a) |
| Pi 4: route B (radio on the PL011) | the serial console attached and answering; whether the PL011 transmits when it is not the console is the open question of section 2a |
| `rpibtmu` with part 3 of `patches/uart_dev_mu.diff` (transmitter idle on an empty FIFO, `AUX_MU_STAT_REG` bit 8): the duplex run, and the same count on the Zero 2 W (done on the Pi 3 B, section 2n: 4901 interrupts per start, `l2ping` 20 of 20) | the Zero 2 W on the mini UART route as in 2k, and the phone on ADB for the duplex run of 2k. Check: the `uart1` interrupt count of one radio start (2e to 2g: 413 to 419 thousand on the built-in driver; the Pi 3 B gave 4901) and `l2ping -c 20 -f` to the phone 20 of 20. `hw.rpibtmu.txdone=1` gives the unpatched timing in the same module for comparison |
| Flow control from the patch (`rpibt_flow="YES"`, part 4 of `patches/uart_dev_mu.diff`): the duplex run, a start at boot with it, a data link under it on the Zero 2 W, and the Pi 4 (done on the Pi 3 B with pins 30 and 31 muxed by `sysctl`, section 2n: radio starts with RTS released, `crtscts` in `.lock` while started, `l2ping` 20 of 20 and 1000 of 1000) | `rpibtmu` on the board; `dts/rpibt-miniuart.dtso` rebuilt and installed, so pins 30 and 31 read `alt5` in `dev.gpio.0.pin.N.function` after boot (on the Zero 2 W only pin 30 reads `alt5` after a boot with the overlay, pin 31 stays an output); `rpibt_rts_pin` removed from `/etc/rc.conf.d/rpibt` (a leftover one gives one warning and is ignored). Check: the radio answers after a power-up with RTS released (done on the Zero 2 W with the pins muxed at run time, section 2q); `stty -f /dev/cuau1.lock` shows `crtscts` while started and not after stop; the duplex run of 2k. On the Pi 4 the same without `-L` in `rpibt_power_flags` |
| Pi 3 B: the duplex run with 1 MB each way, on the stock and on the patched `ng_btsocket` (section 2l); pairing is done (section 2n) | the board as left by section 2n, on `rpibtmu` with flow control; the phone's test program started over ADB; the patched module needs a boot with `rpibt_enable="NO"` unless the stock one can be unloaded |
| Pi 5: a start at boot through `rpibt_kenv` and `rpibt_modules`, `hw.rpi5bt.pull=1`, `hw.rpi5bt.afe=1` under a load that fills the 3000000 line, and the hang at stop after `afe=1` | the board as in [pi5.md](pi5.md) section 6, the serial console attached; the owner's consent for a reboot; a peer faster than a Pi 3 B's 115200 line for the load |
| Pi 4 and Zero 2 W: RFCOMM in both directions (with the credits patch and the listener fix) and Wi-Fi during a Bluetooth data link | the Zero 2 W as left by section 2q; for Wi-Fi a TCP peer that answers ICMP and `tools/coex-test.sh` |

## 4. On-board test scripts

`tools/radio-test.sh` is what the sessions of section 3 run. `make install` puts it, the scripts of section 4a and their two libraries (`bt-test-lib.sh`, `radio-test-lib.sh`) in `PREFIX/share/rpibt`; keep the libraries beside the scripts. The script reads the `-q` output of the programs with `btKv` and checks the console with `btOnConsole`, both from `bt-test-lib.sh` (the same two functions as section 4a); `radio-test-lib.sh` holds only what is specific to its cycles. `fw-test.sh` and `radio-test.sh -s patch` both power the radio and run `rpibtprobe` and `rpibtfw`, but they stay two scripts: `radio-test.sh` is the cycle harness (log flushed ahead of every step, undo in reverse, clean-check, stages up to the stack), `fw-test.sh` is a session script with check lines, masked addresses and the min, max and mean patch time. Calling one from the other would change one of those outputs, so only the helpers are shared. Written and host-tested on stub commands (`tests/sh/test_radio_test.sh`, `test_radio_test_fail.sh`); on a board only the `power` stage has run (Pi 4, section 2c); the programs and `rc.d/rpibt` it drives ran by hand on the Zero 2 W (section 2e). As root, one person at the board:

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

Output it parses, to check on the board: `rpibtprobe -q` and `rpibtfw -q` (the script passes `-q`) print one `key=value` line per fact, and the script reads only those: `lmpSubversion` and `address` from `rpibtprobe`; `lmpSubversionBefore`, `lmpSubversionAfter`, `address` and `timeMs` from `rpibtfw`. The prose output of the two tools is not read. `ngctl msg <node>: get_stat` fields `name=number` separated by blanks (`bytesRecv=97 pcktsRecv=10 ...`), any layout around them is ignored; `hccontrol read_bd_addr` the last `xx:xx:xx:xx:xx:xx` on any line. `ngctl` leaves out every counter that is zero (section 2g), so an absent name counts as 0; a reply without an `Args:` line fails the cycle as `counters-parse`. The key names are read in `tools/rpibtprobe.c` and `tools/rpibtfw.c` and checked against stand-in tools in the host tests; the two programs print these keys against the real radio (section 2f). `get_stat` and `hccontrol` output have been through `stack-test.sh` on a board (section 2g), not yet through this script.

## 4a. Scripts for the remaining sessions

Five scripts, one per session of section 3, share `tools/bt-test-lib.sh`, which `radio-test.sh` uses too (keep it next to them). They are run as root with `sh tools/<name>.sh` from a checkout, or from `PREFIX/share/rpibt` after `make install`. Written and host-tested on stub commands (`tests/sh/test_bt_*.sh`); `fw-test.sh`, `stack-test.sh`, `link-test.sh` and `le-test.sh` have run on boards (sections 2f, 2g, 2m and 2p); `coex-test.sh` has not: the output formats of `ping`, `dd` and `nc` that it parses are written from the manual pages and must be checked on the first run **[U]**.

What they have in common:

- One line per check, `check <label>: <ok> of <total> ok` (or `FAILED`, then one `detail:` line), and at the end a `summary: name=... checksOk=N checksTotal=M key=value ...` line and `<name>: N of M checks ok`. Exit status 0 only if every check passed, 1 if one failed, 2 for a usage error or a refusal before anything was touched, 130 after INT, TERM or HUP.
- Addresses (Bluetooth, MAC) show their first three bytes and `xx:xx:xx` for the rest, in every line; `-A` shows them in full. Raw tool output goes to a private work directory under `TMPDIR` that is removed at exit; nothing is written to `/etc`, `rc.conf`, `loader.conf` or `config.txt`.
- Whatever a script changes is undone at exit and on INT, TERM and HUP: the Bluetooth stack (`service rpibt`) is left running or stopped as it was found, background `l2ping` and `hcsecd` are stopped, power and `btc_mode` are put back (per script below).
- The scripts refuse to run when their parent process is `timeout(1)` (exit 2, before anything is touched). `rpibtattach`, started by `service rpibt`, stays in the process group of the script, and `timeout` kills that group when it ends: the board is left with an `ubt8hci` node and no `ng_h4` node until `onestop` and `onestart`. Run them in the foreground or under `nohup`.
- Node and service: `-N node` (default `ubt8`, or `RPIBT_NODE`), `RPIBT_SERVICE` (default `rpibt`). No loop prints more than its result lines.

### fw-test.sh: patch load on the real radio

`fw-test.sh [-n cycles] [-d tty] [-s speed] [-r rtsPin] [-f file | -D dir] [-a addr] [-A]`. Run on the Zero 2 W, section 2f. `-r` (or `RPIBT_RTS_PIN`, controller `RPIBT_RTS_GPIO_DEVICE`, default `/dev/gpioc0`) names a pin `rpibtpower` holds low while the radio is powered; the mini UART route needs `-r 31`. Defaults and power-line variables as `radio-test.sh` (`RPIBT_TTY`, `RPIBT_SPEED`, `RPIBT_GPIO_DEVICE`, `RPIBT_POWER_PIN`, `RPIBT_POWER_FLAGS`, `RPIBT_BINDIR`, `RPIBT_FIRMWARE_DIR`, `RPIBT_FIRMWARE_FILE`, `RPIBT_BDADDR`). Each cycle: `rpibtpower cycle`, `rpibtprobe -q`, `rpibtfw -q -S auto`, `rpibtpower off`. Refuses (exit 2) when the tty is the system console (unless `RPIBT_ALLOW_CONSOLE=1`) or `rpibt` is running. Changes: the power line; powered off at exit.

Checks: `probe` (`reset=ok`, cycles of N), `patch` (`result=ok`), `consistent` (before and after subversion, patch file, address and record count equal in every cycle; the time is not compared). Per cycle: `cycle n: result=ok before=0x.... after=0x.... patch=<file> addr=... records=N timeMs=N`. Keys: `lmpSubversionBefore`, `lmpSubversionAfter`, `patch` (the file `rpibtprobe` names for the subversion read before the load), `address`, `timeMsMin`, `timeMsMax`, `timeMsAvg`, `probeResetRetries` (cycles in which Reset was answered only on `rpibtprobe`'s second try).

### stack-test.sh: the radio behind ng_h4

`stack-test.sh [-n cycles] [-r reads] [-N node] [-I] [-A]`; 10 cycles and 10 reads by default. `service rpibt onestart`, `hccontrol read_bd_addr` `reads` times, `get_stat` counters, then `cycles` times `onestop` and `onestart` with one read each; `-I` adds `hccontrol inquiry` (a second device in range). Changes: stack state; restored at exit.

Checks: `start`, `readBdAddr`, `addressStable`, `counters`, `stopClean` (node gone after every `onestop`), `cycle`, `countersAfter`, `inquiry` (with `-I`). Keys: `address`, `beforeRx`, `beforeTx`, `beforeDropsIn`, `beforeDropsOut`, `beforeErrors` and the same with `after` (`Rx` and `Tx` are `pcktsRecv` and `pcktsSent`; `Errors` sums `badIndicator`, `oversize`, `skipped`, `idleResets`, `errorsOut`), `inquiryResponses`. The counters belong to the node, so `after` counts from the last start.

### link-test.sh: data link, pairing, SDP

`link-test.sh -a peer [-c count] [-n cycles] [-N node] [-T seconds] [-P] [-A]`; 1000 packets and 10 cycles by default. The `l2ping` of the counted run and the one of the pairing end by a time limit (`timeout(1)`, needed): `-T seconds` or `RPIBT_L2PING_LIMIT` (`-T` wins), default `count` plus 60 (`l2ping` sends one packet a second unless `RPIBT_L2PING_FLAGS` says otherwise); the pairing ping gets the lesser of that and 30 s. On expiry the check fails with `l2ping did not finish within N s; peer gone or link stuck`, the key `l2pingTimedOut=1` is set, the later phases are skipped and the status is 1. The stop and start cycles end their `l2ping` themselves. `RPIBT_L2PING_FLAGS` adds `l2ping` flags (for example to shorten the gap between packets; with the default gap 1000 packets take a long time), `RPIBT_PIN` is the pin of the scratch entry (`0000`). Order: start the stack; counters; pairing (an `sdpd -d` when none runs, an `hcsecd -d -f` on a configuration written to the work directory, `write_authentication_enable 1`, one `l2ping`); `l2ping -c count`; `sdpcontrol -a peer browse`; counters again; then `cycles` times: an `l2ping` in the background, counters read, `onestop`, `onestart`, `read_bd_addr`. `-P` leaves the pairing out (no `sdpd`, no `hcsecd`, no `write_authentication_enable`, no `pairing` check: 8 checks instead of 9), for a peer that answers without authentication. Without `-P` it refuses (exit 2) when an `hcsecd` already runs. Changes: stack state, authentication enable (reset by the next radio start), a background `sdpd`, `hcsecd` and `l2ping`; all stopped or restored at exit (an `sdpd` that already ran is left running). Without an SDP server the peer may drop the bond right after pairing (section 2i). The second device must be discoverable, accept a connection and use the pin of the scratch entry. Run on the Zero 2 W against a phone: without `sdpd` the 1000-packet `l2ping` did not finish because the phone dropped the bond (section 2h); with it 9 of 9 checks (section 2i). Every `l2ping` the script waits for runs in the background under `wait`, so INT, TERM or HUP stop the script at once and the cleanup kills that `l2ping` (host tests; the time limit has not expired on a board). Run on the Pi 5 against a Pi 3 B: [pi5.md](pi5.md) section 6.

Checks: `start`, `countersBefore`, `pairing` (reply to the ping with authentication on, `hcsecd` still alive), `l2ping` (replies with `result=0`, of `count`), `sdp` (at least one `Record Handle`), `countersAfter`, `dropsIn` and `dropsOut` (zero after the run), `cycleUnderTraffic`. Keys: `sdpServer` (`started` or `running`), `beforeDropsIn`, `beforeDropsOut`, `afterDropsIn`, `afterDropsOut`, `l2pingRttMs` (mean of the `time=` values), `sdpRecords`, `cycleDropsInSum`, `cycleDropsOutSum` (counters read just before each stop).

### le-test.sh: Low Energy

`le-test.sh [-a leAddr] [-t public|random] [-s scanSeconds] [-N node] [-A]`. The steps of [low-energy.md](low-energy.md) section 7 that base FreeBSD 15.1 can do, one check each: `reset`, `readBdAddr`, `readBufferSize`, `leReadBufferSize`, `readLeHostSupport` (and `writeLeHostSupport` when it reads 0), `leReadFeatures`, `leEnable`, a passive scan (`scanParam`, `scanEnable`, `scanDisable` after `-s` seconds, 10 by default), `readNeighborCache` and `leScanSeen`, then `advertisingParam`, `advertisingData`, `advertisingEnable`, `advertisingDisable`. The scan uses `le_set_scan_param` and `le_set_scan_enable` and reads the advertisers from the neighbour cache, because `hccontrol le_scan` and `le_connect` never return on arm64 ([low-energy.md](low-energy.md) section 4). A step passes when `hccontrol` succeeds, prints no error line and, where the plan's table names one, prints that text; `leScanSeen` passes when the cache lists at least one device. With `-a`, and only when `rpibtatt` is on `PATH` (installed by `make install`, see `rpibtatt(8)`), the step `attExchange` runs `rpibtatt -q -n -a <leAddr> -t <type>`: the stack opens its own link for the L2CAP socket on the ATT channel, the program does the Exchange MTU and reads the Device Name; the check passes on exit 0, which an ATT Error Response also gives, and the keys `attMtu` (ATT_MTU in use) and `attName` (`ok` or `error`) say what came back; the name itself is not printed. Without `-a` the key `skipped=connect` says so; with `-a` and no `rpibtatt` the key is `skipped=att`. Every external command runs under `timeout(1)` (15 s for `hccontrol` and `service`, 60 s for `rpibtatt`), so the script ends even when a command does not. Changes: stack state, scanning, advertising, a link made by `rpibtatt`; scanning and advertising are switched off and the stack put back at exit, and L2CAP drops the link 5 s after the socket closes (`sys/netgraph/bluetooth/l2cap/ng_l2cap_misc.c:193-198`, `ng_l2cap_main.c:121`). Keys: `scanReports`, `attMtu`, `attName`. `rpibtatt` is host-tested on a scripted peer (section 1) and builds on the Pi 4 against FreeBSD's `<bluetooth.h>` (section 2p); it has not run against a real peer **[U]**. For a board-to-board run, `rpibtatt -R` on the peripheral answers on the link the central opened (`-N` name, `-m` MTU) and `rpibtatt -d ms` on the central waits for it ([low-energy.md](low-energy.md) section 7); host-tested, not run on a board.

### coex-test.sh: Wi-Fi alone against Wi-Fi with Bluetooth traffic

`coex-test.sh -p wifiPeer -b btPeer [-t pingTarget] [-i wlan] [-P port] [-M mbytes] [-c pings] [-r runs] [-m "modes" -W] [-A]`. `wifiPeer` is an IP address that runs `nc -l port > /dev/null` (port 5001, 100 MB, 20 pings and 3 runs by default); the latency is pinged against `pingTarget`, an address or name on the Wi-Fi that answers ICMP (default `wifiPeer`, which then must answer ICMP as well as TCP; the transfer always goes to `wifiPeer`); `btPeer` answers `l2ping`; `wlan` (default `wlan0`) must be associated. Environment: `RPIBT_BTC_SYSCTL` (`hw.cywfm.btc_mode`), `RPIBT_NC_FLAGS` (`-N`), `RPIBT_L2PING_FLAGS`. Per condition: `ping -c pings -i 0.2`, then `dd if=/dev/zero bs=1m count=mbytes | nc`, the rate taken from the line `dd` prints; this pair runs `runs` times and the report is the median (for an even count the mean of the middle two; runs without a value are left out). Condition `Alone` runs with the Bluetooth stack stopped, `Bt` with the stack started and an `l2ping` running.

Without `-m` the conditions run at the `btc_mode` the Wi-Fi driver shows now (read only, prefix `cur`) and nothing is written. `-m "1 0"` runs them at each listed mode (prefixes `m1`, `m0`) and needs `-W`: the write is `sysctl hw.cywfm.btc_mode=N`, the owner's consent to change the Wi-Fi firmware's setting, and the value found at the start is written back at exit. As far as [coexistence.md](coexistence.md) says, the Wi-Fi driver's sysctl is read-only, so until that driver offers a write the write fails and the mode is reported as `FAILED`; any other way of setting `btc_mode` is outside this repository. Changes: stack state (stopped for the `Alone` part, restored at exit), `btc_mode` with `-W`.

Checks per condition (`<p>` is `cur`, `m1`, `m0`): `<p>AlonePing`, `<p>AloneTcp`, `<p>BtPing`, `<p>BtTcp` (runs that worked of `runs`), `<p>BtLink` (replies to the background `l2ping`), and `<p>Write` per mode with `-W`. Keys: `btcModeStart`, and per condition `<p>AloneRttAvgMs`, `<p>AloneLossPct`, `<p>AloneMbit`, `<p>BtRttAvgMs`, `<p>BtLossPct`, `<p>BtMbit` (all medians of the runs), `<p>BtL2pingReplies`, `<p>BtOverAlonePct` (throughput with Bluetooth traffic as a percentage of alone). Latency and throughput are measured one after the other, not at the same time. Three runs give a median, not a distribution: raise `-r` or repeat the script before drawing a conclusion.
