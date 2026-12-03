# Pi 5: can a loadable module give FreeBSD a tty for the radio's UART and a way to drive BT_ON

On the Raspberry Pi 5 the Bluetooth radio sits on `uarta`, a `brcm,bcm7271-uart` inside the BCM2712, and its power line `BT_ON` is GIO pin 29 of a `brcm,bcm7445-gpio` block. FreeBSD 15.1 GENERIC has no driver for either, and the project's Pi 5 boots through UEFI with ACPI tables that describe neither ([hardware.md](hardware.md), section 6). This document asks whether loadable modules can fill the gap on GENERIC, and sketches the smallest set. Read on 2026-12-03, from sources only. No board or LAN host was contacted, no register was read, no code was written.

## Sources and marks

| Mark | Meaning |
| --- | --- |
| **[F]** | FreeBSD 15.1-RELEASE-p7 sources, read-only checkout at `bb03631` (`sys/`, `stand/`); `file:line` |
| **[L]** | Linux. `torvalds/linux` `master`: `drivers/tty/serial/8250/8250_bcm7271.c` and `8250_port.c` at `4dd10fbb` (author date 2026-10-29), `drivers/gpio/gpio-brcmstb.c` at `f34775c0` (2026-11-12). Raspberry Pi tree `raspberrypi/linux` `rpi-6.18.y` at `981620d5` (2026-12-02): `bcm2712.dtsi`, `bcm2712-ds.dtsi`, `bcm2712-rpi-5-b.dts`, `drivers/pinctrl/bcm/pinctrl-brcmstb*.{c,h}` (named `rpi:`). Read for facts, no code taken |
| **[R]** | the Wi-Fi driver's repository (`rpi4-wifi`, file named): `driver/cywfm_gio.c`, `driver/cywfm_wlonrule.h`, `docs/pi5.md`, `docs/pi5-wlon-design.md`, `docs/boards.md` |
| **[P]** | Raspberry Pi and UEFI firmware sources: `worproject/rpi5-uefi` README; Raspberry Pi `config.txt` documentation (`config_txt.html#gpio-control`); `uefi:` as in [hardware.md](hardware.md) |
| **[U]** | unverified; the read-only probe that settles it is given |

Facts only. Nothing here recommends a vendor or product.

## 1. Is `bcm7271-uart` close enough to ns8250

**Yes for the 16550 core; the extras can be ignored, three details need care.**

- Linux registers it as a 16550 port: `PORT_BCM7271`, FIFO 32, `tx_loadsz` 32, flags `UART_CAP_FIFO | UART_CAP_AFE` (`8250_port.c:306-313`), through `serial8250_register_8250_port` with `regshift` 2 and `UPIO_MEM32` (`8250_bcm7271.c:1038-1039`), so registers sit at `n << 2`, accessed 32 bits wide **[L]**. The Pi 5 tree: `reg = <0x7d50c000 0x20>`, `reg-shift 2`, `reg-io-width 4`, `clock-frequency 96000000`, `uart-has-rtscts`, `auto-flow-control`, `skip-init` (`rpi: bcm2712.dtsi:280-289`, `bcm2712-ds.dtsi:370-374`, `bcm2712-rpi-5-b.dts:395-402`) **[L]**.
- FreeBSD takes shift and width as arguments of `uart_bus_probe(dev, regshft, regiowidth, rclk, rid, chan, quirks)` (`uart_core.c:495-545`, `uart_bus.h:147`) and `uart_getreg` has a 4-byte case (`uart.h:56-70`) **[F]**. `uart_ns8250_class` (`uart_dev_ns8250.c:480-489`) is a plain 16550 class with no quirk of its own for this part **[F]**.
- Clock and divisor: `ns8250_divisor` rounds `rclk / (16 * baud)` and refuses an error beyond `UART_DEV_TOLERANCE_PCT` (`uart_dev_ns8250.c:165-185`) **[F]**. At 96 MHz: 115200 gives divisor 52 (115385, +0.16 %), 3000000 gives 2 (exact), 4000000 would need 1.5 and is refused. `rclk` must be passed in (96 000 000); the class default is `DEFAULT_RCLK` **[F]**. Whether the block really runs at 96 MHz when the OS starts: **[U1]**.
- FIFO: `ns8250_bus_probe` measures the depth in loopback and sets `sc_rxfifosz`; `sc_txfifosz` is forced to 16 (`uart_dev_ns8250.c:873-1005`) **[F]**.
- Ignorable extras **[L]**: the baud mux (`sw_baud` clock, rate table 81/108/64/48 MHz, `8250_bcm7271.c:193-205,707-772`; on the Pi 5 the clock is a `fixed-clock` of 96 MHz, `rpi: bcm2712.dtsi:43-48`, so there is nothing to switch); DMA (needs the regions `dma_rx`, `dma_tx`, `dma_intr2`, `dma_arb` and a `dma` IRQ; the probe accepts `uart` alone, `8250_bcm7271.c:966-1000`, and the Pi 5 node has `reg-names = "uart"` only); the false receive-timeout workaround (`brcmuart_handle_irq`, 791-836): FreeBSD's `ns8250_clrint` already reads RBR on a receive-timeout interrupt with no data (`uart_dev_ns8250.c:114-132`, called when `ipend == 0` at 829) **[F]**.
- Not ignorable. (a) `ns8250_probe` returns `ENXIO` if MCR bit 7 or 5 is set (`uart_dev_ns8250.c:355`); bit 5 is the auto-flow-control bit (`UART_CAP_AFE`), and `skip-init` plus `auto-flow-control` suggest the firmware may leave it set: a module must clear MCR before calling `uart_bus_probe` **[F][L]**, state **[U3]**. (b) Hardware flow control: the FreeBSD code that would set `sc_hwiflow`/`sc_hwoflow` is compiled out (`#if 0`, `uart_dev_ns8250.c:1007-1018`), `ns8250_bus_probe` runs `ns8250_init` which writes MCR with DTR and RTS only, and `ns8250_bus_attach` caches that value (`:590`): AFE is off, and RTS/CTS would be the tty layer's software handling. Setting AFE needs a class that overrides the attach and setsig methods (kobj), a later row **[F]**. (c) the radio's speed after the patch (3 Mbaud, `max-speed` in the node) depends on (a) and on 1, not on the driver.

