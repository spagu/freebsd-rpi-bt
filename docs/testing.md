# Testing: what is proven and what is not

Three kinds of evidence exist: host tests (any POSIX host with a C compiler), a board run against a simulated radio, and nothing yet against the real radio. This document keeps them apart. Marks as in [background.md](background.md): **[R]** read or run on a board with the command named.

## 1. Host tests

```sh
make test       # build and run everything below
make coverage   # the same, plus per-file line coverage of the host-built files
sh tests/run-stub-tests.sh coverage   # per-file line coverage of the FreeBSD-only files
```

`make test` builds with `-Wall -Wextra -Werror` and gcov instrumentation, needs `gcc`, `gcov` and `sh`; the Makefile dry-run test also needs BSD make (`bmake`) and is skipped with a message when there is none. Everything runs unprivileged and touches no device, board or network.

| Group | Files | Result on the last run | What it covers |
| --- | --- | --- | --- |
| C tests of pure code and `lib/` | `tests/test_*.c`, 16 programs | 2749 assertions, 0 failures | `driver/h4frame.c` (framing, resynchronisation, limits, accept mask, idle drop); `lib/bthci.c` (command and event encoding, decoding); `lib/btaddr.c` (parse, format, default-address test, address from the board serial); `lib/hcd.c` (patch file validation, subversion to file name); `lib/btplan.c` (address decision); `lib/btuart*.c` (tty line, command exchange, trace, error and timeout paths, injected I/O faults, against a radio simulated on a pseudo-terminal); `lib/btbringup*.c` and `lib/btpatchfile.c` (every step and every failure of the bring-up, including a full patch file) |
| Shell tests | `tests/sh/test_*.sh` | 154 checks, 0 failures | `tools/fetch-firmware.sh` (43: verify, copy, download, bad sums, partial files); `tools/firmware.list` against the files in `firmware/` (19); `rc.d/rpibt` with stub programs (33: stage order, undo in reverse, Pi 4 flags, stale stack, no power pin, no serial, already running, stop, status); the top-level and `tools/` Makefiles under BSD make, dry run (59: install and uninstall paths with `DESTDIR`, `PREFIX`, `MODDIR`, `MANDIR` moved, help text) |
| FreeBSD-only code on stubs | `tests/stub/` | 1030 assertions, 0 failures | `tools/rpibtpower.c` on a stub `libgpio` (121); `tools/rpibtattach.c` and `tools/rpibtlink.c` on a stub `libnetgraph`, `libutil` and `kldload` (215); the `ng_h4` node (`driver/ng_h4.c`, `ng_h4_data.c`, `ng_h4_msg.c`) on a kernel shim (694: hooks, receive and transmit paths, counters, control messages, lifetime) |

Line coverage is measured per source file: 100% of the lines of each of the 17 files (11 in `driver/h4frame.c` and `lib/`, 6 FreeBSD-only files on stubs). The host-built files also have the limit enforced by `make coverage` (100% for `h4frame`, `bthci`, `btaddr`, `hcd`, `btplan`; 98% for the rest); the stub coverage run enforces 98%.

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
| Pi 4: build, `config.txt`, the power line on the firmware expander (`/dev/gpioc1` pin 0, `-H -I`), the UART name, the pins 30 and 31 mux | the owner at the board; the board was not reachable |
| Pi 5 | nothing to run: FreeBSD 15.1 has no driver for the UART the radio sits on |
