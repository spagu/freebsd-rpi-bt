> **This repository has moved.** The code is now in [`drivers/bluetooth` of spagu/freebsd-rpi-drivers](https://github.com/spagu/freebsd-rpi-drivers/tree/main/drivers/bluetooth). New work and releases happen there; this repository stays for its history.

<h1 align="center">freebsd-rpi-bt</h1>

<p align="center">On-board Bluetooth for Raspberry Pi under FreeBSD, HCI over UART. <b>Runs on the Pi Zero 2 W, Pi 3 B and Pi 4 (mini UART route) and on the Pi 5 (with <code>rpi5bt</code> and <code>rpigio</code>).</b></p>

<p align="center">
  <img alt="FreeBSD 15.1 arm64" src="https://img.shields.io/badge/FreeBSD-15.1%20arm64-AB2B28?style=flat-square&labelColor=1f2328&logo=freebsd&logoColor=white">
  <img alt="Raspberry Pi 4 Model B, 5 Model B and Zero 2 W" src="https://img.shields.io/badge/Raspberry%20Pi-4%20B%20%C2%B7%205%20B%20%C2%B7%20Zero%202%20W-C51A4A?style=flat-square&labelColor=1f2328&logo=raspberrypi&logoColor=white">
  <img alt="Status: Zero 2 W, Pi 3 B, Pi 4 and Pi 5 run" src="https://img.shields.io/badge/status-Zero%202%20W%2C%20Pi%203%20B%2C%20Pi%204%2C%20Pi%205%20run-9A6700?style=flat-square&labelColor=1f2328">
  <img alt="Host tests: 100% line coverage per file" src="https://img.shields.io/badge/host%20tests-100%25%20line%20coverage-2DA44E?style=flat-square&labelColor=1f2328">
  <img alt="Licence BSD-2-Clause" src="https://img.shields.io/badge/licence-BSD--2--Clause-6E7781?style=flat-square&labelColor=1f2328">
</p>

<p align="center">
  <img alt="Four-panel comic: a red daemon and an AI assistant bring up Bluetooth over UART on a Pi 4, a Pi 5 and a Pi Zero 2 W, chase a framing error at high speed and a radio that does not answer HCI Reset, and end with all three boards reporting success" src="docs/images/three-boards-comic.jpg" width="820">
</p>

<p align="center"><sub>The goal, not the state: AI-assisted work in progress; the Zero 2 W, Pi 3 B, Pi 4 and Pi 5 run.</sub></p>

The Wi-Fi chip on the Raspberry Pi 4 Model B, Pi 5 Model B and Pi Zero 2 W has a Bluetooth radio in the same package, on a UART. FreeBSD 15.1 has the upper Bluetooth layers (`ng_hci(4)` and above) but no HCI transport over a UART, no loader for the radio's patch file and no control of its power line. This repository adds them as a loadable module for stock GENERIC and four small programs: no kernel rebuild.

```
tty  <->  ng_tty(4)  <->  ng_h4 (new)  <->  ng_hci(4)  <->  ng_l2cap(4), sockets, hccontrol(8)
```

## State

**Works** on the Pi Zero 2 W with the radio on the mini UART: the patch loads into the real radio, `service rpibt` starts the stack at boot and stops it, `hccontrol` reads the address and version, an inquiry finds devices nearby, and `l2ping` and SDP reach a phone, also across stop and start of the stack, a pairing with the phone holds across reconnects, and `rfcomm_sppd` carries 1 MB to and from the phone in each direction alone. On the Pi 3 B and Pi 4, also on the mini UART, the patch loads, `service rpibt` starts the stack at boot, and `l2ping` and SDP reach a phone without pairing; a pairing holds across reconnects on the Pi 3 B with a phone and on the Pi 4 with a Zero 2 W ([docs/testing.md](docs/testing.md) sections 2n, 2p). RTS/CTS flow control on the mini UART (`rpibt_flow`) runs on the Pi 3 B and, enabled at run time, on the Zero 2 W, with the `rpibtmu` module. The kernel path also runs against a simulated radio, and the host tests cover every source line. Details: [docs/testing.md](docs/testing.md).

**On the Pi 5** the radio runs at 115200 and 3000000: data link, pairing with a PIN, reconnects on the stored key, inquiry and SDP work against a Pi 3 B ([docs/pi5.md](docs/pi5.md)). **Known limits:** after `hw.rpi5bt.afe=1` the Pi 5 hung once at stop and unload and not in later attempts; leave it at 0 on a board you cannot power cycle ([docs/pi5.md](docs/pi5.md) section 4); the serial link both ways at once (FreeBSD's RFCOMM socket drops frames, [docs/testing.md](docs/testing.md) section 2l); `rfcomm_sppd` as a server (needs a FreeBSD kernel fix, [docs/freebsd-bug-rfcomm-listener.md](docs/freebsd-bug-rfcomm-listener.md)); on the Pi 4 the first HCI_Reset after a power-up is sometimes unanswered, which `rpibtprobe` retries ([docs/chip.md](docs/chip.md) section 3). **Low Energy:** scanning works through `hccontrol` (`le_scan` itself hangs on arm64); a connection between two FreeBSD boards does not come up, so ATT is not run ([docs/low-energy.md](docs/low-energy.md) section 9). **Wi-Fi next to Bluetooth** on the Pi 4: throughput stays at 96 percent while an inquiry runs, ping latency rises ([docs/coexistence.md](docs/coexistence.md)). **Not tested on a board:** Wi-Fi next to a Bluetooth data link. The userland tools, `ng_h4` and `rpibtaux` also build and pass the host tests on a Pi 2 (armv7); that board has no radio. The full list: [docs/testing.md](docs/testing.md) section 3.

## Boards

| Board | Chip | Builds | Status |
| --- | --- | --- | --- |
| Pi Zero 2 W | 43430 family | yes | runs on the mini UART route (overlay, `core_freq=250`, `rpibtaux` loaded from `loader.conf`), starts at boot: [docs/testing.md](docs/testing.md) section 2e |
| Pi 3 Model B | 43430 family | yes | runs on the mini UART route as on the Zero 2 W, power line on the firmware expander, starts at boot, data link to a phone without pairing: [docs/testing.md](docs/testing.md) section 2n |
| Pi 4 Model B | CYW43455 | yes | runs on the mini UART route (overlay, `core_freq=250` and `core_freq_min=250`, `rpibtaux` loaded from `loader.conf`, `rpibtpower -L`), starts at boot, data link and pairing: [docs/testing.md](docs/testing.md) sections 2m, 2p |
| Pi 5 Model B | CYW43455 | yes | runs at 115200 and 3000000 with `rpi5bt.ko` (`hw.rpi5bt.pins=2`), `rpigio` of spagu/freebsd-rpi-soc for BT_ON and `rpibt_rts_tty="YES"`: start and stop, inquiry, data link, pairing, SDP, Low Energy scan; starts at boot ([docs/pi5.md](docs/pi5.md)) |

The Wi-Fi radio of the same chips is driven by `cywfm`, a separate module in a separate repository.

## Quick start

On a FreeBSD 15.1 arm64 board with `/usr/src/sys`. On a pkgbase image the base Bluetooth tools (`hccontrol`, `l2ping`, `sdpd`, `hcsecd`, `libbluetooth`) are not installed: enable the `FreeBSD-base` repository and `pkg install FreeBSD-bluetooth FreeBSD-bluetooth-lib FreeBSD-bluetooth-dev` first.

```sh
make                      # help
make module tools         # ng_h4.ko and the four programs
make install              # as root: module, programs, rc script, patch files, man pages
```

The radio's UART must first be freed from the console: [docs/hardware.md](docs/hardware.md) section 5. For the Zero 2 W, Pi 3 B and Pi 4 the route that ran is the mini UART: `dtoverlay=rpibt-miniuart` and `core_freq=250` in `config.txt`, built from [dts/rpibt-miniuart.dtso](dts/rpibt-miniuart.dtso) with `dtc` (in base):

```sh
dtc -@ -I dts -O dtb -o <boot partition>/overlays/rpibt-miniuart.dtbo dts/rpibt-miniuart.dtso
```

The boot partition (the FAT partition with `config.txt`) is mounted at `/boot/msdos` or `/boot/efi`; `mount` shows which. Then `/etc/rc.conf`:

```sh
rpibt_enable="YES"
rpibt_tty="/dev/cuau1"
rpibt_rts_pin="31"
rpibt_rx_quiet="YES"
```

and `/boot/loader.conf` ([rpibtaux(4)](man/rpibtaux.4)):

```sh
rpibtaux_load="YES"
hw.rpibtaux.mode="2"
```

For the Pi 4 the route is the same overlay with `core_freq=250` and `core_freq_min=250`, the same two `loader.conf` lines, and in `/etc/rc.conf` the power line on the firmware expander and RTS asserted after power-up (`-L`, [rpibtpower(8)](man/rpibtpower.8)):

```sh
rpibt_enable="YES"
rpibt_tty="/dev/cuau1"
rpibt_gpio_device="/dev/gpioc1"
rpibt_power_pin="0"
rpibt_power_flags="-H -I -L"
rpibt_rts_pin="31"
rpibt_rx_quiet="YES"
```

On the Pi 3 B the power line is the Pi 4's (`rpibt_gpio_device="/dev/gpioc1"`, `rpibt_power_pin="0"`, `rpibt_power_flags="-H -I"`) without `-L`; the default pin 42 is its USB and Ethernet clock, and `rc.d/rpibt` refuses a pin the firmware set to an alternate function ([rpibt(8)](man/rpibt.8)).

On the Pi 5, `rpibt_kenv` and `rpibt_modules` set the tunables and load `rpigio` and `rpi5bt` at start, so it starts at boot without `loader.conf` lines; the variables are in [docs/pi5.md](docs/pi5.md) section 4 and `man rpibt`.

Then `service rpibt start`, `service rpibt status`, `hccontrol -n ubt8hci read_bd_addr`. Every variable: `man rpibt`.

`rpibtfw` and `rc.d/rpibt` refuse a UART speed above 115200 while the PL011 has no baud clock ([docs/uart-speed.md](docs/uart-speed.md)). `rpibtfw -S auto` reads the board serial itself, and `-q` on `rpibtfw` and `rpibtprobe` prints `key=value` lines for scripts.

Host tests: `make test` and `make coverage` from the root work with GNU make (Linux) and BSD make (FreeBSD). See [docs/testing.md](docs/testing.md).

## Repository layout

A monorepo.

| Directory | Contents |
| --- | --- |
| `driver/` | modules `ng_h4` and `rpibtaux`, the pure H4 framer; `rpibtmu`, the mini UART driver with `patches/uart_dev_mu.diff` (receiver off until open, divisor, transmit idle on an empty FIFO, RTS/CTS flow control) for testing that patch on GENERIC ([rpibtmu(4)](man/rpibtmu.4)); `rpibtuart`, a read-only probe of the PL011 and its firmware power state ([rpibtuart(4)](man/rpibtuart.4)) |
| `patches/` | proposed FreeBSD changes: `uart_dev_mu.diff` (mini UART) and `ng_btsocket_rfcomm_credits.diff` (RFCOMM credit flow control, [docs/testing.md](docs/testing.md) section 2l) |
| `lib/` | HCI, tty, patch loader code shared by the programs |
| `tools/` | `rpibtpower`, `rpibtprobe`, `rpibtfw`, `rpibtattach`, `fetch-firmware.sh`, `firmware.list`, `radio-test.sh` (on-board test, [docs/testing.md](docs/testing.md)) |
| `rc.d/` | `rpibt`, the start script |
| `firmware/` | the radios' patch files and their licence |
| `tests/` | host tests, stub tests, shell tests |
| `man/` | `ng_h4(4)`, `rpibtaux(4)`, `rpibtmu(4)`, `rpibtuart(4)`, `rpi5bt(4)`, `rpibt(8)`, `rpibtpower(8)`, `rpibtprobe(8)`, `rpibtfw(8)`, `rpibtattach(8)`, `rpibtatt(8)` |
| `docs/` | background, findings, chip, hardware, uart-speed, plan, testing, coexistence |
| `dts/` | `rpibt-uart-clock.dtso`, overlay giving the PL011 a baud clock; `rpibt-miniuart.dtso`, radio on the mini UART ([docs/testing.md](docs/testing.md) section 2e) |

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
