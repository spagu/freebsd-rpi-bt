# Pi 5: a tty for the radio's UART and BT_ON from rpigio

On the Raspberry Pi 5 the Bluetooth radio sits on `uarta`, a `brcm,bcm7271-uart` inside the BCM2712, and its power line `BT_ON` is line 29 of the GIO block (`brcm,brcmstb-gpio`), both as the board's own DTB file describes them. FreeBSD 15.1 GENERIC has no driver for either, and this project's Pi 5 boots through UEFI with ACPI tables that describe neither (section 6; [hardware.md](hardware.md), section 6). Sections 1 and 2 give the facts a UART module needs, section 3 where BT_ON comes from (the `rpigio` module of spagu/freebsd-rpi-soc, not this repository), section 3 also covers the pin function of the radio's UART pins, section 4 the module this repository wrote for the UART and those pins (`driver/rpi5bt`, `rpi5bt.ko`, [rpi5bt(4)](../man/rpi5bt.4)), section 5 what is left, section 6 what the board's tables and files say.

**State.** The radio answers on the Pi 5 and carries data at 115200 and at 3000000. Two things were missing: the boot firmware leaves the radio's UART pins 24 to 27 as plain GPIO, and the radio answers only when RTS is inactive while it powers up and active afterwards. With `hw.rpi5bt.pins=2` the module sets the UART function on those four pins and puts the old value back at unload (section 3); with `rpibt_rts_tty=YES` the rc script holds RTS through the tty's own modem lines during power-up (section 4). Measured: `service rpibt` start and stop with `read_bd_addr` 10 of 10 at each speed, `tools/stack-test.sh -I` 8 of 8 at each speed, `tools/le-test.sh` 17 of 17 in 3 of 3 runs, and, with a Pi 3 B as peer, pairing with `hcsecd` and a PIN, reconnects on the stored key, inquiry in both directions, SDP, and `tools/link-test.sh` 8 of 8 checks at each speed with no lost reply (section 6). The tty runs without hardware flow control; with `hw.rpi5bt.afe=1` the radio starts and carries the same flood traffic, but a peer fast enough to load the 3000000 line was not available, so whether the bit changes anything is not shown (section 4, "Flow control"). The stack starts at boot through `rpibt_kenv` and `rpibt_modules` with no `loader.conf` lines, and `hw.rpi5bt.pull=1` works (sections 3 and 4). After a session with `hw.rpi5bt.afe=1` the board hung once at stop and unload; later attempts did not hang (section 4, "Flow control"). Not run on this board: RFCOMM. Statements marked **[C]** describe code that has not been run.

## Sources and marks

| Mark | Meaning |
| --- | --- |
| **[F]** | FreeBSD 15.1-RELEASE-p7 sources, read-only checkout at `bb03631` (`sys/`, `stand/`, `sys/contrib/device-tree/include` for the binding constants); `file:line` |
| **[B]** | read on the Pi 5 itself, read-only: the command and the table or node are named (`acpidump`, `devinfo`, `kenv`, `vmstat`, `sysctl`, the DTB file and `config.txt` of the FAT partition, parsed as files) |
| **[P]** | Raspberry Pi and UEFI firmware sources and documentation: `worproject/rpi5-uefi` README; Raspberry Pi `config.txt` documentation (`config_txt.html#gpio-control`); the revision-code table of the Raspberry Pi documentation; `uefi:` as in [hardware.md](hardware.md) |
| **[R]** | the Wi-Fi driver's repository (`rpi4-wifi`, file named): `driver/cywfm_gio.c`, `driver/cywfm_wlonrule.c`, `docs/boards.md` |
| **[C]** | this repository's code, file named. Host-tested where a test is named; otherwise checked against the 15.1 headers with a host compiler, never built for the board, never run |
| **[U]** | unverified; the probe that settles it is given |

Facts only. Nothing here recommends a vendor or product.

## 1. Can uart(4)'s ns8250 code drive `bcm7271-uart`

**Probably; nothing public says the block is a 16550, so the probe decides.**

- What the DTB says **[B]**: `/soc/serial@7d50c000`, `compatible` `brcm,bcm7271-uart` only, `reg` `0x7d50c000` size `0x20`, `reg-names "uart"`, `reg-shift` 2, `reg-io-width` 4, `clock-frequency` 96 000 000, `skip-init`, `uart-has-rtscts`, `auto-flow-control`. No DMA region, no clock other than the fixed frequency, no `dmas` property.
- A window of 0x20 bytes at a stride of 4 holds 8 registers, the number a 16550 has (`com_data` 0 to `com_scr` 7, `dev/ic/ns16550.h:36-149`) **[F]**. That the eight are the 16550 set in the 16550 order is not in any public document for this SoC; the probe of `uart_ns8250_class` (IIR bits 4 and 5 zero, MCR bits 7 and 5 zero, `uart_dev_ns8250.c:340-358`, then the loopback FIFO measurement, `:873-1005`) is the test, and the block passed it (section 6, "Loading the module") **[B]**.
- FreeBSD takes shift and width as arguments of `uart_bus_probe(dev, regshft, regiowidth, rclk, rid, chan, quirks)` (`uart_core.c:495-545`, `uart_bus.h:147`) and `uart_getreg` has a 4-byte case (`uart.h:56-70`) **[F]**. `uart_ns8250_class` (`uart_dev_ns8250.c:480-489`) is a plain 16550 class; it is a weak symbol (`uart.h:118`), so `uart_bus_probe` returns `ENXIO` if a kernel lacks it (`uart_core.c:507-508`) **[F]**.
- Clock and divisor: `ns8250_divisor` rounds `rclk / (16 * baud)` and refuses an error beyond `UART_DEV_TOLERANCE_PCT`, 3.0 % (`uart_dev_ns8250.c:73,165-185`) **[F]**. At 96 MHz: 115200 gives divisor 52 (115385, +0.16 %), 1500000 gives 4, 3000000 gives 2 (both exact), 921600 and 4000000 are refused; `rpi5btDivisor` repeats the rule and `tests/test_rpi5btrule.c` checks these numbers **[C]**. `rclk` must be passed in; the class default is `DEFAULT_RCLK` **[F]**. The block does run at 96 MHz when the OS starts: in loopback 1000 characters at divisor 52 took 86.7 ms (115364 baud) and 20000 at divisor 2 took 66.7 ms (2997673 baud) **[B]**.
- FIFO: `ns8250_bus_probe` measures the receive depth in loopback and sets `sc_rxfifosz`; `sc_txfifosz` is forced to 16 (`uart_dev_ns8250.c:873-1005`) **[F]**.
- A receive-timeout interrupt with no data: `ns8250_clrint` reads RBR when IIR says receive timeout and LSR shows no data (`uart_dev_ns8250.c:114-132`, called when `ipend == 0` at 829) **[F]**, so a spurious timeout does not wedge the handler, whatever the block does.
- Not ignorable. (a) `ns8250_probe` returns `ENXIO` if MCR bit 7 or 5 is set (`uart_dev_ns8250.c:355`) **[F]**. The DTB's `skip-init` and `auto-flow-control` **[B]** suggest the boot firmware leaves the block set up, perhaps with flow control on; MCR reads 0x00 at OS start (section 6), so the clearing found nothing to clear on this boot. The module clears exactly those two bits before the probe, with one store and only if one is set (`rpi5btMcrSanitise`, host-tested; `rpi5bt_uart.c`) **[C]**. (b) Hardware flow control: the FreeBSD code that would set `sc_hwiflow`/`sc_hwoflow` is compiled out (`#if 0`, `uart_dev_ns8250.c:1007-1018`), `ns8250_bus_probe` runs `ns8250_init`, which writes MCR with DTR and RTS only, and `ns8250_bus_attach` caches that value (`:590`) **[F]**: the tty runs without hardware flow control by default. The module's answer, behind `hw.rpi5bt.afe` (default 0), is a class of its own (section 4, "Flow control") **[B]**; which MCR bit enables auto flow control on this block is in no public document, and the module assumes bit 5, the bit `ns8250_probe` already refuses **[U15]**. (c) The radio's speed after the patch: the DTB's `bluetooth` child has `max-speed` 3 000 000 **[B]**; the radio runs at it (section 6).