**Answer.** `uart_ns8250_class` can drive it with shift 2, width 4, rclk 96 MHz, provided MCR is cleared first. No baud mux, no DMA.

## 2. How a device instance can appear on GENERIC with ACPI

Facts used by every route:

- uart(4) is a leaf with two bus attachments, `uart_bus_acpi.c` (`DRIVER_MODULE(uart, acpi ...)`, 108) and `uart_bus_fdt.c` (`simplebus`, `ofwbus`, 301-302), and each matches children against a table built from a **linker set**: `uart_acpi_class_and_device_set` (`uart_cpu_acpi.h:62-64`, walked at `uart_bus_acpi.c:70`), `uart_fdt_class_and_device_set` (`uart_cpu_fdt.h:39-41`, `uart_bus_fdt.c:107`) **[F]**.
- A KLD cannot add to those sets after boot. `SET_FOREACH` runs between `__start_set_X` and `__stop_set_X`, weak symbols bound when the kernel is linked (`sys/linker_set.h:67-108`); the kernel linker looks up only `sysinit_set`, `sysuninit_set`, `sysctl_set` and the module metadata set in a loaded file (`kern_linker.c:205,260,317,407`) **[F]**. So `UART_ACPI_CLASS_AND_DEVICE` in a module has no effect. `UART_CLASS` (`uart_bus.h:73`) is only used for parsing console strings (`uart_subr.c:65`) **[F]**.
- What a KLD can use: the global symbols `uart_bus_probe`, `uart_bus_attach`, `uart_bus_detach`, `uart_bus_resume`, `uart_driver_name` (`uart_bus.h:140-147`, `uart_core.c:54`) and `uart_ns8250_class`, which GENERIC links in (`device uart_ns8250` through `arm64/conf/std.al:16` and others) **[F]**. A module's driver can therefore be a copy of `uart_bus_acpi.c`'s method table: probe sets `sc->sc_class = &uart_ns8250_class` and calls `uart_bus_probe(dev, 2, 4, 96000000, 0, 0, 0)`; attach is `uart_bus_attach`. Named `uart_driver_name` it joins devclass `uart`, gets the next unit and the tty names `ttyuN`/`cuauN` (`uart_tty.c:431`) **[F]**.

