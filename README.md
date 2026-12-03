<h1 align="center">freebsd-rpi-bt</h1>

<p align="center">On-board Bluetooth for Raspberry Pi under FreeBSD, HCI over UART. <b>Code complete; not yet run against the real radio.</b></p>

<p align="center">
  <img alt="FreeBSD 15.1 arm64" src="https://img.shields.io/badge/FreeBSD-15.1%20arm64-AB2B28?style=flat-square&labelColor=1f2328&logo=freebsd&logoColor=white">
  <img alt="Raspberry Pi 4 Model B, 5 Model B and Zero 2 W" src="https://img.shields.io/badge/Raspberry%20Pi-4%20B%20%C2%B7%205%20B%20%C2%B7%20Zero%202%20W-C51A4A?style=flat-square&labelColor=1f2328&logo=raspberrypi&logoColor=white">
  <img alt="Status: code complete, radio not yet run" src="https://img.shields.io/badge/status-code%20complete%2C%20radio%20not%20yet%20run-9A6700?style=flat-square&labelColor=1f2328">
  <img alt="Host tests: 100% line coverage per file" src="https://img.shields.io/badge/host%20tests-100%25%20line%20coverage-2DA44E?style=flat-square&labelColor=1f2328">
  <img alt="Licence BSD-2-Clause" src="https://img.shields.io/badge/licence-BSD--2--Clause-6E7781?style=flat-square&labelColor=1f2328">
</p>

<p align="center">
  <img alt="Four-panel comic: a red daemon and an AI assistant bring up Bluetooth over UART on a Pi 4, a Pi 5 and a Pi Zero 2 W, chase a framing error at high speed and a radio that does not answer HCI Reset, and end with all three boards reporting success" src="docs/images/three-boards-comic.jpg" width="820">
</p>

<p align="center"><sub>The goal, not the state: AI-assisted work in progress, nothing has run on a board yet.</sub></p>

The Wi-Fi chip on the Raspberry Pi 4 Model B, Pi 5 Model B and Pi Zero 2 W has a Bluetooth radio in the same package, on a UART. FreeBSD 15.1 has the upper Bluetooth layers (`ng_hci(4)` and above) but no HCI transport over a UART, no loader for the radio's patch file and no control of its power line. This repository adds them as a loadable module for stock GENERIC and four small programs: no kernel rebuild.

```
tty  <->  ng_tty(4)  <->  ng_h4 (new)  <->  ng_hci(4)  <->  ng_l2cap(4), sockets, hccontrol(8)
```

## State

What works, on the host and on a board against a **simulated** radio (Pi Zero 2 W, FreeBSD 15.1-RELEASE-p7): the module `ng_h4` loads and unloads, `rpibtprobe` decodes the four HCI answers, `rpibtfw` sends all 174 records of the patch file, `rpibtattach` builds the graph, `service bluetooth onestart ubt8` builds the stack unchanged, `hccontrol -n ubt8hci read_bd_addr` answers 10 of 10, 10 of 10 full load-to-unload cycles leave no node behind, `rc.d/rpibt` starts and stops. Host tests: `make test` passes, 100% of the lines of every source file.

What has **not** run: anything against the real radio. Not done: the `config.txt` change that frees the radio's UART, the power line, the first HCI exchange with the chip, the patch load on the chip, an inquiry, `l2ping`, pairing, Low Energy, coexistence with Wi-Fi, any run on a Pi 4. The full list: [docs/testing.md](docs/testing.md).

## Boards

| Board | Chip | Builds | Status |
| --- | --- | --- | --- |
| Pi Zero 2 W | 43430 family | yes | the kernel path ran against a simulated radio; the real radio is in reset and its UART is the system console until `config.txt` is changed ([docs/hardware.md](docs/hardware.md)) |
| Pi 4 Model B | CYW43455 | not tried | not run; power line on the firmware expander is implemented (`-H -I`), untested |
| Pi 5 Model B | CYW43455 | yes | cannot reach the radio: FreeBSD 15.1 has no driver for its UART or its power-line GPIO |

