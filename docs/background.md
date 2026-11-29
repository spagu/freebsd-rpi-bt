# Background: what FreeBSD 15.1 can do with the Bluetooth radio of these boards

The Wi-Fi chips of the Raspberry Pi 4 Model B, Pi 5 Model B and Pi Zero 2 W carry a Bluetooth radio in the same package and on the same antenna. This document records what stock FreeBSD 15.1 has for that radio and what it lacks. It was written on 2026-11-29 from the FreeBSD sources and from reads on the Zero 2 W. Nothing here ran against the radio: it was in reset the whole time.

## Sources and marks

| Mark | Meaning |
| --- | --- |
| **[F]** | FreeBSD 15.1-RELEASE-p7 kernel sources (`/usr/src/sys` on the Zero 2 W) and the manual pages installed on that board (mdoc source, `zcat /usr/share/man/...`); file and line given |
| **[L]** | Linux `drivers/net/wireless/broadcom/brcm80211/brcmfmac` (`master`, read from git.kernel.org on 2026-11-29): `btcoex.c`, `cfg80211.c`, `common.c` |
| **[O]** | OpenBSD `sys/dev/ic/bwfm.c` and `sys/dev/sdmmc/if_bwfm_sdio.c` (`master` of the source mirror, read on 2026-11-29) |
| **[R]** | read on a board, or from the Wi-Fi driver's repository (file or command named) |
| **[U]** | unverified: to be checked on the chip, with the probe given |

Facts only, no code taken over.

## 1. What FreeBSD 15.1 has and lacks

On all three boards the Bluetooth radio talks to the SoC over a UART, with the HCI protocol framed as in the Bluetooth specification's UART transport (H4): one indicator byte (command, ACL, SCO, event), then the packet. Before it is useful the radio also needs a patch file loaded through vendor HCI commands. FreeBSD lacks both pieces.

**No HCI transport over a UART.**

- The Bluetooth stack is netgraph: `ng_hci`, `ng_l2cap`, `ng_btsocket`, built from `netgraph/bluetooth/` (`sys/conf/files:4299-4320`) **[F]**.
- Its only transport drivers are USB ones. `netgraph/bluetooth/drivers/` holds `ubt` and `ubtbcmfw`, nothing else; `sys/modules/netgraph/bluetooth/Makefile` builds `bluetooth hci l2cap socket ubt ubtbcmfw` **[F]**. `ng_ubt` attaches to `uhub` only (`netgraph/bluetooth/drivers/ubt/ng_ubt.c:2053`, `MODULE_DEPEND ... usb` at 2058) and describes itself as "a driver for Bluetooth USB devices", the transport of "chapter H2" (`ng_ubt.4`, lines 39-42) **[F]**. `ubtbcmfw` attaches to `uhub` too (`ubtbcmfw.c:177`) **[F]**.
- There is no H4 (UART) node: no `ng_h4` in the sources, no `ng_h4(4)` manual page on the board (`man -w ng_h4`: "No manual entry"), no `hcseriald` **[F]**. Both were removed on purpose: `ng_h4` by `79a100e28e3c` ("bluetooth: complete removal of ng_h4", 2021-09-30, D31846: it "completely fails to compile", lack of interest) and `hcseriald` by `66d6299848c3` (2021-09-30, "Without ng_h4 gone, there's no need for hcseriald") **[F]** (`freebsd/freebsd-src`, commits read 2026-11-29).
- `ng_hci` takes on its `drv` hook a "Single HCI packet contained in single mbuf" (`ng_hci.4`, lines 253-257); it reads the indicator byte of each mbuf and dispatches on it (`netgraph/bluetooth/hci/ng_hci_main.c:727`) **[F]**.
- The one netgraph node that sits on a tty, `ng_tty`, passes "serial data ... with arbitrary inter-frame boundaries" and performs "No modification to the data" (`ng_tty.4`, lines 53-57 and 84-86; the receive paths `ngt_rint_bypass()` and `ngt_rint()`, `netgraph/ng_tty.c:405` and `453`) **[F]**. `ng_tty` connected to `ng_hci` therefore hands HCI pieces of any length to a node that expects whole packets: an H4 framer between them is the missing piece.
- The UART driver is a leaf: `uart` attaches to `simplebus` and `ofwbus` (`dev/uart/uart_bus_fdt.c:301-302`) and does not enumerate child nodes, so a `bluetooth` node below a UART in the device tree gets no driver **[F]**. No file under `arm/broadcom`, `dev/uart`, `dev/bhnd` or `netgraph` names the compatible string of that node, `brcm,bcm43438-bt` **[F]**.

**No loader for the patch file.** The firmware tools in the base system are all for USB devices: `bcmfw(8)` "load firmware for Broadcom BCM2033 Bluetooth USB devices" and identifies them by USB vendor and product ID (`bcmfw.8`, lines 33 and 48-52), `iwmbtfw(8)` and `rtlbtfw(8)` are for Intel and Realtek USB devices (`iwmbtfw.8:34`, `rtlbtfw.8:31`) **[F]**. None sends a patch over a UART. The patch files of these radios are not in this repository either (they are not in the Wi-Fi driver's repository either) **[R]**.

**The radio is held off.** On the Zero 2 W (stock `config.txt` with `dtoverlay=disable-bt`, `/boot/msdos/config.txt:4`) **[R]**:

- `ofwdump -p /soc/serial@7e201000/bluetooth`: `compatible` `brcm,bcm43438-bt`, `max-speed` 3000000, `shutdown-gpios` SoC GPIO 42, `status` `disabled`. The second node, `/soc/serial@7e215040/bluetooth` (the mini UART), is `disabled` as well, as is that UART.
- `serial@7e201000` (PL011) is `okay` and is `uart0`, the console (`dev.uart.0.%desc: PrimeCell UART (PL011)`).
- `gpioctl -f /dev/gpioc0 42`: 0, pin configured as output. The Bluetooth power line is low, so the radio is in reset.

On the Pi 4 the repo's `config.txt` carries `dtoverlay=disable-bt` too (the Wi-Fi driver's test notes) **[R]**. The Pi 4 and Pi 5 device trees were not read for this task **[U]**.

**Answer.** Stock FreeBSD 15.1 cannot run the Bluetooth half of these chips: no HCI transport over a UART, no way to load the radio's patch, no driver for its device tree node or its power line. The radio stays in reset. A Bluetooth user on these boards would need, in FreeBSD itself, an H4 framing node between `ng_tty` and `ng_hci` (or a UART transport driver), a patch loader speaking the vendor HCI commands over that transport, and control of the power line. Those three pieces are what this project sets out to write ([plan.md](plan.md)).
