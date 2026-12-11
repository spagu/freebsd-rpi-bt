# Plan

Goal: the Bluetooth radio of the Raspberry Pi Zero 2 W, Pi 4 Model B and Pi 5 Model B usable from FreeBSD's own Bluetooth stack (`ng_hci(4)` and above), started from `rc.conf(5)`.

State: all code is written and host-tested, the module and the programs build on all three boards, and on the Zero 2 W with the radio on the mini UART the patch loads into the real radio and `hccontrol` reads the address and version through `ng_h4`; the stack starts at boot, an inquiry finds devices, and `l2ping` and SDP reach a phone, also with a pairing that holds. On the Pi 4, on the same route, the patch loads and the stack starts at boot ([testing.md](testing.md) section 2m). A data link on the Pi 4, the serial link both ways at once, Low Energy and coexistence have not run. What is proven and what is not: [testing.md](testing.md). The facts behind this plan are in [background.md](background.md), [findings.md](findings.md), [chip.md](chip.md) and [hardware.md](hardware.md).

## Constraints set by the project owner

- **No kernel rebuild.** Whatever goes into the kernel is a loadable module for stock GENERIC.
- **Native FreeBSD code**, BSD-2-Clause, `style(9)`, no LinuxKPI. The upper layers are FreeBSD's netgraph Bluetooth stack; this project does not write a stack of its own.
- **One capability per step.** Each step is built, run on a board and judged by what the board shows. A step that fails still reports how far it got.
- **Other drivers are read for facts about the chip, not for code.** A command number, a record layout or an order of steps is a fact and is quoted with its source. No function is copied or translated line by line.
- **Unverified statements carry [U]** and the probe that would settle them.

## Working assumptions

Status: held, not held, or still open, with the reason.

| Assumption | Why it matters | Status and what settled it |
| --- | --- | --- |
| A program can open the radio's UART as a tty (`/dev/cuau*`) on GENERIC once the device tree enables that UART and the console is elsewhere | it decides whether the first steps need any kernel code | Held for the device: on the Zero 2 W the PL011 is `/dev/ttyu0` and `/dev/cuau0` (`ls /dev/cuau*`), and the programs open a tty raw 8N1 without `CRTSCTS`. Held for the radio's own UART on the mini UART route: `/dev/cuau1`, opened by `rpibtprobe` and `rpibtattach` on the Zero 2 W ([testing.md](testing.md) section 2e). The PL011 route did not answer ([testing.md](testing.md) section 2a) |
| On the Zero 2 W the PL011 that reaches the radio is today the system console | the console must move before the radio can be used; the serial console is also the way into the board | Held: `sysctl kern.console` is `ttyu0,ttyv0` with `dtoverlay=disable-bt`, and the PL011 is the only UART (`sysctl dev.uart.0.rclk`, `ofwdump`). The `config.txt` change that moves the radio off it (route A, mini UART) was made on the Zero 2 W and the console stayed on the PL011 ([testing.md](testing.md) section 2e) |
| `ng_tty(4)` can hand the UART's bytes to a new netgraph node, and that node can give `ng_hci(4)` whole HCI packets on its `drv` hook | it is the route without a kernel rebuild | Held on the board: the node `ng_h4` (hooks `tty` and `hook`) did it, `hccontrol -n ubt8hci read_bd_addr` answered 10 of 10 and the stack built with `service bluetooth onestart ubt8` unchanged. The radio on the other side was simulated |
| The removed `ng_h4` and `hcseriald` (BSD licence, last in the tree before 2021-09-30) show what the old route needed and why it stopped compiling | it tells what changed in the tty and netgraph interfaces since | Held as interface facts, read in the removed sources and the 15.1 tree ([findings.md](findings.md)): no hook removal in `ng_tty`, per-byte mbufs, queued delivery under the tty mutex. No code was taken over |
| The bring-up order is: reset, read version, download patch, new baud rate, set address | it shapes the loader | Not held as written. The order implemented from [chip.md](chip.md) section 3 is: reset, read version, download the minidriver, write the patch, launch, reset, read version, write the address, optional sleep mode off, speed change last. The address is written before the speed change, not after. Whether the real chip accepts this order is open |
| The patch files may be redistributed | it decides between files in the repository and a fetch script | Held with limits: the licence in `firmware/LICENCE.cypress` allows redistribution in object form only, for use with the licensor's circuits, unmodified. The files are in the repository with the licence, `tools/fetch-firmware.sh` checks them against `tools/firmware.list` and can download them instead |
| The power line is a GPIO a program can drive (`gpioctl(8)`) on every board | on the Pi 4 the line sits on a GPIO expander that may need its own access path | Held for the Zero 2 W: SoC pin 42 on `/dev/gpioc0` reads 0 (radio in reset); driven on and off with `rpibtpower`, the radio left reset and answered ([testing.md](testing.md) section 2e). Pi 4: expander `gpioc1` pin 0 with a preset and an inverted read-back, `-H -I`, driven by hand and by `radio-test.sh -s power` ([testing.md](testing.md) section 2c). Not held for the Pi 5: the line is GIO 29 of a block FreeBSD 15.1 has no driver for |