The Wi-Fi radio of the same chips is driven by `cywfm`, a separate module in a separate repository.

## Quick start

**Untested on the real radio.** On a FreeBSD 15.1 arm64 board with `/usr/src/sys`:

```sh
make                      # help
make module tools         # ng_h4.ko and the four programs
make install              # as root: module, programs, rc script, patch files, man pages
```

`/etc/rc.conf` for the Zero 2 W (the defaults name `/dev/cuau0` and pin 42 on `/dev/gpioc0`):

```sh
rpibt_enable="YES"
```

For the Pi 4 the power line is on the firmware expander:

```sh
rpibt_enable="YES"
rpibt_gpio_device="/dev/gpioc1"
rpibt_power_pin="0"
rpibt_power_flags="-H -I"
```

Then `service rpibt start`, `service rpibt status`, `hccontrol -n ubt8hci read_bd_addr`. Every variable: `man rpibt`. The radio's UART must first be freed from the console: [docs/hardware.md](docs/hardware.md) section 5.

`rpibtfw` and `rc.d/rpibt` refuse a UART speed above 115200 while the PL011 has no baud clock ([docs/uart-speed.md](docs/uart-speed.md)). `rpibtfw -S auto` reads the board serial itself, and `-q` on `rpibtfw` and `rpibtprobe` prints `key=value` lines for scripts.

Host tests: `make test` and `make coverage` from the root work with GNU make (Linux) and BSD make (FreeBSD). See [docs/testing.md](docs/testing.md).

## Repository layout

A monorepo.

| Directory | Contents |
| --- | --- |
| `driver/` | module `ng_h4` and the pure H4 framer |
| `lib/` | HCI, tty, patch loader code shared by the programs |
| `tools/` | `rpibtpower`, `rpibtprobe`, `rpibtfw`, `rpibtattach`, `fetch-firmware.sh`, `firmware.list`, `radio-test.sh` (on-board test, [docs/testing.md](docs/testing.md)) |
| `rc.d/` | `rpibt`, the start script |
| `firmware/` | the radios' patch files and their licence |
| `tests/` | host tests, stub tests, shell tests |
| `man/` | `ng_h4(4)`, `rpibt(8)`, `rpibtpower(8)`, `rpibtprobe(8)`, `rpibtfw(8)`, `rpibtattach(8)` |
| `docs/` | background, findings, chip, hardware, uart-speed, plan, testing, coexistence |
| `dts/` | `rpibt-uart-clock.dtso`, overlay giving the PL011 a baud clock; `rpibt-miniuart.dtso`, radio on the mini UART (stops the boot, [docs/testing.md](docs/testing.md) section 2b) |

## Documentation

- [docs/testing.md](docs/testing.md): what is proven and what is not.
- [docs/plan.md](docs/plan.md): goal, constraints, assumptions, parts, decisions.
- [docs/background.md](docs/background.md): what FreeBSD 15.1 has and lacks, with file and line.
- [docs/findings.md](docs/findings.md): the kernel and userland interfaces the node relies on.
- [docs/chip.md](docs/chip.md): framing, commands, patch file, speeds, address.
- [docs/hardware.md](docs/hardware.md): UART, pins, power line and console per board.
- [docs/uart-speed.md](docs/uart-speed.md): PL011 baud clock and flow control on stock GENERIC, ways around, untested procedure above 115200.
- [docs/coexistence.md](docs/coexistence.md): the Wi-Fi firmware's coexistence settings.
- [firmware/README.md](firmware/README.md), [CHANGELOG.md](CHANGELOG.md)

## Licence

BSD-2-Clause, see [LICENSE](LICENSE).

The radios' patch files in [firmware/](firmware/README.md) are the vendor's binary files under their own licence, kept in that directory and not covered by BSD-2-Clause. `tools/fetch-firmware.sh` checks them against `tools/firmware.list` and can download them instead.