**Answer.** `uart_ns8250_class` with shift 2, width 4 and `rclk` 96 MHz, MCR bits 7 and 5 cleared first, is what the module does, and uart(4) accepts the block that way **[B]**. Bytes leave and arrive on the radio's pins once the pin function is set (section 3, section 6).

## 2. How a device instance can appear on GENERIC with ACPI

Facts used by every route:

- uart(4) is a leaf with two bus attachments, `uart_bus_acpi.c` (`DRIVER_MODULE(uart, acpi ...)`, 108) and `uart_bus_fdt.c` (`simplebus`, `ofwbus`, 301-302), and each matches children against a table built from a **linker set**: `uart_acpi_class_and_device_set` (`uart_cpu_acpi.h:62-64`, walked at `uart_bus_acpi.c:70`), `uart_fdt_class_and_device_set` (`uart_cpu_fdt.h:39-41`, `uart_bus_fdt.c:107`) **[F]**.
- A KLD cannot add to those sets after boot. `SET_FOREACH` runs between `__start_set_X` and `__stop_set_X`, weak symbols bound when the kernel is linked (`sys/linker_set.h:67-108`); the kernel linker looks up only `sysinit_set`, `sysuninit_set`, `sysctl_set` and the module metadata set in a loaded file (`kern_linker.c:205,260,317,407`) **[F]**. So `UART_ACPI_CLASS_AND_DEVICE` in a module has no effect. `UART_CLASS` (`uart_bus.h:73`) is only used for parsing console strings (`uart_subr.c:65`) **[F]**.
- What a KLD can use: the global symbols `uart_bus_probe`, `uart_bus_attach`, `uart_bus_detach`, `uart_bus_resume`, `uart_driver_name` (`uart_bus.h:140-147`, `uart_core.c:54`) and `uart_ns8250_class`, which GENERIC links in (`device uart_ns8250` through `arm64/conf/std.al:16` and others) **[F]**. `struct uart_softc` has no member that depends on a kernel option (`uart_bus.h:75-138`; `opt_uart.h` is not read under `KLD_MODULE`, `:32-34`), so a module's `sizeof(struct uart_softc)` is the kernel's **[F]**. A driver named `uart_driver_name` joins devclass `uart`, gets the next unit and the tty names `ttyuN`/`cuauN` (`uart_tty.c:431`) **[F]**.

| Route | What exists in 15.1 | What is missing | Verdict |
| --- | --- | --- | --- |
| (a) module with `identify` adding a child of `nexus0` | `bus_generic_driver_added` calls `DEVICE_IDENTIFY` when a driver is added to a bus, then `device_probe_and_attach` on new children (`subr_bus.c:3890-3899`). arm64 `nexus_add_child` (`nexus.c:212-228`), `bus_set_resource` on a nexus child (`nexus.c:156` -> `bus_generic_rl_set_resource`), and `nexus_alloc_resource` takes the default range from that list for direct children (`nexus.c:249-270`). Memory resources are mapped on activation (`nexus.c:339-377`) **[F]**. Precedent: `cywfm` adds a child of `nexus0` with a memory range under UEFI/ACPI **[R: `cywfm_gio.c:165-195`]**, compiled but never run | the guards (board and firmware identity) and the interrupt (below) | **Taken** (section 4) |
| (b) device hints | `hint.uart.N.*` is read through `resource_*_value` by drivers whose device already exists. `acpi_hint_device_unit` (`acpi.c:1229-1256`) only gives a unit number to a child the namespace produced; nexus attach calls `bus_identify_children` only (`nexus.c:194`) and neither it nor `acpi.c` calls `bus_enumerate_hinted_children` (defined at `subr_bus.c:5332`) **[F]** | any code that turns a hint into a device on arm64 | **No.** Hints cannot create the device |
| (c) SSDT overlay from the loader | `loader.conf` `acpi_dsdt_load` loads `/boot/acpi_dsdt.aml` as module type `acpi_dsdt` (`stand/defaults/loader.conf:78-80`); `AcpiOsTableOverride` serves it for the **DSDT only**, the SSDT branch is `#ifdef notyet` and returns `AE_SUPPORT`, and a DSDT override sets `AcpiGbl_DisableSsdtTableInstall` (`dev/acpica/Osd/OsdTable.c:65-107`); `AcpiOsPhysicalTableOverride` returns `AE_SUPPORT` (`:111-117`) **[F]** | an SSDT path; so the whole DSDT of the board would be dumped, edited, recompiled and shipped, per firmware release | **Possible, fragile.** An edited DSDT with `_HID "APMC0D08"` (`uart_dev_ns8250.c:506`: ns8250 class, shift 2, width 4), a `QWordMemory` range (`acpi_resource.c:364-395`), `Interrupt()` (`:104,169`) and `_DSD` `clock-frequency` (`uart_bus_acpi.c:96-100`, `acpi.c:1949-1964`) would attach with no code **[F]**. The MCR hazard of section 1 stays. BT_ON would still need a module. Fallback only |
| (d) device tree boot | The firmware has a `System Table Mode` setting under `Device Manager` -> `Raspberry Pi Configuration` -> `ACPI / Device Tree`; its DTB "is meant for the RPi downstream 6.1.y kernel" **[P: `rpi5-uefi` README:70,86-87]**. uart(4) matches `ns16550`/`ns16550a` only (`uart_dev_ns8250.c:526-531`) **[F]** | in FreeBSD: `bcm2712`, `bcm7271`, `brcmstb` occur nowhere under `sys/dev`, `sys/arm64`, `sys/arm`; no driver for the BCM2712 SD host, PCIe root or RP1 USB, which UEFI/ACPI mode gives the board today (README:82) **[F][P]** | **No.** It trades the tty for the USB, Wi-Fi and storage the board is tested with **[U11]** |

**The interrupt.** The DTB gives `interrupts = <0 0x114 4>` for `uarta` **[B]**: cell 0 is `GIC_SPI` (0) and cell 2 `IRQ_TYPE_LEVEL_HIGH` (4) (`sys/contrib/device-tree/include/dt-bindings/interrupt-controller/arm-gic.h:13`, `irq.h:17`) **[F]**, so SPI 276. On this board GSI = SPI + 32 (section 6: `URT0` and `SDC1` both check out) **[B]**, so GSI 308. A module gets the INTRNG number with `acpi_map_intr(child, 308, NULL)` (`acpi_resource.c:193-216`: with a NULL handle level, active high; then `ACPI_BUS_MAP_INTR` on the parent, `nexus_acpi_map_intr`, `nexus.c:650-673`, which allocates an entry with `intr_map_irq`), stores it with `bus_set_resource(child, SYS_RES_IRQ, 0, irq, 1)`, and `uart_bus_attach` allocates it; `nexus_setup_intr` calls `intr_setup_irq` (`nexus.c:289-305`) **[F]**. `intr_unmap_irq` frees the entry again (`subr_intr.c:1758-1773`) **[F]**. The line is delivered: `vmstat -i` lists `gic0,s276: uart1` and its count rises with transmits and receives **[B]**.

**Answer.** Route (a) works with symbols and interfaces that exist; (b) cannot; (c) works for the tty without a module but replaces the firmware's DSDT; (d) costs the rest of the board.

## 3. BT_ON on GIO 29