| Route | What exists in 15.1 | What is missing | Verdict |
| --- | --- | --- | --- |
| (a) module with `identify` adding a child of `nexus0` | `DEVICE_IDENTIFY` runs when a driver is added to a bus (`subr_bus.c:3890-3899`, then `device_probe_and_attach` of new children). arm64 `nexus_add_child` (`nexus.c:212-228`), `bus_set_resource` on a nexus child (`nexus.c:156` -> `bus_generic_rl_set_resource`), and `nexus_alloc_resource` takes the default range from that list for direct children (`nexus.c:249-270`). Memory resources are mapped on activation (`nexus.c:339-377`). Precedent: `cywfm` adds a child of `nexus0` with a memory range under UEFI/ACPI **[R: `cywfm_gio.c:165-195`]**, compiled but never run **[R]** | no UART-specific code; the interrupt (below); the guards (board and firmware identity) | **Feasible. Taken.** |
| (b) device hints | `hint.uart.N.*` is read through `resource_*_value` by drivers whose device already exists. `acpi_hint_device_unit` (`acpi.c:1229-1256`) only gives a unit number to a child the namespace produced; nexus attach calls `bus_identify_children` only (`nexus.c:194`) and neither it nor `acpi.c` calls `bus_enumerate_hinted_children` (defined at `subr_bus.c:5332`) | any code that turns a hint into a device on arm64 | **No.** Hints cannot create the device |
| (c) SSDT overlay from the loader | `loader.conf` `acpi_dsdt_load` loads `/boot/acpi_dsdt.aml` as module type `acpi_dsdt` (`stand/defaults/loader.conf:78-80`); `AcpiOsTableOverride` serves it for the **DSDT only**, the SSDT branch is `#ifdef notyet` and returns `AE_SUPPORT`, and a DSDT override sets `AcpiGbl_DisableSsdtTableInstall` (`dev/acpica/Osd/OsdTable.c:65-107`); `AcpiOsPhysicalTableOverride` returns `AE_SUPPORT` (`:111-117`) **[F]** | an SSDT path; so the whole DSDT of the board would be dumped, edited, recompiled and shipped, per firmware release | **Possible, fragile, no module for the tty.** An edited DSDT with `_HID "APMC0D08"` (`uart_dev_ns8250.c:506`: ns8250 class, shift 2, width 4), a `QWordMemory` range (ADDRESS64 is handled, `acpi_resource.c:364-395`), `Interrupt()` (`:104,169`) and `_DSD` `clock-frequency` (read at `uart_bus_acpi.c:96-100`, `acpi.c:1949-1964`) would attach with no code. The MCR hazard of section 1 stays. BT_ON would still need a module: FreeBSD has no userland that evaluates AML for a script. Second choice, only if (a) fails |
| (d) device tree boot | The firmware has a `System Table Mode` setting under `Device Manager` -> `Raspberry Pi Configuration` -> `ACPI / Device Tree`; its DTB "is meant for the RPi downstream 6.1.y kernel" **[P: `rpi5-uefi` README:70,86-87]**. uart(4) matches `ns16550`/`ns16550a` only (`uart_dev_ns8250.c:526-531`); a module could add `DRIVER_MODULE(uart, simplebus ...)` matching `brcm,bcm7271-uart` **[F]** | in FreeBSD: `bcm2712`, `bcm7271`, `bcm7445`, `brcmstb` occur nowhere under `sys/dev`, `sys/arm64`, `sys/arm`; no driver for the BCM2712 SD host, PCIe root or RP1 USB, which UEFI/ACPI mode gives the board today (README:82 lists USB, SD, PCIe for ACPI) | **No.** It trades the tty for the USB, Wi-Fi and storage the board is tested with; state of GIC, timer and console in that mode **[U11]** |

**The interrupt.** `interrupts = <GIC_SPI 276 IRQ_TYPE_LEVEL_HIGH>`, parent `gicv2` (`rpi: bcm2712.dtsi:286`, `:11`) **[L]**. Under ACPI the GSI is SPI + 32 = 308 (0x134). Cross-check: `sdio2` is SPI 274 (`rpi: bcm2712.dtsi:322`) and the board's DSDT gives `SDC1` GSI 0x132 = 306 **[R: `docs/pi5.md:32`]**; the GIC base in the MADT **[U2]**. A module gets the INTRNG number with `acpi_map_intr(child, 308, NULL)` (`acpi_resource.c:194-216`; with a NULL handle it defaults to level, active high, then `ACPI_BUS_MAP_INTR` on the parent, `nexus_acpi_map_intr`, `nexus.c:650-673`), stores it with `bus_set_resource(child, SYS_RES_IRQ, 0, irq, 1)`, and `uart_bus_attach` allocates it; `nexus_setup_intr` calls `intr_setup_irq` (`nexus.c:289-305`) **[F]**. That the line is delivered and not owned by the VPU firmware: **[U5]**.