## Parts

| Part | Where it is | Purpose |
| --- | --- | --- |
| power | `tools/rpibtpower` (userland, `libgpio`) | radio out of reset: power line, optional RTS pin, waits |
| radio probe | `tools/rpibtprobe` | the four standard HCI questions over a tty, decoded |
| patch loader | `tools/rpibtfw`, `lib/` | validates the patch file, sends it with vendor HCI commands, checks the version before and after, writes the address; `tools/fetch-firmware.sh` and `firmware/` hold the files |
| H4 framer | `driver/h4frame.c` | pure code with host tests; turns the byte stream into HCI packets; used by the node and by the userland library |
| H4 node | `driver/ng_h4*.c`, module `ng_h4` | netgraph node type `h4`: hook `tty` to `ng_tty(4)`, hook `hook` to `ng_hci(4)` |
| PL011 probe | `driver/rpibtuart.c`, `driver/pl011regs.c`, module `rpibtuart` (built in `driver/rpibtuart/`) | diagnostic only: PL011 registers read under the uart(4) lock and the firmware's power and clock state of UART0, as sysctls under `hw.rpibtuart`; one write, `poweron`. Not installed by `make install` |
| attach | `tools/rpibtattach`, `tools/rpibtlink.c` | opens the tty, builds the graph, keeps the tty open for the life of the link |
| start-up | `rc.d/rpibt` | power, patch, attach, stack, in that order, from `rc.conf(5)` |
| manual pages | `man/` | `ng_h4(4)`, `rpibtaux(4)`, `rpibtmu(4)`, `rpibtuart(4)`, `rpi5bt(4)`, `rpibt(8)`, `rpibtpower(8)`, `rpibtprobe(8)`, `rpibtfw(8)`, `rpibtattach(8)`, `rpibtatt(8)` |
| tests | `tests/` | host tests, stub tests, shell tests ([testing.md](testing.md)) |

## Decisions

- **Route.** A program opens the tty, hands it to `ng_tty(4)`, and a new node `ng_h4` frames the bytes for `ng_hci(4)`. The alternative, a device tree driver for the `bluetooth` node, cannot be a loadable module on GENERIC: nothing enumerates children of the UART node ([findings.md](findings.md)).
- **Names.** Module `ng_h4`; node type `h4`; hooks `tty` and `hook`; programs `rpibtpower`, `rpibtprobe`, `rpibtfw`, `rpibtattach`; rc script `rpibt` with `rpibt_*` variables.
- **Node name.** The node is named `ubt8` by default, because `libbluetooth` and `rc.d/bluetooth` accept only `ubt<unit>` names; `service bluetooth start ubt8` then builds the stack unchanged.
- **Line settings.** 115200 bit/s without `CRTSCTS` by default: the PL011 driver of GENERIC does no flow control and `CRTSCTS` would hold all output. A speed change is optional.
- **Tty lifetime.** The attach program keeps the tty open for the life of the link; closing it does not remove the `ng_tty` hook.
- **Patch files.** They are in the repository with their licence (the owner's decision). `tools/fetch-firmware.sh` verifies them against `tools/firmware.list` and can download them instead.
- **PL011 baud clock and flow control.** The FreeBSD 15.1 PL011 driver writes no divisor while `rclk` is 0 and has no RTS/CTS at all ([uart-speed.md](uart-speed.md) sections 1 to 3). `rclk` is handled here by the device tree overlay `dts/rpibt-uart-clock.dtso` (it gave `rclk` 48000000 on the Zero 2 W); a module that sets `rclk` in the uart softc would work too and is not written, because it adds nothing to the overlay. Flow control cannot be added from a module without fighting the driver, which rebuilds the control register on every parameter change; it goes to FreeBSD as a report, and here `rpibtpower -r 31` holds the radio's CTS input low instead. The PL011 sending nothing under route B is not explained by the driver's source; the module `rpibtuart` probes it, and if powering UART0 through the firmware makes it send, that becomes the workaround ([uart-speed.md](uart-speed.md) section 7).
- **Resynchronisation.** The framer does not reset the radio on a framing error; it drops what is not a packet start and counts it ([chip.md](chip.md) section 1).