BT_ON is provided by the `rpigio` module of spagu/freebsd-rpi-soc (`driver/rpigio/`, `man/rpigio.4`, `docs/modules.md` in that repository), which this repository only uses. Its facts, **measured** on the Pi 5 by that repository (not re-run here):

- `rpigio` loads on the Pi 5 only and attaches as devclass `gpio` (`gpio0`, `gpiobus0`, `/dev/gpioc0`; the unit depends on other gpio controllers). The tunable `hw.rpigio.write` is 0 (check mode: stores fail with `EIO`) or 1 (use mode); `dev.gpio.N.state` says what it did.
- At boot the direction word of bank 0 reads `0xefffffff`: pin 28 (`WL_ON`) is an output, pin 29 (`BT_ON`) an input, pin 20 (`PWR_GPIO`) an input. The first `GPIO_PIN_SETFLAGS` to output on pin 29, or the first store to it, sets data bit 29 to 0 and then clears only direction bit 29 (word `0xcfffffff`), read back and checked. An output never goes back to input (`EINVAL`). Other pins report no capabilities.
- BT_ON power cycles through `rpibtpower`: 10 of 10 cycles measured there.

`rpibtpower` sets "output" and then the level (`tools/rpibtpower.c`, `driveLevel`), which fits that order **[C]**. **Measured here** on the Pi 5 (FreeBSD 15.1-RELEASE-p7, `rpi5bt.ko` not loaded): `rpi5bt.ko` and the tools build with `-Werror` and no warning; with `rpigio` loaded (`hw.rpigio.write=1`) `gpioctl -l` lists pin 29 `BT_ON` on `/dev/gpioc0`; `rc.d/rpibt onestart` with `rpibt_gpio_device=/dev/gpioc0 rpibt_power_pin=29` failed at the patch stage 5 of 5 times (no `/dev/cuau1`), each time with pin 29 reading 0 afterwards, `dev.gpio.0.state` "attached", direction word `0xcfffffff`; `onestop` and `kldunload rpigio` succeeded. The direction word was already `0xcfffffff` when this run started (an earlier use of `rpigio` had switched bit 29), so the boot value `0xefffffff` is not re-measured here. `rpigio` has no `dev.gpio.N.pin.P.function` sysctl, so the pin guard of `rc.d/rpibt` does not check pin 29 on the Pi 5; that is intended.

**WL_ON.** Pin 28 shares the 32-bit data word with BT_ON. This repository never stores to it, and `rc.d/rpibt` has no reason to: the rule of the Wi-Fi project's tests applies on the Pi 5 too, where the Wi-Fi link is the board's only network.

**Pin function of 24-27 and 29.** The DTB's pin controller is `/soc/pinctrl@7d504100`, `brcm,bcm2712-pinctrl`, with groups `uarta_24_pins` (gpio24 rts, gpio25 cts with pull-up, gpio26 txd, gpio27 rxd with pull-up, function `uart0`) and `bt_shutdown_pins` (gpio29, function `gpio`) **[B]**; it names functions, not numbers. The numbers and the register layout are in the UEFI firmware's sources (`worproject/edk2-platforms`, branch `rpi5-dev`) **[P]**: `Silicon/Broadcom/Bcm27xx/Library/Bcm2712GpioLib/Bcm2712GpioLib.c:43-79` gives, for pin n, the function field at byte offset `4 * (n / 8)` of the window, bits `4 * (n % 8)` to `+3`, and a pull field of 2 bits per pin (0 none, 1 down, 2 up) in the words from offset `0x1c`; `Include/IndustryStandard/Bcm2712Pinctrl.h:275-300` gives the function of pins 24 to 27: UART0 is 3 on pin 24 and 4 on pins 25, 26 and 27, GPIO is 0. The firmware's own use of that table sets pins 30 to 35 to SD2 (`Drivers/RpiPlatformDxe/Peripherals.c:76-87`).

Measured, 12 words read from `0x107d504100`: `00065670 11000000 00000000 44000000 00003434 00000000 00000000 15556999 16555555 16aa1555 15555555 00aaaa59` **[B]**. Read with that layout, pins 30 to 35 hold exactly the SD2 numbers of the header (4, 4, 4, 3, 4, 3) and their pull fields read none for pin 30 and up for 31 to 35, as `Peripherals.c` sets them: the layout is confirmed on the six pins that work. Pins 24 to 29 hold function 0, plain GPIO, and pull-down; the DTB's UART function and pull-ups on 25 and 27 are not applied. That is why the radio was silent: nothing the UART sent reached the radio and nothing came back. After the UART function is written to word `0x0c` (`0x44000000` to `0x44004443`, read back) the GIO data word shows pins 24 and 26 high (RTS and TXD idle) and the radio answers. `hw.rpi5bt.pins=2` does that write, touching the 16 bits of pins 24 to 27 and no other bit (pins 28 to 31 in the same word stay), and writes the old bits back at unload (host-tested rules in `rpi5btregs.c`; the write and the restore measured 4 of 4, the Wi-Fi link stayed associated). The pull fields are left as the firmware set them unless `hw.rpi5bt.pull=1` is set; the radio answers with them. `hw.rpi5bt.pins=1` only reads and logs the words.

**Pull of pins 25 and 27.** The DTB asks for pull-up on `BT_CTS` and `BT_RXD`; the firmware leaves them pulled down. `hw.rpi5bt.pull=1` (default 0, only with `hw.rpi5bt.pins=2`) sets the two 2-bit fields of word `0x24` to pull-up, touching no other bit, and puts them back at unload; `hw.rpi5bt.pull_state` says what happened ([rpi5bt(4)](../man/rpi5bt.4)). Where the field of pin 0 starts (bit 18 of the stream that begins at `0x1c`, so pin 25 is bits 4 and 5 of word `0x24` and pin 27 bits 8 and 9) is not in any source read: it is the offset at which the twelve words above fit, with pins 24 to 29 down, pin 30 none and pins 31 to 35 up; the word read back after the write matched the prediction **[B]**. The rules are host-tested in `rpi5btrule.c` and `rpi5btregs.c`. On the board, with `hw.rpi5bt.pull=1` word `0x24` reads `0x16aa1665` instead of `0x16aa1555`, `pull_state` says "pull-up set on pins 25 and 27", the radio answers, `l2ping` to a Pi 3 B returns 20 of 20, and unload puts the word back **[B]**. Whether the radio depends on the pull is not known; the default stays 0.

**Answer.** BT_ON on the Pi 5 is a gpio(4) pin from `rpigio`; this repository's part is the rc script and the UART.

## 4. The module: `rpi5bt.ko`

One module for the UART. It was a UART part and a GIO part; the GIO part is gone (section 3). Its tunable `hw.rpi5bt.gio` and state `hw.rpi5bt.gio_state` no longer exist: a loader.conf that sets `hw.rpi5bt.gio` has no effect now except one line in the kernel log at load naming `rpigio`, which BT_ON needs instead **[C]**.

| File | Role | State |
| --- | --- | --- |
| `driver/rpi5bt/rpi5btrule.c` | modes, guards (SMBIOS product, firmware list, SKU revision code, ACPI), state texts | host-tested, `tests/test_rpi5btrule.c`, 100 % lines |
| `driver/rpi5bt/rpi5btregs.c` | ACPI address from the DTB address, GSI from SPI, UART register offset, MCR clearing, divisor as `ns8250_divisor` | host-tested, same test, 100 % lines |
| `driver/rpi5bt/rpi5bt.c` | sysctl node, tunables, guard facts from `kern_getenv`, nexus child add/delete, check-mode reads | measured on the board |
| `driver/rpi5bt/rpi5bt_uart.c` | UART part: identify, check, resources, MCR clear, probe/attach on uart(4) | measured on the board |
| `driver/rpi5bt/rpi5bt_pins.c` | pin controller: read and log, UART function on pins 24 to 27, pull-up on pins 25 and 27 (`hw.rpi5bt.pull`), restore at unload | the UART function and the pull measured on the board; rules host-tested in `tests/test_rpi5btrule.c` |
| `driver/rpi5bt/rpi5bt_afe.c` | UART part, flow control: the class with AFE, `hw.rpi5bt.afe`, `afe_state`, release of the class at unload | measured on the board: the bit is stored and read back, the radio starts with it and carries flood traffic; whether the bit gates anything is not shown; open defect at unload, see below |

