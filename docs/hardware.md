# Hardware: the radio's UART, pins and power line on the three boards

Where the Bluetooth radio of the Raspberry Pi Zero 2 W, Pi 4 Model B and Pi 5 Model B sits (UART, pins, power line), what FreeBSD 15.1 GENERIC can reach of it, and what the serial console has to do with it. Read on 2026-12-03 from sources; later the same day a read-only pass on the Zero 2 W settled the items marked [R: Zero 2 W, 2026-12-03] below (section 8 lists them). Everything a board still has to confirm is marked [U] with the read-only command that settles it; the commands are collected in section 8.

## Sources and marks

| Mark | Meaning |
| --- | --- |
| **[F]** | FreeBSD 15.1-RELEASE-p7 sources (`sys/`, `stand/`; `file:line`) |
| **[D]** | device tree and ACPI sources, `file:line`. FreeBSD's own copy under `sys/contrib/device-tree/src` (mainline-derived, named `fbsd:`); the Pi 5 board's own device tree as the firmware hands it over, cited by node and property (named `board dtb:`); `worproject/edk2-platforms` `rpi5-dev` at `8e1779b5`, the pointer of the Pi 5 UEFI release v0.3 (named `uefi:`) |
| **[R]** | read from the Wi-Fi driver's repository (`rpi4-wifi`), file named: device tree dumps of the Pi 4 and Zero 2 W as booted under FreeBSD (`tests/fixtures/pi4-device-tree.txt`, `zero2w-device-tree.txt`), `docs/*.md`, `driver/*.c` |
| **[B]** | BCM2835 ARM Peripherals (Broadcom, 06 February 2012), section 2 "Auxiliaries: UART1 & SPI1, SPI2" (2.1.1 AUX registers, 2.2.1 implementation details, 2.2.2 register details); the BCM2711 ARM Peripherals manual, section 2.1, gives the same AUX register map |
| **[P]** | Raspberry Pi documentation, `raspberrypi/documentation` `master` at `dca9d9ce` (`documentation/asciidoc/computers/configuration/interfaces.adoc`, `config_txt/boot.adoc`) and the overlay `README` of `raspberrypi/linux` at the commit above |
| **[U]** | unverified: to be checked on the board, with the probe given |

The two dumps were taken with `dtoverlay=disable-bt` in `config.txt` (aliases and empty `uart0_pins` show it, section 4). Facts only, no code taken over.

## 1. Findings that shape the work

- **The Pi 5's Bluetooth UART is not on RP1.** It is `uarta`, a `brcm,bcm7271-uart` at `0x107d50c000` inside the BCM2712, pins GIO 24-27 and power line GIO 29 of the SoC's own GIO block, next to the Wi-Fi line `WL_ON` (GIO 28) in the same data word [D] (section 6).
- **GENERIC's two Broadcom UART drivers do no flow control.** Neither enables CTS/RTS nor drives RTS (section 2). The radio's UART has CTS/RTS wired on all three boards.
- **The PL011 baud divisor is written only if the driver knows its clock**, and for these nodes it does not (`rclk` 0, section 2). The speed stays what the firmware left.
- **On the Zero 2 W and Pi 4 the radio's UART is the console** with the project's current `config.txt` (`disable-bt`). The Pi 5's console is a different UART.
- **The radio's power line** is SoC GPIO 42 (Zero 2 W), line 0 of the firmware expander (Pi 4), GIO 29 (Pi 5, not reachable).

## 2. What FreeBSD GENERIC brings (all boards)