**Answer.** Route (a) works with symbols and interfaces that exist; (b) cannot; (c) works for the tty without a module but replaces the firmware's DSDT; (d) costs the rest of the board.

## 3. BT_ON on GIO 29

- **Path.** The same as WL_ON in `cywfm_gio.c`: a child of `nexus0` reserves `0x107d508500`-`0x107d50851f` (bank 0) in nexus's memory manager, `bus_read_4`/`bus_write_4` on DATA (+0x04) and IODIR (+0x08), bit 29 **[R: `cywfm_gio.c:165-215`, `cywfm_wlonrule.h:43-47`]**. ACPI offers nothing: the DSDT has one GPIO `OperationRegion`, `SDC0`'s over GIO_AON **[R: `docs/pi5-wlon-design.md:84`]**.
- **Registers.** Per bank eight words, ODEN, DATA, IODIR, EC, EI, MASK, LEVEL, STAT, bank n at `n * 0x20` (`gpio-brcmstb.c:15-36`); the driver says "have data reg, no set/clear regs, and direction bits have 0 = output and 1 = input" (`:712-715`) **[L]**. There is no write-1-to-set register; every change of an output is a read-modify-write of the whole DATA word, which also holds `WL_ON` (bit 28) and the power-button input (bit 20) **[L][R]**.
- **The race.** Linux does the same read-modify-write (`brcm,gpio-direct`, `rpi: bcm2712-ds.dtsi:366-368`; the commit history is in **[R: `docs/pi5-wlon-design.md:64`]**), and the Wi-Fi module does it inside `spinlock_enter()`, which excludes only the local CPU (`cywfm_gio.c:204-218`) **[R]**. No lock can exclude another CPU's writer that is not in the same module, and nothing excludes the VPU firmware (**[U8]**, as in the Wi-Fi notes). Safe arrangement, in order of cost:
  1. **One owner of the bank.** A single module holds the reservation and a spin mutex around read, store, read-back (the checked write of `cywfm_gio.c:204-218`), and exposes pin 29 through `gpio(4)` (`gpio_if.m`: `pin_max`, `pin_getname`, `pin_getcaps`, `pin_getflags`, `pin_setflags`, `pin_get`, `pin_set`, `get_bus`; `gpiobus_add_bus`, `gpiobus.c:315-326`; `gpioc` is added by gpiobus attach, `:592`, `gpioc.c:1085`). GENERIC has `device gpio` (`arm64/conf/std.dev:24`) **[F]**. Pins other than 29 report no capabilities, so `gpioctl` cannot touch `WL_ON`. This is the interface the project's rc script already uses for the other boards (`rpibt_gpio_device`, `rpibt_power_pin`, `rc.d/rpibt`).
  2. **Without the Wi-Fi project changing, the two modules exclude each other.** The Wi-Fi module reserves the range only for its bring-up stage and fails with a logged reason if it cannot (`cywfm_gio.c:20-23`, guard 5), and it refuses to run when a device of devclass `gpio` is attached (`cywfmGioGpioAttached`, `:94-110`, guard 4) **[R]**. With the owner module loaded, `cywfm`'s `hw.cywfm.pi5_wl_on` path stays off and the line stays as the firmware set it; safe, but no WL_ON power cycling while the Bluetooth module is loaded.
  3. **Shared use** needs the Wi-Fi module to drive `WL_ON` through `GPIO_PIN_SET` of the owner. That is a change in the other repository and the owner's decision; nothing here depends on it.