"Measured on the board": the module builds natively on the Pi 5 without warnings (`-Werror`) and was loaded and unloaded in every use mode (section 6, "Loading the module"). The files that are host-tested are marked so; the host build also parses the module against the 15.1 headers with warnings `-Wall -Wmissing-prototypes -Wstrict-prototypes -Wcast-qual -Wundef`.

**Tunables** (loader, read at load; all default 0) and state sysctls, as in [rpi5bt(4)](../man/rpi5bt.4):

| Tunable | 0 | 1 check | 2 use |
| --- | --- | --- | --- |
| `hw.rpi5bt.uart` | nothing mapped or read | child of `nexus0`, reserve `0x107d50c000`/0x20, read MCR, LCR, IER once (no RBR, IIR, LSR), log, release, delete the child | child named `uart` with the window and GSI 308; probe clears MCR bits 7 and 5, then `uart_bus_probe(dev, 2, 4, 96000000, 0, 0, 0)`; attach is `uart_bus_attach` |

`hw.rpi5bt.pins` (0 off, 1 read the 12 words of the pin controller and log them, 2 also set the UART function on pins 24 to 27, section 3) is independent of `hw.rpi5bt.uart`; `hw.rpi5bt.pins_state` says "off", "read", "uart function set (was 0x....)" or "restored". `hw.rpi5bt.pull` (0 or 1) sets the pull of pins 25 and 27 (section 3). `hw.rpi5bt.afe` (0 or 1) chooses the class the UART part probes with; it matters only with `hw.rpi5bt.uart=2`.

`hw.rpi5bt.uart_state` says what happened at this load ("off", "not used: reason", "checked: ...", "attached"); `hw.rpi5bt.afe_state` says "off", "off: bad value", "on: mcr 0x.." or "not taken: wrote 0x.. read 0x..".

**Flow control**, read against **[F]**, loaded on the board **[B]**. With `hw.rpi5bt.afe=1` the probe sets `sc_class` to `rpi5btAfeClass` instead of `uart_ns8250_class`. The class lists the exported ns8250 methods (`uart_dev_ns8250.h:48-61`), the table of `uart_dev_ns8250.c:462-477`, the way `uart_dev_snps.c:89-104` builds its class, and replaces two:

- **attach** runs `ns8250_bus_attach`, which caches MCR (`uart_dev_ns8250.c:591`); then, under the hardware spin lock, it writes the cached value with bit 5 set, reads MCR back, and keeps the bit in the cache only if DTR, RTS, OUT1, OUT2, loopback and bit 5 read back as written (`rpi5btMcrAfeOk`, host-tested). Otherwise it writes the old value back and the state says "not taken".
- **detach** clears the bit in the register and the cache, then runs `ns8250_bus_detach`.

Why nothing else is replaced: after probe, MCR is written only by `setsig`, which takes the cache and changes DTR and RTS alone (`uart_dev_ns8250.c:1088-1093`), and by `ns8250_term` for a console (`:417`); `ns8250_bus_param` writes LCR and the divisor only (`:279-321`, `:835-869`). `sc_hwiflow` and `sc_hwoflow` stay 0, as the ns8250 probe leaves them (`#if 0`, `:1007-1018`), so `uart_tty` never sends `UART_IOCTL_IFLOW` or `OFLOW` (`uart_tty.c:186-189,298-302`); their ns8250 form writes a 16650 EFR behind LCR `0xbf` (`uart_dev_ns8250.c:742-770`), which this block may not have. With the AFE bit set, the RTS bit of MCR gates automatic RTS on a 16750-style UART: `ttydev_open` raises RTS on the first open (`tty.c:328-329`), `uart_tty_close` drops it (`uart_tty.c:190-191`). Termios `CRTSCTS` plays no part; `lib/btuartline.c` clears it. Resume runs attach again (`uart_core.c:823`), which sets the bit again.

On the board, with `hw.rpi5bt.afe=1`, `afe_state` reads "on: mcr 0x28" (AFE and OUT2; RTS and DTR are clear while the tty is closed), so the bit is stored and reads back; the unload and load of `rpi5bt` around it restored and set the pin word as without `afe` **[B]**. The radio starts 5 of 5 at 115200 and 5 of 5 at 3000000 with it, patch file loaded and `read_bd_addr` answered, no receive overrun, and the link carries the flood traffic of section 6 as it does without the bit. Without `afe` (the default) `stty -f /dev/cuau1` and `/dev/cuau1.lock` read `-crtscts` at 115200 and at 3000000 with the radio started: no hardware flow control is in effect, although the pad muxing of pins 24 and 25 gives RTS and CTS to the UART. The termios flag is not the switch for either mode (see above), so `-crtscts` reads the same with `afe` 1 **[B]**.

**Hang after `afe=1`.** Once, with `hw.rpi5bt.afe=1` loaded and the stack running at 3000000 after a long `l2ping` series, `service rpibt onestop` followed by `kldunload rpi5bt` and `kldunload rpigio` hung the Pi 5: no reply on the network, nothing on the serial console, a power cycle needed. Four later attempts with `afe=1` (stop step by step three times, and once the original path after a flood of `l2ping` to a Pi 3 B) did not hang, and the cause is not found. If you cannot power cycle the board, leave `hw.rpi5bt.afe` at 0.

Lifetime: `uart_bus_probe` compiles the class's method cache with `kobj_init` (`uart_core.c:517`) and uart(4) never calls `kobj_delete` on its softc, so the reference count never drops. The unload handler, after the child is deleted, sets the count to 0 and calls `kobj_class_free` (`kern/subr_kobj.c:229-257`), so no cache outlives the module.

**Guards**, in order, each failure logged once with the SMBIOS strings (on the Pi 5 they all pass; the failure paths are **[C]**): `smbios.system.product` is `Raspberry Pi 5 Model B`; `smbios.bios.vendor` and `smbios.bios.version` are on the list (`worproject` `v0.3`, the release whose tables section 6 read); `smbios.system.sku` is a new-style revision code of type `0x17` (Pi 5 Model B, per the revision-code table **[P]**; the board reports `0000000000D04170` **[B]**); `acpi0` is attached. Then the child, the reservation, and (use mode) the interrupt mapping.

**Load and unload.** The driver is `DRIVER_MODULE(..., nexus, ...)`; `identify` runs when the module is loaded (`bus_generic_driver_added`, section 2) and acts on `nexus0` only, once. Unload: `driver_module_handler` first removes the driver, detaching the device (`devclass_delete_driver`), then calls the module's event handler (`subr_bus.c:5293-5302`) **[F]**, which deletes the child and unmaps the interrupt. A child whose probe or attach failed is deleted the same way **[C]**. Detach releases what attach took, in reverse; it is also the cleanup path of a failed attach. The module never touches BT_ON.

**Known leaks** **[F]**: `nexus_add_child` allocates the child's `nexus_device` (resource list) and nothing frees it on `device_delete_child` (`nexus.c:212-228`, the comment at 224). A few dozen bytes per load of a use or check mode.

