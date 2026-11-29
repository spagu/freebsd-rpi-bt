# Plan

Goal: the Bluetooth radio of the Raspberry Pi Zero 2 W, Pi 4 Model B and Pi 5 Model B usable from FreeBSD's own Bluetooth stack (`ng_hci(4)` and above), started from `rc.conf(5)`.

State on 2026-11-29: no code. The facts behind this plan are in [background.md](background.md).

## Constraints set by the project owner

- **No kernel rebuild.** Whatever goes into the kernel is a loadable module for stock GENERIC.
- **Native FreeBSD code**, BSD-2-Clause, `style(9)`, no LinuxKPI. The upper layers are FreeBSD's netgraph Bluetooth stack; this project does not write a stack of its own.
- **One capability per step.** Each step is built, run on a board and judged by what the board shows. A step that fails still reports how far it got.
- **Other drivers are read for facts about the chip, not for code.** A command number, a record layout or an order of steps is a fact and is quoted with its source. No function is copied or translated line by line.
- **Unverified statements carry [U]** and the probe that would settle them.

## Working assumptions, to be verified by the reconnaissance tasks

Each of these is a guess until its task has read the sources or the board.

| Assumption | Why it matters | Settled by |
| --- | --- | --- |
| A program can open the radio's UART as a tty (`/dev/cuau*`) on GENERIC once the device tree enables that UART and the console is elsewhere | it decides whether the first steps need any kernel code | T01 |
| On the Zero 2 W the PL011 that reaches the radio is today the system console | the console must move before the radio can be used; the serial console is also the way into the board | T01 |
| `ng_tty(4)` can hand the UART's bytes to a new netgraph node, and that node can give `ng_hci(4)` whole HCI packets on its `drv` hook | it is the route without a kernel rebuild | T02 |
| The removed `ng_h4` and `hcseriald` (BSD licence, last in the tree before 2021-09-30) show what the old route needed and why it stopped compiling | it tells what changed in the tty and netgraph interfaces since | T02 |
| The bring-up order is: reset, read version, download patch, new baud rate, set address | it shapes the loader | T03 |
| The patch files may be redistributed | it decides between files in the repository and a fetch script | T04 |
| The power line is a GPIO a program can drive (`gpioctl(8)`) on every board | on the Pi 4 the line sits on a GPIO expander that may need its own access path | T01, T15 |

## Parts, as planned before the design task

| Part | Where it runs | Purpose |
| --- | --- | --- |
| power and UART set-up | script or small program | radio out of reset, UART at the right speed and flow control |
| patch loader | userland program | sends the patch file with vendor HCI commands, checks the version before and after |
| H4 framer | pure code with host tests, then a netgraph node in a loadable module | turns the byte stream into HCI packets and back |
| start-up | `rc.d` script | power, patch, tty to netgraph, in that order, from `rc.conf(5)` |

The names of the module, the node type and the programs are chosen in T05.

## Decisions

None yet. Each decision is recorded here with its date and the task that took it.