- **Pin mux of GIO 24-27.** Four-bit fields, eight pins per word, at `0x107d504100` + word `muxreg * 4`: pins 24-27 are `GPIO_REGS(24..27, 3, 0..3, ...)`, i.e. word +0x0c, bits 3:0, 7:4, 11:8, 15:12; pin 29 (`func gpio`, fsel 0) bits 23:20 of the same word, pin 28 bits 19:16 (`pinctrl-brcmstb-bcm2712.c:126-160`, `pinctrl-brcmstb.h:26-32`; block `reg = <0x7d504100 0x30>`, `rpi: bcm2712.dtsi:263-266`) **[L]**. `uart0` is fsel 3 on pin 24 and fsel 4 on pins 25-27 (`pinctrl-brcmstb-bcm2712.c:541-544`; fsel = position in the list, `pinctrl-brcmstb.c:100-110`) **[L]**. Pulls (none, up, none, up) are in the pad words (`rpi: bcm2712-ds.dtsi:324-345`) **[L]**.
- **Who sets the mux under UEFI.** The firmware's `Peripherals.c:67-94` sets the function of AON 5 and GIO 28, 30-35 only ([hardware.md](hardware.md) section 3.3, from `uefi: Peripherals.c`) **[P]**; 24-27 and 29 are not in that list. The VPU boot firmware applies `gpio=` lines of `config.txt` before the OS (pin sets, modes `ip op a0-a5 dh dl pu pd np`, "no direct effect on the kernel") **[P: `config_txt.html#gpio-control`]**, and may leave state from its own use of the pins **[U10]**. If the function of 24-27 is not `uart0` at OS start, either a `config.txt` `gpio=` line (code letters for this chip's fsel 3 and 4 **[U12]**) or a read-modify-write of word +0x0c by the module, which shares that word with pins 28 and 30-31 (WL_ON and the SD pins): the same single-owner rule applies, and the write would be one checked store at attach.

**Answer.** Reachable the same way as WL_ON; no atomic or set/clear register exists; one owner module with a mutex, presented as `gpio(4)`, is the safe form; mixing with the Wi-Fi module's own mapping is excluded by the existing reservation and guard until that project chooses to use the owner.

## 4. Design sketch

Two modules, no kernel change, one file set each (names provisional):

1. **GIO module.** `DEVICE_IDENTIFY` on `nexus` with guards (SMBIOS product `Raspberry Pi 5 Model B`, UEFI vendor and version on a list, bank range reservable, no other `gpio` device); child reserves bank 0; attach reads DATA and IODIR once and logs them; requires bit 29 an output (it never writes IODIR); registers a `gpio` driver (`gpiobus_add_bus`), pin 29 named `BT_ON`, other pins no capabilities; `pin_set` is the checked read-modify-write under a spin mutex; check mode (loader tunable) reads and logs only. Detach leaves the line as it is.
2. **UART module.** Same guards; `identify` adds a `uart` child of `nexus0` with memory `0x107d50c000` size 0x20 and IRQ from `acpi_map_intr(.., 308, NULL)`; driver `probe`: map, write MCR 0, release, `sc_class = &uart_ns8250_class`, `uart_bus_probe(dev, 2, 4, 96000000, 0, 0, 0)`; `attach` = `uart_bus_attach`. Result `/dev/ttyuN` and `/dev/cuauN`, `N` = 1 (`uart0` is the console PL011, `hw.uart.console` untouched).
3. **Mux**, only if [U10] shows 24-27 not at `uart0`: one checked store of word +0x0c at the UART attach, taken through the GIO module's owner so only one module maps the pin controller; or `gpio=` lines in `config.txt`.
4. **Flow control**: a derived class (kobj) that sets AFE in MCR after attach and keeps it in `ns8250->mcr`; only after the radio answers at 115200.
5. **rc script**: `rpibt_tty=/dev/cuau1`, `rpibt_gpio_device=/dev/gpiocN` (unit by attach order, found by the pin name `BT_ON`), `rpibt_power_pin=29`, no power flags; `rpibtpower` and the HCI chain are unchanged.
6. **Order**: GIO module, then UART module, then `service rpibt`. Unload in reverse; neither lowers the line.
7. **Not in scope**: interrupts on GIO, other GIO pins, the 32 kHz clock (**[U9]** in hardware.md), a kernel patch, DSDT replacement.
8. **Fallback**: route (c) for the tty only, if (a) fails on the board.

### Unknowns only a board answers