**rc script.** With `rpigio` (`hw.rpigio.write=1`) and `rpi5bt` (`hw.rpi5bt.uart=2`) loaded, on a board with only the console UART and no other gpio(4) controller (section 6, U13): `rpibt_tty="/dev/cuau1"`, `rpibt_gpio_device="/dev/gpioc0"`, `rpibt_power_pin="29"`, `rpibt_rts_tty="YES"`, no power flags ([rpibt(8)](../man/rpibt.8), `tests/sh/test_rcd.sh` "start, Pi 5"). The unit of `gpioc` depends on the other gpio controllers. The radio answers only when RTS is inactive while it powers up and active after it (measured: 6 of 6 with RTS cleared across power-up and set afterwards, 0 of 4 with RTS set across power-up, 0 of 7 with RTS as the tty leaves it). RTS belongs to the UART block now, not to a GPIO line, so `rpibtpower -t <tty> -L` (`rpibt_rts_tty="YES"`) clears RTS through the tty's modem lines, powers the radio, asserts RTS after the settle wait and keeps the tty open another 500 ms, because closing it drops RTS and the radio needs RTS asserted for a while after power-up (0 ms fails, 300 ms passes, 9 of 9). Order: `rpigio` and `rpi5bt` loaded (`hw.rpi5bt.pins=2`, `hw.rpi5bt.uart=2`), then `service rpibt start` with `rpibt_rts_tty="YES"`.

**Start at boot without loader.conf.** `rpibt_kenv` (name=value pairs set with `kenv(1)`) and `rpibt_modules` (loaded in order; a module whose file is already loaded is skipped, checked by file name with `kldstat -n`) make `rc.d/rpibt` set the tunables and load the modules before it powers anything, so the Pi 5 needs no lines in `loader.conf`: `rpibt_kenv="hw.rpigio.write=1 hw.rpi5bt.pins=2 hw.rpi5bt.uart=2"`, `rpibt_modules="rpigio rpi5bt"`. A failing `kenv` or module fails the start before anything is powered; stop unloads nothing. Host-tested (`tests/sh/test_rcd.sh`); on the board 3 of 3 boots started the stack with no `loader.conf` lines (`read_bd_addr` answers, an inquiry finds devices) and start and stop ran 10 of 10 without a reboot **[B]**. The script sorts after FILESYSTEMS and before the network and sshd, so its time (about 7 s) delays both, but every wait in it is bounded: `rpibtfw` and `rpibtpower` open the tty with `O_NONBLOCK` and poll with timeouts (`lib/btuart.c`; command 1000 ms, record 2000 ms, `lib/btbringupint.h:42-43`), `rpibtattach`'s parent waits on a pipe for the child's verdict, and `rc.d/bluetooth` runs about 13 `hccontrol` commands, each with a timeout **[F]**. A silent radio fails the start at the reset stage and boot goes on.

Working `/etc/rc.conf.d/rpibt`:

```
rpibt_enable="YES"
rpibt_kenv="hw.rpigio.write=1 hw.rpi5bt.pins=2 hw.rpi5bt.uart=2"
rpibt_modules="rpigio rpi5bt"
rpibt_tty="/dev/cuau1"
rpibt_speed="3000000"
rpibt_gpio_device="/dev/gpioc0"
rpibt_power_pin="29"
rpibt_rts_tty="YES"
```

**Address.** On the Pi 5 `rpibtfw -S auto` finds no board serial under UEFI and leaves the patch file's default address (43:45:c0:00:1f:ac, [chip.md](chip.md) section 6), so two Pi 5 boards would use the same address; set `rpibt_bdaddr` on each.

**Not in scope**: GIO (section 3), flow control driven by termios `CRTSCTS`, a kernel patch, DSDT replacement.

### First session on the board

Builds on the board are allowed; loading the module needs the owner's consent in that session. Each step names the way back. Steps 1 to 6 have run (section 6); step 7 has run as far as the radio's start (section 5 lists what is left).

1. Build: `make module-pi5` (needs a 15.1 source tree; `SYSDIR=` if it is not `/usr/src/sys`). Read the warnings; nothing is loaded.
2. UART check: `kenv hw.rpi5bt.uart=1`, `kldload ./driver/rpi5bt/rpi5bt.ko`, `dmesg | tail`, `sysctl hw.rpi5bt`, `kldunload rpi5bt`. Answers U3 (MCR, LCR and IER all 0x00). Expected: one line with MCR, LCR, IER; `uart_state` "checked: ...". Way back: `kldunload`; nothing was written.
3. BT_ON: load `rpigio` from spagu/freebsd-rpi-soc with `hw.rpigio.write=1`, `gpioctl -l -f /dev/gpioc0` must list pin 29 `BT_ON`; its direction word and the 10 cycles are that repository's measurements (section 3).
4. Pins and UART use: `kenv hw.rpi5bt.pins=2` and `kenv hw.rpi5bt.uart=2` (afe 0), load. Expected: `pins_state` "uart function set (was 0x0000)", `uart1` on `nexus0`, `devinfo -rv` shows the window and an IRQ, `/dev/cuau1` exists, `vmstat -i` shows `gic0,s276: uart1` counting. Way back: `kldunload rpi5bt` (puts the pin bits back); if unload hangs or panics, the board's serial console and a power cycle.
5. Power line from `rc.d/rpibt`: `rpibt_gpio_device=/dev/gpioc0 rpibt_power_pin=29`, `service rpibt onestart`, with `rpi5bt` not yet loaded the patch stage must fail after the power cycle and the unwind must leave BT_ON at 0 (`gpioctl -f /dev/gpioc0 29`). Way back: `service rpibt onestop`, `kldunload rpigio`.
6. Both, then `service rpibt onestart` with the rc.conf values above and `rpibt_rts_tty="YES"`, at 115200 and at 3000000: the reset event comes back and the patch file loads.
7. Flow control, only after step 6 answered: `service rpibt onestop`, `kldunload rpi5bt`, `kenv hw.rpi5bt.afe=1`, load again with `uart=2` (`rpigio` loaded). Expected: `sysctl hw.rpi5bt.afe_state` says "on: mcr 0x28" (OUT2 and AFE; RTS and DTR are clear while the tty is closed). "not taken: ..." answers U15 with no: stop, flow control stays off. Then five `onestart`, `hccontrol -n ubt8hci read_bd_addr`, `onestop` cycles at 115200 and five at 3000000 (`rpibt_speed`); both passed 5 of 5. Way back: `kldunload rpi5bt`, `kenv -u hw.rpi5bt.afe`. A hang of the first HCI command with AFE on and not without it would mean CTS is inactive or the bit is not AFE on this block; the serial console still answers.

## 5. What is left, in sessions

| Row | Size | Model |
| --- | --- | --- |
| 1. `afe` under a load that fills the 3000000 line (U15), which needs a peer faster than a Pi 3 B's 115200 UART; stop after that load, to try the one hang again | M | Opus |
| 2. RFCOMM both ways with a FreeBSD board as server: needs the listener fix ([freebsd-bug-rfcomm-listener.md](freebsd-bug-rfcomm-listener.md)) | L | Opus |

A request to the Wi-Fi project to drive `WL_ON` through this gpio(4) controller is that project's decision and not a row.

### Unknowns only a board answers