| Item | Fact |
| --- | --- |
| Drivers in GENERIC | `pl011` and `uart_mu` (`arm64/conf/std.broadcom:17-18`, included at `GENERIC:34`); `uart_ns8250` through `std.cavium:9` (`GENERIC:35`) **[F]** |
| Compatible strings | PL011 `arm,pl011` (`dev/uart/uart_dev_pl011.c:387`); mini UART `brcm,bcm2835-aux-uart` (`uart_dev_mu.c:298`); ns8250 only `ns16550`, `ns16550a` (`uart_dev_ns8250.c:527-528`). Nothing in `sys/` names `brcm,bcm7271-uart`, `brcm,brcmstb-gpio` or BCM2712 **[F]** |
| Leaf driver | `uart` attaches to `simplebus` and `ofwbus` and enumerates no children (`uart_bus_fdt.c:301-302`): the `bluetooth` child gets no driver **[F]** |
| Device names | `ttyu<N>` and `cuau<N>`, N the newbus unit (`uart_tty.c:431,438`). Which node gets unit 0 is not fixed by the source **[U2]** |
| Flow control | PL011: control register is `RXE|TXE|UARTEN` only, never CTSEn, RTSEn or the RTS bit (`uart_dev_pl011.c:239`); `getsig` and `setsig` return 0 (`:445`, `:613`). Mini UART: `CNTL` has RX and TX enable only (`uart_dev_mu.c:201`); `getsig`, `setsig` return 0 (`:337`, `:453`). With `CRTSCTS` set the tty holds output forever, since `SER_CTS` never appears (`uart_tty.c:213`). The RTS pad stays at the reset level of the control register **[F]**; its level and what the radio does with it **[U6]** |
| Baud, PL011 | Divisor written only when `rclk != 0` (`uart_dev_pl011.c:241-246`). `rclk` comes from `clock-frequency` of the node or `bus-frequency` of its parent (`uart_bus_fdt.c:64-77`); the dumped UART nodes carry neither [R: both fixtures], and `dev.uart.N.rclk` is read-only (`uart_core.c:757`). Only the console UART can get one, through `xo:` in `hw.uart.console` (`uart_subr.c:273-277`) **[F]**. So `rclk` is expected 0 and a speed change a no-op **[U1]**; on the Zero 2 W `sysctl dev.uart.0.rclk` reads 0 [R: Zero 2 W, 2026-12-03] |
| Baud, mini UART | Divisor from a fixed 250 MHz (`uart_dev_mu.c:161,193`); right only while the VPU clock is 250 MHz (section 4) **[F][P]**. The register gets `250000000 / (8 * speed)`, truncated (`:193`), while the manual's formula is `clock / (8 * (reg + 1))` **[B 2.2.1]**: 0.27% slow at 115200 to 921600, 2.3% at 1000000, 5.4% at 3000000. `rpibtfw` refuses a speed more than 2% off on the mini UART (`rpibtfw(8)`) |
| GPIO | `bcm2835_gpio` matches `brcm,bcm2835-gpio` and `brcm,bcm2711-gpio` (`bcm2835_gpio.c:168-171`); per pin `dev.gpio.0.pin.N.function` is writable (`:647`); pinctrl groups of nodes with `pinctrl-0` are applied at attach (`:841-842`); output set and clear use separate set and clear registers (`:150-151,525-527`) **[F]** |
| Expander | `raspberrypi,firmware-gpio`: 8 pins, input or output only (`raspberrypi_gpio.c:50,52`), names from `gpio-line-names` (`:365-380`), one mailbox message per pin. `pin_get` returns the inverse of the firmware state (`:296`), so a read-back is unreliable [R: `docs/hardware.md`, Finding 3]. `GPIOSETCONFIG` without `GPIO_PIN_PRESET_HIGH` drives the pin from a software copy that starts at 0, i.e. low (`:97-111`); `gpioctl(8)` has no preset flag (`usr.sbin/gpioctl/gpioctl.c:53-54`) **[F]** |
| gpioc units | One `gpioc` per `gpiobus` (`dev/gpio/gpioc.c:612`). On the Pi 4 the SoC controller is `gpioc0` and the expander `gpioc1` (`dev.gpio.1.%desc` "Raspberry Pi Firmware GPIO controller", parent `bcm2835_firmware0`) [R: Pi 4]; on the Zero 2 W the SoC controller is `gpioc0` [R: `docs/background.md` of this repo] |

## 3. Per board

### 3.1 Raspberry Pi Zero 2 W (BCM2710A1, radio on the 43430 family chip)