| Id | Question | Read-only probe (no `/dev/mem`, no `dd`; `docs/boards.md:214` [R]) |
| --- | --- | --- |
| U1 | `uarta` clock at OS start (96 MHz?) | none by software before the radio; settled by the first HCI exchange at 115200: the reset event arrives only if the divisor is right |
| U2 | Tables: any SSDT, any extra device, MADT GIC and GSI base | `acpidump -dt \| grep -i -E 'uart\|107d5\|APMC\|PNP05\|SSDT\|Gpio'`, `acpidump -t` (MADT), `devinfo -rv`, `devinfo -u \| grep 107d5` |
| U3 | MCR, LCR, IER of `uarta` left by the firmware (AFE set?) | the UART module's check mode: three 32-bit reads through a kernel mapping (`bus_read_4`, the access `rp1fan` already makes on this board, `rpi4-wifi/docs/pi5-wlon-design.md:86`), no read of RBR, IIR or LSR |
| U4 | Does `uart_bus_probe` pass on this block (loopback, FIFO count) | UART module with probe only; `devinfo -rv`, `dmesg` |
| U5 | GSI 308 delivered; shared or masked by the VPU | `vmstat -i` after attach and a loopback transfer; `devinfo -rv` for the IRQ resource |
| U6 | `gpiobus` and `gpioc` attach under a `nexus` child on this kernel | GIO module in check mode with the provider registered but `pin_set` refusing writes; `gpioctl -l`, `ls /dev/gpioc*` |
| U7 | DATA and IODIR of bank 0: level and direction of 29 at boot | GIO module check mode (words logged with bit 29, as `cywfm` mode 1 would); never `dd` |
| U8 | Does the VPU firmware write bank 0 at run time | two logged reads of DATA seconds apart with the radio idle; the Wi-Fi notes have no answer either |
| U9 | Does `acpi_dsdt_load` take effect on this loader and board (fallback only) | `kenv`; `acpidump -dt`; no test until needed |
| U10 | Function of GIO 24-27 and 29 at OS start | read of the pin-controller word +0x0c by the GIO module in check mode; `config.txt` of the FAT partition read as a file; the DTB there read with `fdtdump` as a file |
| U11 | What FreeBSD does in `Device Tree` mode on this firmware | none read-only (a firmware setting change); paper only, see (d) |
| U12 | `config.txt` code letters (`a0`-`a5`) for fsel 3 and 4 on this chip | none; only relevant if the module does not write the mux |
| U13 | Unit numbers: `uart1`, `gpiocN` | `devinfo`, `ls /dev/cuau* /dev/gpioc*` after load |

## 5. Effort in sessions

Rows a later session can take one at a time (size, model):

| Row | Size | Model |
| --- | --- | --- |
| 1. Board, read-only: U2, U13 and the files of the FAT partition (`config.txt`, DTB, `devinfo`, `acpidump`, `kenv`, `vmstat -i`, `kldstat`); no module loaded; write the results into this file | S | Sonnet |
| 2. GIO module, check mode only: guards as pure functions with host tests, reservation, one read of DATA, IODIR and pin-controller word +0x0c, log; no write path; U7, U8, U10 | M | Opus |
| 3. UART module, probe and attach only: identify, resources, MCR clear, `uart_bus_probe`/`attach`, loopback; no radio power; U3-U5 | M | Opus |
| 4. GIO module write path and `gpio(4)` provider: pin 29 only, checked store under a mutex, 10 low/high cycles read back; U6 | M | Opus |
| 5. Mux step (only if U10 needs it) and AFE class; first HCI reset at 115200 through the existing chain; U1, U12 | M | Opus |
| 6. rc script and docs for the Pi 5 profile: `rpibt_*` defaults by board, README, CHANGELOG, man page, install steps with the way back | S | Sonnet |
| 7. Radio on the Pi 5, 10 cycles with the patch and `hccontrol read_bd_addr` (the open Pi 5 row of `BACKLOG.md`, narrowed to this) | M | Sonnet |

About seven sessions, two of them small. A request to the Wi-Fi project to drive `WL_ON` through the owner is the owner's decision and not a row.

**First row, exact scope.** On the Pi 5, with the owner present, no module load, no `config.txt` change, no `/dev/mem`: run and save `uname -a`, `kenv | grep smbios`, `acpidump -dt`, `acpidump -t` (MADT), `devinfo -rv`, `devinfo -u`, `vmstat -i`, `sysctl kern.conftxt | grep -i -E 'uart|gpio'`, `ls /dev/cuau* /dev/ttyu* /dev/gpioc*`; copy `config.txt` and the DTB from the FAT partition as files and read the latter with `fdtdump`; answer U2 and U13 and the part of U10 that `config.txt` shows; replace the matching `[U]` in this file with `[R]` facts, and delete or rewrite the sections the facts overturn.