| Id | Question | Probe (no `/dev/mem`, no `dd` [R: `docs/boards.md:214`]) |
| --- | --- | --- |
| U1 | `uarta` clock at OS start (96 MHz?) | **[B] answered, yes**: loopback timing, section 1 |
| U2 | Tables: any SSDT, any extra device, MADT GIC and GSI base | **[B] answered, section 6**: no SSDT, no device at `0x107d50c000` or `0x107d508500`, GIC distributor `0x107fff9000`, GSI = SPI + 32 holds |
| U3 | MCR, LCR, IER of `uarta` left by the firmware | **[B] answered**: all three read 0x00 with `hw.rpi5bt.uart=1` |
| U4 | Does the block pass `uart_bus_probe` as a 16550 (IIR, MCR, loopback FIFO count) | **[B] answered, yes**: `hw.rpi5bt.uart=2` attaches `uart1` ("16650 or compatible") |
| U5 | GSI 308 delivered; not masked or owned by the VPU | **[B] answered, yes**: `gic0,s276: uart1` counts transmit and receive interrupts (44360 over a patch load and six stack starts), `rx_overruns` 0 |
| U6 | `gpiobus` and `gpioc` attach under a `nexus` child on this kernel | **[B] answered by `rpigio`**: `/dev/gpioc0`, section 3; seen again here |
| U7 | Level and direction of line 29 at boot | **[B] answered by `rpigio`**: input reading 0, direction word `0xefffffff`, section 3; seen again here |
| U8 | Does the VPU firmware write bank 0 at run time | `rpigio`'s own checked stores (its state sysctl); not asked by this repository |
| U9 | Does the radio need a 32 kHz sleep clock from the host side | **[B] not needed to answer**: the radio answers HCI and takes the patch file with no clock line driven by this repository; the firmware's description names none. Whether it matters for low-power modes is not tested |
| U9a | Does `acpi_dsdt_load` take effect on this loader and board (fallback only) | **[B]** `kenv` shows `acpi_dsdt_load="NO"` (default); whether an override would work stays **[U]** until needed |
| U10 | Function of GIO 24-27 and 29 at OS start | **[B] answered**: GPIO (function 0) on 24 to 29, section 3 |
| U11 | What FreeBSD does in `Device Tree` mode on this firmware | none read-only (a firmware setting change); paper only, see (d) |
| U12 | Layout of the pin controller words and the function numbers | **[P][B] answered**: from the firmware sources, confirmed on the six SD pins, section 3 |
| U13 | Unit numbers: `uart1`, `gpioc0` | **[B] before load**: only `uart0` (the PL011 console) and no `gpio` device exist; after a load: `devinfo`, `ls /dev/cuau* /dev/gpioc*` |
| U14 | GIO bank layout | **[B] answered by `rpigio`**: section 3; this repository no longer reads the bank. Pin 29 reads 1 and the direction word becomes `0xcfffffff` after `rpibtpower on` |
| U16 | Why the radio needs RTS active for a while after power-up before the tty may close | **Open**: measured 0 ms fails, 300 ms passes; the cause is the radio's boot, which is not documented |
| U15 | MCR bit 5 is auto flow control on `uarta` (as on 16750-style UARTs), with RTS gating automatic RTS | **[B] partly answered**: with `hw.rpi5bt.afe=1` the bit is stored (`afe_state` "on: mcr 0x28") and the radio starts 10 of 10 at both speeds, so a CTS that stays inactive is ruled out. That the bit gates anything is not shown: with a Pi 3 B as peer the flood traffic (2.2 MB each way) ran with `afe` 1 and 0 alike and no byte was lost either way, but that peer cannot fill the 3000000 line, so only a faster peer can tell (section 5) |

## 6. What the board's firmware tables and files say

Reads on the Pi 5 (FreeBSD 15.1-RELEASE-p7 GENERIC, UEFI firmware v0.3, ACPI mode), made with no module of this project loaded **[B]**. The last part of this section, "Loading the module", is what happened with `rpi5bt.ko` and `rpigio` loaded.

**ACPI.** `acpidump -t` lists the RSDP and an XSDT with seven entries besides the DSDT: FACP (HW_REDUCED), BGRT, DBG2, GTDT, APIC (MADT), PPTT, and one table of 92 bytes whose signature `acpidump` does not print. That table is the MCFG: 36 bytes of header, 8 reserved and three 16-byte allocation structures, the three PCIe segments the DSDT declares; OEM `RPIFDN`/`RPI5`, creator `EDK2`. The firmware zeroes its signature in its default PCIe ECAM mode (`Drivers/RpiPlatformDxe/ConfigTable.c:351-355` in `worproject/edk2-platforms`, branch `rpi5-dev`, which builds the table with three entries in `Platform/RaspberryPi/RPi5/AcpiTables/Mcfg.aslc`) **[P]**; `acpidump` prints the signature with `%.4s`, so a zero first byte prints nothing. The match is on size, OEM fields, creator and that source; the bytes were not dumped. There is no SPCR in this list and no SSDT **[B]**. `acpidump -dt` of the DSDT (5341 bytes) declares `CPU0`-`CPU3`, `SOCB` (window `0x107c000000`, 64 MiB), `URT0`, `PCI0`-`PCI2` with `RES0`, `RP1B` with `XHC0` and `XHC1`, `SDC0` with `SDMM`, `SDC1` with `WLAN` **[B]**. Nothing in it names Bluetooth, a second UART, a GPIO controller, `UartSerialBus`, `GpioIo` or `GpioInt`; the only `OperationRegion` of a GPIO block is `0x107d517c00` (GIO_AON, in `SDC0`) **[B]**.

**What describes the radio's UART and power line.** Not ACPI. The only UART in the tables is `URT0`, `_HID ARMH0011` (PL011) at `0x107d001000`, `_DSD clock-frequency` 44 000 000, GSI 153; DBG2 points at it too **[B]**. Nothing is declared at `0x107d50c000` (`uarta`), at `0x107d508500` (GIO bank 0) or at `0x107d504100` (pin controller), and `devinfo -u` shows those ranges and the GSI of `uarta` free **[B]**. The DTB file on the FAT partition (`bcm2712-rpi-5-b.dtb`, parsed as a file; this boot is ACPI, so FreeBSD does not see it) does describe them **[B]**:

| Node | Content |
| --- | --- |
| `/soc/serial@7d50c000` (alias `uarta`) | `brcm,bcm7271-uart`, `reg` `0x7d50c000` size `0x20`, `reg-names "uart"` only, `reg-shift` 2, `reg-io-width` 4, interrupt SPI `0x114` = 276 level high, `clock-frequency` 96 000 000, `skip-init`, `uart-has-rtscts`, `auto-flow-control`, `status okay`, `pinctrl-0` = `uarta_24_pins` and `bt_shutdown_pins` |
| `/soc/serial@7d50c000/bluetooth` (alias `bluetooth`) | `brcm,bcm43438-bt`, `max-speed` 3 000 000, `shutdown-gpios` = GIO node, pin 29, flag 0 (active high), `local-bd-address` (empty in the file) |
| `/soc/pinctrl@7d504100` | `brcm,bcm2712-pinctrl`, `reg` size `0x30`; `uarta_24_pins`: gpio24 rts, gpio25 cts (pull up), gpio26 txd, gpio27 rxd (pull up), function `uart0`; `bt_shutdown_pins`: gpio29 function `gpio`; `wl_on_pins`: gpio28 function `gpio` |
| `/soc/gpio@7d508500` (alias `gio`) | `brcm,brcmstb-gpio`, `reg` size `0x40`, `brcm,gpio-bank-widths` 32 and 4, `brcm,gpio-direct`; 36 line names, among them 20 `PWR_GPIO` and 24 to 31: `BT_RTS`, `BT_CTS`, `BT_TXD`, `BT_RXD`, `WL_ON`, `BT_ON`, `WIFI_SDIO_CLK`, `WIFI_SDIO_CMD` |
| `/pwr_button` | `gpio-keys`, `pinctrl-0` = `pwr_button_pins` |

The DTB addresses are the ACPI ones minus `0x1000000000` (`URT0` is `0x7d001000` in the DTB and `0x107d001000` in the DSDT; `SOCB` maps `0x107c000000`), so `uarta` is `0x107d50c000` and the GIO bank `0x107d508500` **[B]**. The DTB's `serial10` and `console` alias is the PL011 at `0x7d001000`, the same block FreeBSD uses as console (`hw.uart.console` is `dt:pl011,mm:0x107d001000` **[B]**). That console UART, `URT0`, is the PL011 on the board's 3-pin debug connector, not the 40-pin header: the node has no `pinctrl-0` in the DTB, pins 8 and 10 of the header are RP1 GPIO 14 and 15 (group `rp1_uart0_14_15` of the RP1 `serial@30000`, alias `serial0`), and the firmware's README gives the PL011 as available on the dedicated connector at 115200 8n1 **[B][P]**. The UART on the header belongs to RP1, which the ACPI tables do not describe, and `dtparam=uart0_console` in `config.txt` only edits the DTB, which this ACPI boot does not use.

