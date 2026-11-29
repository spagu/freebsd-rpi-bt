<h1 align="center">freebsd-rpi-bt</h1>

<p align="center">On-board Bluetooth for Raspberry Pi under FreeBSD. <b>Planning stage: nothing runs yet.</b></p>

<p align="center">
  <img alt="FreeBSD 15.1 arm64" src="https://img.shields.io/badge/FreeBSD-15.1%20arm64-AB2B28?style=flat-square&labelColor=1f2328&logo=freebsd&logoColor=white">
  <img alt="Raspberry Pi 4 Model B, 5 Model B and Zero 2 W" src="https://img.shields.io/badge/Raspberry%20Pi-4%20B%20%C2%B7%205%20B%20%C2%B7%20Zero%202%20W-C51A4A?style=flat-square&labelColor=1f2328&logo=raspberrypi&logoColor=white">
  <img alt="Status: planning, no code" src="https://img.shields.io/badge/status-planning%2C%20no%20code-9A6700?style=flat-square&labelColor=1f2328">
  <img alt="Licence BSD-2-Clause" src="https://img.shields.io/badge/licence-BSD--2--Clause-6E7781?style=flat-square&labelColor=1f2328">
</p>

The Wi-Fi chip on the Raspberry Pi 4 Model B, Pi 5 Model B and Pi Zero 2 W has a Bluetooth radio in the same package. FreeBSD 15.1 cannot run it. This repository is where the missing parts are to be written.

There is no code here yet. What exists is the record of what FreeBSD lacks and the plan.

## What FreeBSD 15.1 has

The upper Bluetooth layers are in the base system and stay as they are: `ng_hci(4)`, `ng_l2cap(4)`, `ng_btsocket(4)` and the tools `hccontrol(8)`, `l2control(8)`, `hcsecd(8)`, `sdpd(8)`.

## What is missing

The radio talks to the SoC over a UART. Three pieces between that UART and `ng_hci(4)` do not exist in 15.1:

- **A transport for HCI over a UART (H4).** The only transports in the tree are for USB devices. `ng_h4` and `hcseriald` were removed from FreeBSD on 2021-09-30.
- **A loader for the radio's patch file.** The radio needs a patch sent with vendor HCI commands after power-up. The loaders in the base system are for USB devices.
- **Control of the radio's power line.** Nothing drives it, so the radio stays in reset.

Sources and line numbers: [docs/background.md](docs/background.md).

## Plan

One capability per step, each judged by what the board shows:

1. The radio leaves reset and answers one HCI command sent from a program.
2. The patch file is loaded and the radio reports its new version.
3. A loadable module for the GENERIC kernel frames the UART bytes into HCI packets for `ng_hci(4)`: `hccontrol` reads the radio's address.
4. Start at boot from `rc.conf(5)`, an inquiry finds a device, a link carries data.
5. The other two boards, then air-time sharing with the Wi-Fi radio.

Constraints, working assumptions and decisions: [docs/plan.md](docs/plan.md). What is known about air-time sharing with Wi-Fi: [docs/coexistence.md](docs/coexistence.md).

## Boards

| Board | Chip | Status |
| --- | --- | --- |
| Pi Zero 2 W Rev 1.0 | 43430 family | · radio in reset, device tree read; first target |
| Pi 4 Model B Rev 1.4 | CYW43455 | · not read yet |
| Pi 5 Model B | CYW43455 | · not read yet |

The Wi-Fi radio of the same chips is driven by `cywfm`, a separate module in a separate repository.

## Repository layout

A monorepo: `docs/` today; `driver/` (kernel module), `tools/` (userland programs and scripts) and `tests/` (host tests) arrive with the first code.

## Documentation

- [docs/background.md](docs/background.md): what FreeBSD 15.1 has and lacks, with file and line.
- [docs/plan.md](docs/plan.md): goal, constraints, assumptions to verify, decisions.
- [docs/coexistence.md](docs/coexistence.md): the Wi-Fi firmware's coexistence settings.
- [CHANGELOG.md](CHANGELOG.md)

## Licence

BSD-2-Clause, see [LICENSE](LICENSE). The radio's patch files are not in this repository; their licence is checked before any are added.