| Question | Answer |
| --- | --- |
| `bluetooth` node, mainline tree | Under PL011 (`uart0`): `brcm,bcm43438-bt`, `max-speed` 2000000, `shutdown-gpios` `<&gpio 42 GPIO_ACTIVE_HIGH>`, no `status` of its own, so okay (`fbsd: bcm283x-rpi-wifi-bt.dtsi:26-35`, `bcm2837-rpi-zero-2-w.dts:28-30`) **[D]**. The firmware's own tree differs (`max-speed` 3000000 and a second node under the mini UART, next row); its `status` values without `disable-bt` **[U15]** |
| as booted, `disable-bt` | Both nodes `disabled`; `max-speed` 3000000 and 460800; `shutdown-gpios` GPIO 42, flags 0 (active high); the mini UART node and the mini UART `disabled`; PL011 `okay` [R: `zero2w-device-tree.txt` nodes at `:872-884`, `:1100-1112`] |
| with `miniuart-bt` | Radio on the mini UART, at a lower baud rate, with the core clock fixed [P: `interfaces.adoc:322-345,448-460`]. Which nodes the overlay changes (the dump's second node under the mini UART, 460800, is the candidate) **[U16]** |
| UART, driver, name | PL011 `uart0` at `0x7e201000` (`arm,pl011`, `uart_pl011`); mini UART `uart1` at `0x7e215040` (`brcm,bcm2835-aux-uart`, `uart_mu`) [R: fixture]. Radio on PL011 by default, on the mini UART with `miniuart-bt`. `ttyu0`/`cuau0` if it is the first enabled UART node **[U2]** |
| Console | Mainline tree: `serial0` = PL011, `serial1` = mini UART, `stdout-path` `serial1` (`fbsd: bcm283x.dtsi:24-31`, `bcm2837-rpi-zero-2-w.dts:22-25`) **[D]**; the firmware's own aliases without `disable-bt` **[U15]**. With `disable-bt` the booted dump has `serial0` = `/soc/serial@7e201000` [R]. PL011 on GPIO 14/15 is the console today [R: `docs/background.md`, `install-card.md:87`] |
| Pins, PL011 route | `uart0` takes `uart0_gpio32` and `uart0_ctsrts_gpio30`: pins 32, 33 and 30, 31, alt3, pull none/up and up/none (`fbsd: bcm2837-rpi-zero-2-w.dts:124-127`, `bcm283x.dtsi:259-268`) **[D]**. By the group names 30, 31 are the CTS/RTS pair and 32, 33 the TX/RX pair; the order inside a pair is in the SoC peripheral manual, not read **[U7]**. With `disable-bt` `uart0_pins` is empty in the dump, so FreeBSD muxes none of 30-33 [R] |
| Pins, mini UART route | `uart1_gpio32` (32, 33) and `uart1_ctsrts_gpio30` (30, 31), alt5 (`fbsd: bcm283x.dtsi:286-293`) **[D]**; which pins the radio uses on this route and the signal order **[U7]** |
| 32 kHz clock | GPIO 43 `WIFI_CLK` (`fbsd: bcm2837-rpi-zero-2-w.dts:85`); the group `gpclk2_gpio43` sets alt0 (GPCLK2) and is applied by the `sdhci` node (`:112-115`, `bcm283x.dtsi:183-187`) **[D]**; one clock pin for the whole chip. Enabled by the GPU firmware: GPIO 43 sits at alt0 and toggles on read with `disable-bt` [R: `docs/boards.md:192`]; frequency **[U8]** |
| Power line | SoC GPIO 42 `BT_ON`, active high (`fbsd: bcm2837-rpi-zero-2-w.dts:29,84`) **[D]**; the firmware leaves it an output, low: radio in reset [R: `docs/background.md`: `gpioctl -f /dev/gpioc0 42` reads 0, output] |
| Reach from GENERIC | Yes: `bcm2835_gpio`, `/dev/gpioc0`, pin 42, `gpioctl -f /dev/gpioc0 -c 42 OUT` then `42 1` **[F][R]**. Initial level **[U5]** |
| With the Wi-Fi line | `WL_ON` is GPIO 41, the next pin of the same controller (`fbsd: bcm2837-rpi-zero-2-w.dts:83`; `cywfm_board.c:38`). `cywfm` takes it low at load, high for the chip's run, and leaves the chip off at release (`cywfm_wlon.c:14`); it touches no other pin of this controller except 34-39 [R: `docs/boards.md:192-194`]. The chip's regulators stay on while either line is high; `WL_ON` low with `BT_ON` high resets only the Wi-Fi section [R: `docs/pi5-wlon-design.md:38-39`, data sheet]. So the radio program holds GPIO 42 high while `cywfm` loads and unloads, and never writes 41. Different set/clear bits, no read-modify-write (`bcm2835_gpio.c:525-527`), so the two cannot corrupt each other **[F]** |

### 3.2 Raspberry Pi 4 Model B (BCM2711, CYW43455)

| Question | Answer |
| --- | --- |
| `bluetooth` node, mainline tree | `brcm,bcm43438-bt` under PL011, `max-speed` 2000000, `shutdown-gpios` `<&expgpio 0 GPIO_ACTIVE_HIGH>` (`fbsd: bcm283x-rpi-wifi-bt.dtsi:26-35`, `bcm2711-rpi-4-b.dts:51-53`) **[D]**. The firmware's own tree has `max-speed` 3000000 and a `minibt` node under the mini UART, 460800 (next row); its `status` values without `disable-bt` **[U15]** |
| as booted, `disable-bt` | Both `disabled`; `max-speed` 3000000 (PL011) and 460800 (mini); `shutdown-gpios` `<phandle 0x0a, 0, 0>`, phandle 0x0a = `/soc/firmware/gpio` (line 0, flags 0, active high); PL011 `okay` with `uart-has-rtscts` [R: `pi4-device-tree.txt:1557-1566, 1821-1832, 2597-2612`] |
| with `miniuart-bt` | As on the Zero 2 W [P] **[U16]** |
| UART, driver, name | PL011 at `0x7e201000`, mini UART at `0x7e215040`, drivers as in 3.1 [R: fixture]. Radio on PL011 by default **[U2]**. With `disable-bt` the PL011 is the only UART that attaches: `uart0`, `/dev/ttyu0` and `/dev/cuau0`, `dev.uart.0.rclk` 0 [R: Pi 4, `sysctl dev.uart`, `ls /dev/cuau*`] |
| Console | Mainline tree: `serial0` = PL011, `serial1` = mini UART, `stdout-path` `serial1` (`fbsd: bcm283x.dtsi:24-31`, `bcm2711-rpi-4-b.dts:14-17`) **[D]**; the firmware's own aliases without `disable-bt` **[U15]**. The booted dump has `serial0` = `/soc/serial@7e201000`, so PL011 on GPIO 14/15 is the console [R: `pi4-device-tree.txt:61-68`]. `kern.console` is `ttyu0,ttyv0`, pins 14 and 15 are `alt0` [R: Pi 4]. The board has an Ethernet port, but the test board has no cable: its only network is Wi-Fi, and the serial console is the only other way in [R: Pi 4] |
| Pins, PL011 route | `uart0` takes `uart0_ctsrts_gpio30` (30, 31, alt3, pull up/none) and `uart0_gpio32` (32, 33, alt3, pull none/up), with `uart-has-rtscts` (`fbsd: bcm2711-rpi-4-b.dts:248-253`, `bcm283x.dtsi:259-268`) **[D]**; both groups are in the dump [R: `pi4-device-tree.txt:577-596`]. Whether the firmware's tree applies both without `disable-bt`, and who muxes 30 and 31 **[U4]**; pair order **[U7]**. With `disable-bt` pins 30 to 33 are inputs [R: Pi 4, `dev.gpio.0.pin.N.function`] |
| Pins, mini UART route | `uart1_gpio32` (32, 33) and `uart1_ctsrts_gpio30` (30, 31), alt5 (`fbsd: bcm283x.dtsi:286-293`) **[D]**; signal order **[U7]** |
| 32 kHz clock | No GPIO line named for it, no clock in the tree; the Wi-Fi driver's notes say no source for it appears in either tree [R: `docs/findings.md`, "Power line and pin routing"]. Who provides it and who enables it **[U9]** |
| Power line | Line 0 `BT_ON` of the firmware expander `/soc/firmware/gpio`, active high (`fbsd: bcm2711-rpi-4-b.dts:52,64`) **[D]**. After boot it is an input and reads 1 (inverted read: the firmware reports 0), radio in reset [R: Pi 4, `gpioctl -f /dev/gpioc1 -l`] |
| Reach from GENERIC | Yes, through `raspberrypi_gpio`: `/dev/gpioc1`, pin 0 (the expander is `gpioc1`) [R: `docs/hardware.md`, `findings.md`]. The expander node must be `okay` (`raspberrypi_gpio.c:343-346`): it is [R: dump `:2613`]. Attach order against the mailbox is a known quirk [R: `docs/findings.md`, item 6]. Read-back is inverted (section 2), and pin 0 must be configured with a high preset or it goes low. Measured: `rpibtpower -f /dev/gpioc1 -p 0 -H -I` `on`, `off`, `cycle`, `status` work; with pin 31 held low, the radio pulls pin 30 low when powered and lets it go high when off, 5 of 5 cycles; without pin 31 held low pin 30 stays high [R: Pi 4]. **Off means output low.** Turning pin 0 back into an input (`gpioctl -f /dev/gpioc1 -c 0 IN`) after it was driven powers the radio: pin 30 went low again; `rpibtpower off` put it back in reset [R: Pi 4]. Why the line rises as an input is not known **[U]**. So `rpibtpower` never makes the power line an input: `off` and the low phase of `cycle` leave it an output driven low, and `status` warns and exits 1 when it finds the pin an input (direction read with `GPIOGETCONFIG`). `rc.d/rpibt` drives the line off after every failed start, also when the speed check fails before the power stage. Built and tested on the host only, not run on a board |
| With the Wi-Fi line | `WL_ON` is line 1 of the same expander, `gpioc1` pin 1, found by its name (`cywfm_wlon.c:31-48`); `cywfm` takes it, drives it, leaves the chip off at release (`cywfm_wlon.c:14`) [R]. Same chip rule as 3.1: hold line 0 high across `cywfm` loads. The two pins are separate mailbox messages under one lock (`raspberrypi_gpio.c:233-267`), so they serialise and cannot collide unless a program configures the other pin **[F]**. The expander also carries `SD_PWR_ON` and `VDD_SD_IO_SEL` (lines 6, 4): not to be touched [R: `docs/hardware.md`, Finding 5] |

### 3.3 Raspberry Pi 5 Model B (BCM2712, CYW43455, RP1 south bridge)

| Question | Answer |
| --- | --- |
| `bluetooth` node, shipped | `bluetooth` under `uarta`: `/soc@107c000000/serial@7d50c000/bluetooth`, `compatible` `brcm,bcm43438-bt`, `max-speed` 3000000, `shutdown-gpios` `<&gio 29 0>` (phandle of `/soc/gpio@7d508500`, line 29, active high), a 6-byte `local-bd-address`, no `status` (okay) (`board dtb`) **[D]** |
| `disable-bt` | There is no mini UART on this SoC [P: `interfaces.adoc:228-229`], so no `miniuart-bt` to use **[P]**. What `disable-bt` changes on the Pi 5 **[U16]** |
| UART, driver, name | `uarta`: `brcm,bcm7271-uart`, registers `0x107d50c000` (0x20), `reg-shift` 2, `reg-io-width` 4, `clock-frequency` 96000000, `uart-has-rtscts`, `auto-flow-control`, `skip-init`, GIC SPI 276 (cell 0x114), `status` okay, `pinctrl-0` = `uarta_24_pins` and `bt_shutdown_pins` (`board dtb`) **[D]**. An SoC block, not RP1 (RP1 is at `0x1f00000000` [R: `docs/pi5-wlon-design.md:86`]). **No FreeBSD driver** binds it (section 2); no device node, no `ttyu*` **[F]**. [rpi5bt(4)](../man/rpi5bt.4) attaches uart(4) to it with `hw.rpi5bt.uart=2` (compiled, not run; [pi5.md](pi5.md) section 4) |
| Console | `uart10` (`arm,pl011`, `0x107d001000`, okay) on the 3-pin debug header; `/chosen` `stdout-path` `serial10:115200n8`, alias `serial10` = `/soc/serial@7d001000` (`board dtb`) **[D]**. Under UEFI the SPCR names the same PL011, the loader turns it into `hw.uart.console` (`uefi: AcpiTables/Spcr.aslc:25-33`; `stand/efi/loader/main.c:864-936`) and the kernel console is `uart0` ([pi5.md](pi5.md) section 6) **[D][F]**. Not the radio's UART, not the 40-pin header; `enable_uart=1` would reroute the log to GPIO 14/15 only when no cable is on the debug header [P: `interfaces.adoc:249-252`] |
| Pins | GIO 24 `BT_RTS` (SoC RTS output), 25 `BT_CTS`, 26 `BT_TXD`, 27 `BT_RXD` (`gpio-line-names` of `/soc/gpio@7d508500`); group `uarta_24_pins`, function `uart0`, pull none (RTS), up (CTS), none (TXD), up (RXD) (`board dtb`) **[D]**. UEFI sets the function of AON 5 and GIO 28, 30-35 only (`uefi: Peripherals.c:67-94`): state of 24-27 **[U10]** |
| 32 kHz clock | Not in the device tree; the Wi-Fi notes see a free-running clock as an assumption [R: `docs/pi5-wlon-design.md:45`] **[U9]** |
| Power line | GIO bank 0 pin 29 `BT_ON`, active high; group `bt_shutdown_pins` (pin `gpio29`, function `gpio`). Controller `gio` = `/soc/gpio@7d508500`, `brcm,brcmstb-gpio`, `brcm,gpio-bank-widths` 32 and 4 (`board dtb`) **[D]**; data word at `0x107d508504`, direction at `+8` is the layout the Wi-Fi project and `rpi5bt` assume, not a published one ([pi5.md](pi5.md) section 3, **[U]** U14 there); bit 29 shares the words with `WL_ON` bit 28 |
| Reach from GENERIC | **Not reachable from GENERIC alone.** No GPIO driver for the block (section 2); no `dev.gpio`, no `/dev/gpioc*` under UEFI ([pi5.md](pi5.md) section 6). This project's module [rpi5bt(4)](../man/rpi5bt.4) offers pin 29 as a gpio(4) controller and the UART as `/dev/cuau1` (compiled, not run; [pi5.md](pi5.md) section 4). The Wi-Fi module reaches bit 28 with its own mapping of the bank (`cywfm_board.c:49-53`, option `hw.cywfm.pi5_wl_on`, compiled, not run) [R] |
| With the Wi-Fi line | Same bank, same 32-bit words. `cywfm` writes by read-modify-write of the data word (`cywfm_gio.c:212-215`), logs bit 29 and requires it unchanged in every word it reads [R: `docs/pi5-wlon-design.md:193-197`]. Any second writer of bit 29 must go through the same code or lock, or one of the two stores is lost. UEFI v0.3 drives 28 high once and never touches 29 (`Peripherals.c:90-91`): `BT_ON` is expected low, radio in reset **[U10]**. The chip rule of 3.1 holds: with `BT_ON` high a `WL_ON` low resets only the Wi-Fi section [R: `docs/pi5-wlon-design.md:213`] |

## 4. `config.txt` and overlays (Pi 4 and Zero 2 W; Pi 5 where stated)

| Setting | Effect |
| --- | --- |
| none (stock) | PL011 `uart0` is the radio (pins 30-33 alt3), the mini UART is primary on GPIO 14/15. The firmware leaves the mini UART off unless the core clock is fixed: default `enable_uart` is 0 when the mini UART is primary [P: `interfaces.adoc:239-366`] |
| `dtoverlay=disable-bt` | In the dumps taken with it: both `bluetooth` nodes and the mini UART `disabled`, PL011 `okay` and `serial0`, `uart0_pins` empty [R]. Restores PL011 on GPIO 14/15; nothing muxes the radio's pins. Pi 5: **[U16]** |
| `dtoverlay=miniuart-bt` | Radio on the mini UART at a lower baud rate, for low-bandwidth peripherals; a fixed core clock is needed, `core_freq=250` or `force_turbo=1`, else the mini UART is disabled [P: `interfaces.adoc:322-345,448-460`]. The node changes it makes **[U16]** |
| `enable_uart=1` | Mini UART primary: enable it and fix the core clock at 250 MHz (or turbo if forced) [P]. Console on GPIO 14/15 with `console=serial0` in `cmdline.txt`, a kernel command-line setting FreeBSD does not use [P: `config_txt/boot.adoc:96-98`]. Pi 5: reroute kernel log to GPIO 14/15 when no cable is on the debug header |
| `core_freq=250` | Fixes the VPU clock: the mini UART's baud clock, and what `uart_mu`'s 250 MHz constant assumes [P][F]. Side effect on video, not studied |
| Swapping the UARTs | `disable-bt` or `miniuart-bt` make PL011 primary; the stock state makes the mini UART primary [P: `interfaces.adoc:239-366`] |

Without `disable-bt` the tree is the `bluetooth` row of 3.1 and 3.2 (status **[U15]**): `bluetooth` `okay` below PL011, FreeBSD attaches `uart` on the PL011 node, ignores the child, and `bcm2835_gpio` applies the pinctrl of `uart0` (`bcm2835_gpio.c:841-842`) **[D][F]**.

## 5. The serial console

**How FreeBSD picks it** (kernel, arm64): `hw.uart.console` in the environment first, then the ACPI SPCR, then the device tree (`dev/uart/uart_cpu_arm64.c:122-132`). The device tree route takes `hw.fdt.console`, else the first of `stdout-path`, `linux,stdout-path`, `stdout`, `stdin-path`, `stdin` in `/chosen` (a `:settings` suffix is cut), else the alias `serial0` (`uart_bus_fdt.c:177-214`) **[F]**. Neither dump has any of those properties in `/chosen` [R: both fixtures], so `serial0` decides **[U3]**. The loader's `console=` is the loader's own console, set separately (`stand/efi/loader/bootinfo.c:79-86`); on the Pi 5 the loader derives `hw.uart.console` from the SPCR **[F]**.

| Board | Console today | Smallest reversible change that frees the radio's UART | Way back |
| --- | --- | --- | --- |
| Zero 2 W, Pi 4 | PL011 on GPIO 14/15: the radio's UART | **A (console stays):** in `config.txt` replace `dtoverlay=disable-bt` with `dtoverlay=miniuart-bt` and add `core_freq=250`. Radio on the mini UART (30-33 alt5), console untouched. Cost: speed limited to what the mini UART allows (the node says 460800), no flow control in the driver | restore the line, remove `core_freq` |
| Zero 2 W, Pi 4 | as above | **B (console moves):** delete `dtoverlay=disable-bt`, add `enable_uart=1`. Radio on PL011, console on the mini UART (`serial0`, GPIO 14/15); `uart_mu` baud is right only at a 250 MHz core clock **[F][P]**. Gives the 3000000 of the node | re-add the overlay, remove `enable_uart` |
| Pi 4 only | Ethernet exists | **C:** B, or no serial console and `ssh` over `genet0` | as B |
| Pi 5 | PL011 `uart10` on the debug header | None: the radio's UART is not the console | none |

**Route A and `uart_mu`.** What the source and the manual say about the mini UART once it is not the console; the stop of [testing.md](testing.md) section 2b has not been traced to any of it **[U17]**.

- `uart_mu` never touches `AUX_ENABLES` (`0x7e215004`): its node and class cover `0x7e215040` on (`uart_dev_mu.c:291`), and nothing in the file names the AUX block **[F]**. Nothing in GENERIC drives the `brcm,bcm2835-aux` node that the uart node lists under `clocks` (no such file in `conf/files.arm64:571-589`) **[F]** [R: dump, `aux@7e215000`]. With the enable bit clear the mini UART's registers do not answer at all, reads and writes alike **[B 2.1.1]**; so the enable bit is the firmware's, and whether it sets it on route A **[U17]**.
- At attach `uart_mu` clears the FIFOs and enables the receive and transmit interrupts (`uart_dev_mu.c:313-316`), and writes neither the control register (receiver on or off) nor the baud register; only `uart_mu_param` does, for the console at boot and for any unit at open (`:175,197,201`; `tty.c:323` calls it on the first open) **[F]**.
- The close does not undo the open. `uart_tty_close` calls the flow control ioctls only for a port with hardware flow control and `setsig` to drop DTR and RTS (`uart_tty.c:177-195`); `uart_mu`'s `setsig` returns without touching the hardware (`uart_dev_mu.c:452-457`) and nothing calls `param` on close. The receiver and its interrupt stay on; with the tty closed each received byte is dropped in the interrupt filter (`uart_core.c:359-362`) **[F]**. A radio powered off after the first open, holding RX low, would cost one interrupt per character time at the last speed set **[U17]**. `rpibtaux`'s `hw.rpibtaux.quiet` sysctl turns the receiver off again while the tty is closed, under the tty lock and the unit's hardware lock in the order `uart_tty_param` takes them (`uart_tty.c:286`), and `rc.d/rpibt` uses it before power-off with `rpibt_rx_quiet` (compiled and host-tested only; [testing.md](testing.md) section 2e, B7-B9).
- Once enabled, the mini UART receives a 0x00 character for every frame time its RX line is low: no stop-bit check, no break detection **[B 2.1.1, 2.2.1]**. Its baud register is 0 after reset, 31.25 Mbaud at 250 MHz, "only 2.5 µseconds suffice to fill the receive FIFO" **[B 2.1.1]**. The radio's TX drives that line, and the radio is in reset at boot (section 3.1); its TX level in reset **[U17]**.
- The interrupt path has no bound: `uart_intr` loops while `ipend` is non-zero (`uart_core.c:433`), and `bcm2835_intc_intr` loops while any source is pending (`bcm2835_intr.c:218-229`); a source whose filter returns "stray" is masked with a message (`:222-226`), one that keeps returning "handled" is not **[F]**. Interrupts are enabled after the last device attaches (`arm64/arm64/autoconf.c:82`, `configure_final`), which on the stock boot is the point after `armv8crypto0` **[F][R: testing.md 2b]**.
- Put together: an enabled mini UART with a low RX line and a zero baud register would keep CPU 0 in the interrupt handler from the moment interrupts start, with no message. That matches section 2b, and it is still a hypothesis **[U17]**. Setting the enable bit would not prevent it; keeping the receiver off until the tty is opened would. The `rpibtaux` module does that at boot (`rpibtaux(4)`, compiled-only, not run), and `patches/uart_dev_mu.diff` proposes the same in the driver.

**Risk.** On a board whose only way in is the serial console, B (and any change of `serial0`) can leave it silent: the mini UART is off if the clock is not fixed, wrong in baud if the core clock is not 250 MHz, and U-Boot's own console follows the same alias **[U11]**. The Zero 2 W has no Ethernet and no network until Wi-Fi works [R: `install-card.md:85-87`], so a silent console means editing `config.txt` on the SD card from another computer. Change one line at a time, keep a copy of `config.txt`, and try A before B. A USB serial adapter gives a login on `ttyU*` once `ucom` is loaded, but GENERIC cannot use it as the kernel console (`ucom` is a module) [R: `docs/pi5-hang-diagnostics.md`, section 1]; whether the Zero 2 W's USB port can host one **[U12]**.

## 6. Pi 5: what is missing

The Pi 5 is tested through UEFI with ACPI and no device tree [R: `docs/boards.md`]. The firmware's tables describe, for the SoC peripherals: `URT0` (PL011, `ARMH0011`), the SD controllers `SDC0` and `SDC1` with its `WLAN` child, three PCIe roots, and `RP1B` whose include holds only the two xHCI controllers (`uefi: Dsdt.asl:90-109,185-206,248,374,437`, `Rp1.asi:32,47`). No `uarta`, no GIO device, no RP1 UART or GPIO. The firmware's own table says RP1 GPIO is not working and the only UART is the debug PL011 (`worproject/rpi5-uefi` README, "Supported peripherals in UEFI"). The board's own DSDT (1185 lines) has a single GPIO `OperationRegion`, for `SDC0` [R: `docs/pi5-wlon-design.md:84`], so the board's tables, not the tree above, are the authority **[U13]**.

| Needed for the radio | State |
| --- | --- |
| A tty on `uarta` | Missing. No ACPI device, no FreeBSD binding. Registers `0x107d50c000`, 16550-style with `reg-shift` 2 and 4-byte access, 96 MHz, auto flow control bit, IRQ GIC SPI 276 [D]. A loadable module could add a child on `nexus` with that range and attach the ns8250 class, as `cywfm` does for the GIO range (`cywfm_gio.c:170-179`) [R]; or a program could map it through `/dev/mem` **[U14]** |
| Pin function GIO 24-27 | Not set by UEFI; state unknown and no FreeBSD driver to read or set it (pinctrl `brcm,bcm2712-pinctrl` at `0x107d504100`, `board dtb`) **[U10]** |
| Power line GIO 29 | Same GIO bank as the Wi-Fi line; reachable only through a mapped bank and the lock of 3.3 |
| Clock | Not described **[U9]** |

Nothing in GENERIC reaches any of the four. With a device tree boot (the Raspberry Pi firmware instead of UEFI) FreeBSD would still lack a driver for `brcm,bcm7271-uart`, `brcm,brcmstb-gpio` and the BCM2712 pinctrl.

## 7. Inputs for the code

| Value | Zero 2 W | Pi 4 B | Pi 5 B |
| --- | --- | --- | --- |
| Radio UART, stock | PL011 `0x7e201000` | PL011 `0x7e201000` | `uarta` `0x107d50c000`, no driver |
| tty device | `/dev/cuau<N>` of that node **[U2]**; route A: the `0x7e215040` node | same | none |
| Initial speed | **[U]** chip default, not read in this task | **[U]** | **[U]** |
| Maximum speed | 3000000 in the node; PL011 divisor needs `rclk` **[U1]**; route A 460800 (node) | same | 3000000 in the node; 96 MHz clock |
| CTS/RTS wired | Yes, GPIO 30/31 **[D]**; FreeBSD drivers do no flow control: no `CRTSCTS`, RTS level **[U6]** | Yes, GPIO 30/31, `uart-has-rtscts` **[R]**; muxing **[U4]** | Yes, GIO 25/24, `uart-has-rtscts`, `auto-flow-control` **[D]**; pin function **[U10]** |
| Power line | `gpioc0`, pin 42, active high | `gpioc1`, pin 0, active high; preset high; read-back inverted; off = output low, never input [R] | not reachable (GIO 29) |
| 32 kHz | GPIO 43 alt0, firmware enables; frequency **[U8]** | **[U9]** | **[U9]** |
| Wi-Fi line | GPIO 41, `gpioc0`; keep 42 high across `cywfm` loads | `gpioc1` pin 1; keep pin 0 high | GIO 28, same words; shared lock |
| Console | PL011 today: route A keeps it, route B moves it to the mini UART; no other way in | same; Ethernet exists | unaffected |

## 8. Unverified items and their probes

All read-only, run as root on the board.

| # | Item | Probe |
| --- | --- | --- |
| U1 | `rclk` of the radio's PL011 (0 expected). Zero 2 W and Pi 4: 0 [R: `sysctl dev.uart.0.rclk`] | `sysctl dev.uart` (`rclk`, `%desc`, `%location` per unit); `ofwdump -p /soc/serial@7e201000` (any `clock-frequency`) |
| U2 | Unit and name of the radio's UART. Zero 2 W: the PL011 is the only UART, `/dev/ttyu0` and `/dev/cuau0` [R: `ls /dev/ttyu* /dev/cuau*`]; Pi 4 with `disable-bt` the same [R] | `devinfo -rv \| grep -B1 -A4 uart`; `ls /dev/ttyu* /dev/cuau*` |
| U3 | Console selection. Zero 2 W: `kern.console` is `ttyu0,ttyv0` [R: `sysctl kern.console`]; Pi 4: `ttyu0,ttyv0`, `/aliases` `serial0` = `/soc/serial@7e201000`, `serial1` = `/soc/serial@7e215040`, no `stdout-path` in `/chosen`, loader `console="efi"` [R]; the selection path itself (`serial0`) not read | `sysctl kern.console`; `kenv \| grep -E 'hw.uart\|hw.fdt\|console'`; `ofwdump -p /chosen`; `ofwdump -p /aliases` |
| U4 | Function of GPIO 30-33 (and 43 on the Zero 2 W) with the current `config.txt`. Zero 2 W with `dtoverlay=disable-bt`: pins 30-33 are inputs, pin 43 is alt0 [R: `sysctl dev.gpio.0.pin.N.function`]; Pi 4 with `disable-bt`: 30-33 inputs, 14/15 alt0 [R] | `sysctl dev.gpio.0.pin.30.function dev.gpio.0.pin.31.function dev.gpio.0.pin.32.function dev.gpio.0.pin.33.function dev.gpio.0.pin.43.function`; `cat /boot/msdos/config.txt` |
| U5 | Pin names and the initial level of the power line; the Pi 4 SoC controller unit. Zero 2 W: one controller `/dev/gpioc0`, pin 42 reads 0, radio in reset [R: `ls /dev/gpioc*`, `gpioctl -f /dev/gpioc0 42`]; Pi 4: `gpioc0` SoC, `gpioc1` expander, lines `BT_ON` (input, reads 1), `WL_ON` (output), radio in reset [R] | Zero 2 W: `gpioctl -f /dev/gpioc0 -l`, `gpioctl -f /dev/gpioc0 42`; Pi 4: `gpioctl -f /dev/gpioc1 -l`, `gpioctl -f /dev/gpioc1 0` (inverted read, section 2); `ls /dev/gpioc*` |
| U6 | RTS level at the SoC with the PL011 open, and whether the radio needs it | `gpioctl -f /dev/gpioc0 31` while a program holds the port (reads the pad level); then the first HCI reset answered or not |
| U7 | Mini UART route: pins go to alt5, `uart_mu` attaches, signal order | after route A: `sysctl dev.gpio.0.pin.32.function`; `sysctl dev.uart`; the radio's reply to an HCI reset at 115200 |
| U8 | The 32 kHz clock runs and at what frequency (Zero 2 W) | `sysctl dev.gpio.0.pin.43.function` (expect alt0); an external frequency count; hardware, not readable from FreeBSD |
| U9 | Source of the 32 kHz clock on the Pi 4 and Pi 5 | none from software; board schematic |
| U10 | Pi 5: level of `BT_ON`, function of GIO 24-27 | `hw.rpi5bt.gio=1` (check mode) logs the data and direction words of GIO bank 0 and the pin controller's words, writes nothing ([pi5.md](pi5.md) section 4); reading the pin function out of those words needs U12 there |
| U11 | Whether U-Boot's console follows `serial0` and survives route B | one boot of route B with a second way in at hand |
| U12 | Zero 2 W USB port as host for a serial adapter | `usbconfig list` with an adapter attached; `dmesg \| grep -i usb` |
| U13 | Pi 5 tables on the board | `acpidump -dt \| grep -i -E 'uart\|107d50\|ARMH\|BRCM\|PNP0501\|Gpio'`; `devinfo -rv \| grep -i -B1 -A3 uart`; `devinfo -u \| grep 107d5` |
| U14 | `/dev/mem` usable for a mapping of `uarta` | `ls -l /dev/mem`; `sysctl kern.securelevel` |
| U15 | The firmware's own `bluetooth`/`minibt` `status` values, aliases and `uart0` pin groups without `dtoverlay=disable-bt` (Zero 2 W, Pi 4) | `dtc -I dtb -O dts` of the board's `bcm2710-rpi-zero-2-w.dtb` or `bcm2711-rpi-4-b.dtb` from the card's boot partition (a file read, no boot needed) |
| U16 | Which nodes the overlays `miniuart-bt` and `disable-bt` change, and what `disable-bt` does on the Pi 5 | `dtc -I dtb -O dts` of the overlay files in `overlays/` on the card's boot partition |
| U17 | Route A on the Zero 2 W: is the mini UART enabled, receiving and at baud register 0 when `uart_mu` attaches, and is that what stops the boot | the loader steps of [testing.md](testing.md) section 2e: `hint.uart.1.disabled=1`, then `rpibtaux` in mode 0 and 1; its log line gives `AUX_ENABLES`, `AUX_IRQ`, the control, status and baud registers |