**Interrupt numbering.** `URT0` declares GSI 0x99 = 153 and `vmstat -i` shows `gic0,s121: uart0`; the DTB gives SPI 0x79 = 121 for the same block. `SDC1` declares 0x132 = 306 and `vmstat -i` shows `gic0,s274` for `sdhci_acpi1`. GSI = SPI + 32 holds on this board, so `uarta` (SPI 276) would be GSI 308 **[B]**. The MADT is GICv2: distributor `0x107fff9000`, CPU interface `0x107fffa000`, GICV `0x107fffe000`, GICH `0x107fffc000`, no redistributor **[B]**; `devinfo -rv` shows `gic0` on `0x107fff9000` and `0x107fffa000` **[B]**. The VPU firmware does not mask SPI 276: transmit interrupts arrive (section 6, "Loading the module").

**What GENERIC attaches.** `devinfo -rv` under `acpi0`: `cpu0`-`cpu3`, `uart0` (PL011, `ARMH0011`), `pcib0` with `pci0` and `pcib1` (disabled `PCI0` and `PCI2`), `xhci0` (one USB serial adapter below it) and `xhci1`, `sdhci_acpi0` (`mmc0`, `mmcsd0`) and `sdhci_acpi1` (`mmc1`), `psci0`, `gic0`, `generic_timer0`, `pmu0` **[B]**. Nothing is attached to `uarta`, to the GIO bank or to the pin controller; there is no `gpio`, `gpiobus` or `gpioc` device, `gpioctl -l` fails with `gpio_open: No such file or directory`, and `ls /dev/gpioc*` finds nothing **[B]**. `/dev/cuau0` and `/dev/ttyu0` exist, from the PL011 console **[B]**. `sysctl kern.conftxt` shows `device uart`, `uart_ns8250`, `gpio`, `gpioled`, `gpioregulator` and several SoC GPIO drivers, but none for this SoC **[B]**. There is no device tree on this boot: `ofwdump -a` fails **[B]**.

**SMBIOS.** `kenv`: `smbios.system.product` `Raspberry Pi 5 Model B`, `smbios.bios.vendor` `worproject`, `smbios.bios.version` `v0.3`, `smbios.system.sku` `0000000000D04170` **[B]**: the values the module's guards expect.

**`config.txt`.** `armstub=RPI_EFI.fd`, `device_tree_address=0x1f0000`, `device_tree_end=0x210000`, `framebuffer_depth=32`, `disable_overscan=1`, `usb_max_current_enable=1`, `force_turbo=1`, `enable_uart=1`, `dtparam=uart0_console`. There is no `gpio=` line, no `dtoverlay=` line and no `dtparam=` that touches `uarta` or the GIO **[B]**. Overlays present on the partition are `disable-bt.dtbo`, `mmc.dtbo` and `pwm.dtbo`; `disable-bt.dtbo` targets the older SoC's UART and Bluetooth labels (`uart1`, `uart0`, `bt`, `bt_pins`), none of which exist in the Pi 5 DTB **[B]**. So nothing in `config.txt` configures the pins of `uarta`; their function at OS start is read in section 3: plain GPIO.

**For a UART driver this means.** The firmware tables give none of the four things the module has to supply itself: the register window (`0x107d50c000`, size `0x20`, from the DTB file), the interrupt (GSI 308, derived), the input clock (96 MHz, DTB only; `URT0` is a different block with 44 MHz) and the pin function and BT_ON line (DTB only). The ranges are free in the resource manager, so a nexus child can reserve them. That the DTB values match what the hardware does at run time is read for the register window, the interrupt and the 16550 behaviour (section 6, "Loading the module"); the clock (section 1) and the pin function (section 3) were measured later and differ from the DTB only in the pin function, which the firmware leaves as GPIO.

### Loading the module

Measured on the Pi 5 with `rpi5bt.ko` built from the current tree and `rpigio` from spagu/freebsd-rpi-soc; the radio's firmware patch files present **[B]**.

| Step | Result |
| --- | --- |
| Build, `make module-pi5` and the tools | 1 of 1 builds, no warning with `-Werror` |
| `hw.rpi5bt.uart=1`, load, read, unload | 1 of 1: `uart: mcr 0x00 lcr 0x00 ier 0x00; nothing written`, `uart_state` "checked: ...", unload clean |
| `rpigio` with `hw.rpigio.write=0`, then 1 | 1 of 1 each: `gpioc0` attaches, pin 29 `BT_ON` reads 0 as an input, pin 28 `WL_ON` reads 1 as an output, direction word `0xefffffff`; unload clean |
| `hw.rpi5bt.uart=2`, load | 1 of 1: `uart1` "16650 or compatible" at `0x107d50c000`, `dev.uart.1.rclk` 96000000, `uart_state` "attached", `/dev/cuau1` and `/dev/ttyu1` exist |
| `rpibtprobe` on `/dev/cuau1`, radio off | HCI_Reset, Read_Local_Version, Read_BD_ADDR and Read_Local_Name each without an answer; `vmstat -i` shows `gic0,s276: uart1` at 4 |
| `rpibtpower on`, pin 29 | pin 29 reads 1 (output), direction word `0xcfffffff`; `off` returns it to 0 |
| `rpibtprobe` with BT_ON high, 115200 | 0 of 1 answers (all four commands time out) |
| `rpibtprobe` with BT_ON high, 3000000 | 0 of 1 answers; at 921600 the open fails with an I/O error because the divisor error exceeds the 3 % limit |
| `rc.d/rpibt onestart` at 115200 (pin 29, `/dev/cuau1`) | 0 of 1: `rpibtfw: stage reset failed: no answer before the timeout`; the unwind leaves pin 29 at 0 |
| Unload `rpi5bt`, `rpigio` | 1 of 1 each, no panic, Wi-Fi stayed associated |

Before the pin function was set, GIO pins 24 to 27 read 0 through `gpioctl` in every state, with and without BT_ON, and the radio did not answer. After:

| Step | Result |
| --- | --- |
| Read of the 12 pin controller words (`hw.rpi5bt.pins=1`) | 3 of 3, same words each time, nothing written |
| UART loopback inside the block (MCR loop bit, one character, interrupts on) | receive data interrupt (IIR 0xc4, LSR 0x61) and transmit-empty interrupt (IIR 0xc2) raised; 1000 of 1000 and 20000 of 20000 characters back, no error; 115364 and 2997673 baud from the timing |
| Pin function written (`hw.rpi5bt.pins=2`), word `0x0c` | `0x44000000` to `0x44004443`, read back equal; at unload back to `0x44000000`, read back equal; 4 of 4 writes ok; Wi-Fi stayed associated |
| `rpibtprobe` at 115200 after power-up | 5 of 5 answered: HCI version 7, LMP subversion 0x6119, name `BCM4345C0`, default address |
| `rpibtprobe` at 3000000 before the patch | 0 of 1: the ROM runs at 115200 until the patch file is loaded |
| Power-up with RTS inactive, then RTS active | 6 of 6 answered |
| Power-up with RTS active | 0 of 4 answered; with RTS as the tty leaves it 0 of 7 |
| RTS active for 0, 0.3, 0.5, 0.7 s after power-up, then the tty closed, probe | 0 of 1 at 0 s, 9 of 9 from 0.3 s |
| `rpibtpower -t -L` without the hold, then `rpibtprobe` | 0 of 18: the tty closes when the tool exits and RTS drops; 2 of 2 answered when another process kept the tty open |
| `service rpibt onestart` and `onestop`, 115200, `rpibt_rts_tty="YES"` | 3 of 3: patch file loaded (323 records, HCI revision 0x017e), `ubt8hci` up, `hccontrol read_bd_addr` and `read_local_version_information` answered, BT_ON back to 0 after stop |
| same at 3000000 | 3 of 3, `rx_overruns` 0 |
| Without RTS handling in the rc script | 0 of 3: `rpibtfw: stage reset failed` |
| `TIOCMGET` on the tty opened with `O_NONBLOCK` | 12 of 12 returned at once (CTS reads active); the earlier hang in the modem-status read did not recur once the pins were set, cause not found |

Ten start and stop cycles, then the stack and the data link, with the modules built from the current tree, the rc script of the tree and `rpibt_rts_tty="YES"` (patch time and counters are per cycle):

| Step | Result |
| --- | --- |
| `service rpibt onestart`, `read_bd_addr`, `onestop`, 115200 | 10 of 10, patch load 6398 to 6400 ms, BT_ON back to 0 after each stop, node gone, `rx_overruns` 0 |
| same at 3000000 | 10 of 10, patch load 6401 to 6402 ms, `rx_overruns` 0 |
| `tools/stack-test.sh -I`, 3000000 and 115200 | 8 of 8 checks at each speed: `read_bd_addr` 10 of 10 with a stable address, `cycle` 10 of 10, `ng_h4` counters read before and after, `dropsIn`, `dropsOut` and the error counters 0; the inquiry found 1 response |
| inquiry, by hand, 3000000 | the phone of the data link below (prefix 48:01:c5) answered 2 of 10 inquiries in one series; a second device (prefix 40:45:da) answered 3 of 4 in an earlier series and 1 of 10 in that one |
| `l2ping -c 20 -f`, authentication off, 3000000 | 20 of 20, `result=0`; the first reply took 11.2 s (connection set-up), the other 19 averaged 6.9 ms |
| `l2ping -c 1000 -f`, 3000000 | 1000 of 1000, mean 14.9 ms, maximum 98.8 ms |
| `sdpcontrol browse`, 3000000 | 14 records |
| `RPIBT_L2PING_FLAGS=-f tools/link-test.sh -P` to the phone, 3000000 | 7 of 8 checks: `l2ping` 988 of 1000 (12 replies missing, mean 79.7 ms), `sdp` 14 records, `cycleUnderTraffic` 10 of 10, counters 0. Not reproduced with a Pi 3 B as peer (below); the cause is not known **[U]**: the `ng_h4` error counters and `rx_overruns` stayed 0, and the two plain 1000-packet runs lost none |
| `l2ping -c 20 -f`, 115200 | 20 of 20, mean 66.0 ms with a first reply of 0.93 s |
| `sdpcontrol browse`, 115200 | 14 records |
| `l2ping -c 1000 -f`, 115200 | 1000 of 1000, mean 21.0 ms, maximum 408.9 ms |
| `link-test.sh -P`, 115200, phone | not finished: the phone had left and the 1000-packet `l2ping` waited with the link in `W4_CONN_COMPLETE`; `link-test.sh -T` now ends such a wait ([testing.md](testing.md) section 4a) |
| `tools/le-test.sh -s 10`, 115200 | 17 of 17 checks in 3 of 3 runs: reset, address, buffer sizes, LE features, LE enable, passive scan with `le_set_scan_param` and `le_set_scan_enable`, 3 advertisers in the neighbour cache each time, advertising set, enabled and disabled |
| `hw.rpi5bt.afe=1`, load | `afe_state` "on: mcr 0x28", pin word set as before |
| `onestart`, `read_bd_addr`, `onestop` with `afe` 1 | 5 of 5 at 115200, 5 of 5 at 3000000, `rx_overruns` 0 |

The tty reads `-crtscts` in `/dev/cuau1` and `/dev/cuau1.lock` at both speeds, so with `afe` 0 no hardware flow control is in effect at 3000000.

`WL_ON` was never touched, `cywfm` stayed loaded.

### With a Pi 3 B as peer

The Pi 5 (UEFI, `rpi5bt` with `hw.rpi5bt.pins=2` and `uart=2`, `rpigio`, `BCM4345C0.hcd`, HCI revision 0x017e after the patch, 323 records in 6399 to 6402 ms) against a Pi 3 B (115200 on the mini UART, no flow control, `BCM43430A1.hcd`), both FreeBSD 15.1-RELEASE-p7 GENERIC. Every test is board to board **[B]**.

| Step | Result |
| --- | --- |
| `RPIBT_L2PING_FLAGS=-f link-test.sh -a <peer> -P`, 115200 | 8 of 8 checks: `l2ping` 1000 of 1000, mean 47.8 ms; SDP 2 records; `cycleUnderTraffic` 10 of 10; drop counters and cycle sums 0 |
| same, 3000000 | 8 of 8 checks: 1000 of 1000, mean 47.0 ms; SDP 2 records; 10 of 10; all counters 0 |
| counters over both runs | `rx_overruns` 0 before and after on both boards; `get_stat` without an error field; socket queue drops 0. The Pi 3 B's own 115200 line is the slower side of every exchange, hence the 47 ms against 15 to 21 ms to the phone |
| pairing: `hcsecd` with a PIN on both boards, `link-test.sh -a <peer>`, 3000000 | 9 of 9 checks: pairing 1 of 1, `l2ping` with authentication 1000 of 1000 (mean 44.0 ms), `sdpd` started, `cycleUnderTraffic` 10 of 10. The peer's `hcsecd` answered one PIN request and stored one link key |
| reconnect on the stored key, `l2ping -c 20 -f`, three times with 40 s idle between | 20 of 20 each (means 62.7, 303.5, 65.1 ms); `hcsecd` of the Pi 5: PIN requests 0, link key requests 3 |
| inquiry | the Pi 5 finds the Pi 3 B in 7 of 10 (2 of 5, then 5 of 5, peer inquiry scan on); the Pi 3 B finds the Pi 5 in 4 of 5 (inquiry scan switched on for the test) |
| `sdpcontrol browse`, both directions | 3 of 3 each, 2 records |

The 12 missing replies of the earlier run to a phone did not recur: no reply was lost at either speed (0 of 1000 twice, and 0 of the 2210 flood pings below) and no counter moved. Nothing on the Pi 5's UART, `ng_h4` or HCI path lost packets in these runs; the earlier loss is not explained **[U]**.

`l2ping -f` flood at 3000000, `afe` 0 against `afe` 1 (`afe_state` "on: mcr 0x28"):

| Size | `afe` 0 | `afe` 1 |
| --- | --- | --- |
| 64 bytes | 1000 of 1000, mean 28.6 ms | 1000 of 1000, mean 45.9 ms |
| 672 bytes | 1000 of 1000, mean 142.5 ms | 1000 of 1000, mean 145.3 ms |
| 4096 bytes | 200 of 200, mean 773.4 ms | 200 of 200, mean 777.9 ms |
| 65531 bytes (the `l2ping` maximum) | 10 of 10, mean 11.6 s | 10 of 10, mean 11.6 s |

About 7.4 minutes of traffic per mode, 2.26 MB received and 2.25 MB sent on the `ng_h4` node in each, `rx_overruns` 0 in all eight snapshots, no error field. No difference between the modes except the 64-byte mean, which is not explained; the larger sizes agree. The Pi 3 B's line limits the throughput to about 5.6 KB/s each way, so this does not load the Pi 5's 3000000 line near its limit and U15 stays open. An RFCOMM transfer with `afe` 0 and 1 was not run (no RFCOMM server between two FreeBSD boards, [freebsd-bug-rfcomm-listener.md](freebsd-bug-rfcomm-listener.md)).
