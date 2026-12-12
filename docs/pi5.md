# Pi 5: a tty for the radio's UART and BT_ON from rpigio

On the Raspberry Pi 5 the Bluetooth radio sits on `uarta`, a `brcm,bcm7271-uart` inside the BCM2712, and its power line `BT_ON` is line 29 of the GIO block (`brcm,brcmstb-gpio`), both as the board's own DTB file describes them. FreeBSD 15.1 GENERIC has no driver for either, and the project's Pi 5 boots through UEFI with ACPI tables that describe neither (section 6; [hardware.md](hardware.md), section 6). Sections 1 and 2 give the facts a UART module needs, section 3 where BT_ON comes from (the `rpigio` module of spagu/freebsd-rpi-soc, not this repository), section 4 the module this repository wrote for the UART (`driver/rpi5bt`, `rpi5bt.ko`, [rpi5bt(4)](../man/rpi5bt.4)), section 5 what is left, section 6 what the board's tables and files say.

**State.** `rpi5bt.ko` is the UART part only. Its kernel-independent rules have host tests, and it builds and loads on the Pi 5. Measured there (section 6, "Loading the module"): in check mode it reads the UART's registers; in use mode uart(4) attaches to the block as `uart1` with `/dev/cuau1`, the block passes the 16550 probe, and its interrupt arrives. The radio does not answer on that tty at 115200 or at 3000000, so the Bluetooth link is not up on the Pi 5. Statements marked **[C]** describe code that has not been run.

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
- Clock and divisor: `ns8250_divisor` rounds `rclk / (16 * baud)` and refuses an error beyond `UART_DEV_TOLERANCE_PCT`, 3.0 % (`uart_dev_ns8250.c:73,165-185`) **[F]**. At 96 MHz: 115200 gives divisor 52 (115385, +0.16 %), 1500000 gives 4, 3000000 gives 2 (both exact), 921600 and 4000000 are refused; `rpi5btDivisor` repeats the rule and `tests/test_rpi5btrule.c` checks these numbers **[C]**. `rclk` must be passed in; the class default is `DEFAULT_RCLK` **[F]**. Whether the block runs at 96 MHz when the OS starts is **[U1]**: the divisors above only matter once the radio answers, and it has not.
- FIFO: `ns8250_bus_probe` measures the receive depth in loopback and sets `sc_rxfifosz`; `sc_txfifosz` is forced to 16 (`uart_dev_ns8250.c:873-1005`) **[F]**.
- A receive-timeout interrupt with no data: `ns8250_clrint` reads RBR when IIR says receive timeout and LSR shows no data (`uart_dev_ns8250.c:114-132`, called when `ipend == 0` at 829) **[F]**, so a spurious timeout does not wedge the handler, whatever the block does.
- Not ignorable. (a) `ns8250_probe` returns `ENXIO` if MCR bit 7 or 5 is set (`uart_dev_ns8250.c:355`) **[F]**. The DTB's `skip-init` and `auto-flow-control` **[B]** suggest the boot firmware leaves the block set up, perhaps with flow control on; MCR reads 0x00 at OS start (section 6), so the clearing found nothing to clear on this boot. The module clears exactly those two bits before the probe, with one store and only if one is set (`rpi5btMcrSanitise`, host-tested; `rpi5bt_uart.c`) **[C]**. (b) Hardware flow control: the FreeBSD code that would set `sc_hwiflow`/`sc_hwoflow` is compiled out (`#if 0`, `uart_dev_ns8250.c:1007-1018`), `ns8250_bus_probe` runs `ns8250_init`, which writes MCR with DTR and RTS only, and `ns8250_bus_attach` caches that value (`:590`) **[F]**: the tty runs without hardware flow control by default. The module's answer, behind `hw.rpi5bt.afe` (default 0), is a class of its own (section 4, "Flow control") **[C]**; which MCR bit enables auto flow control on this block is in no public document, and the module assumes bit 5, the bit `ns8250_probe` already refuses **[U15]**. (c) The radio's speed after the patch: the DTB's `bluetooth` child has `max-speed` 3 000 000 **[B]**; reaching it depends on (a) and on U1.

**Answer.** `uart_ns8250_class` with shift 2, width 4 and `rclk` 96 MHz, MCR bits 7 and 5 cleared first, is what the module does, and uart(4) accepts the block that way **[B]**. Whether bytes leave and arrive on the radio's pins is open (section 5).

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

**The interrupt.** The DTB gives `interrupts = <0 0x114 4>` for `uarta` **[B]**: cell 0 is `GIC_SPI` (0) and cell 2 `IRQ_TYPE_LEVEL_HIGH` (4) (`sys/contrib/device-tree/include/dt-bindings/interrupt-controller/arm-gic.h:13`, `irq.h:17`) **[F]**, so SPI 276. On this board GSI = SPI + 32 (section 6: `URT0` and `SDC1` both check out) **[B]**, so GSI 308. A module gets the INTRNG number with `acpi_map_intr(child, 308, NULL)` (`acpi_resource.c:193-216`: with a NULL handle level, active high; then `ACPI_BUS_MAP_INTR` on the parent, `nexus_acpi_map_intr`, `nexus.c:650-673`, which allocates an entry with `intr_map_irq`), stores it with `bus_set_resource(child, SYS_RES_IRQ, 0, irq, 1)`, and `uart_bus_attach` allocates it; `nexus_setup_intr` calls `intr_setup_irq` (`nexus.c:289-305`) **[F]**. `intr_unmap_irq` frees the entry again (`subr_intr.c:1758-1773`) **[F]**. The line is delivered: `vmstat -i` lists `gic0,s276: uart1` and its count rises with transmits **[B]**. Receive interrupts have not been seen, because the radio has not answered.

**Answer.** Route (a) works with symbols and interfaces that exist; (b) cannot; (c) works for the tty without a module but replaces the firmware's DSDT; (d) costs the rest of the board.

## 3. BT_ON on GIO 29

BT_ON is provided by the `rpigio` module of spagu/freebsd-rpi-soc (`driver/rpigio/`, `man/rpigio.4`, `docs/modules.md` in that repository), which this repository only uses. Its facts, **measured** on the Pi 5 by that repository (not re-run here):

- `rpigio` loads on the Pi 5 only and attaches as devclass `gpio` (`gpio0`, `gpiobus0`, `/dev/gpioc0`; the unit depends on other gpio controllers). The tunable `hw.rpigio.write` is 0 (check mode: stores fail with `EIO`) or 1 (use mode); `dev.gpio.N.state` says what it did.
- At boot the direction word of bank 0 reads `0xefffffff`: pin 28 (`WL_ON`) is an output, pin 29 (`BT_ON`) an input, pin 20 (`PWR_GPIO`) an input. The first `GPIO_PIN_SETFLAGS` to output on pin 29, or the first store to it, sets data bit 29 to 0 and then clears only direction bit 29 (word `0xcfffffff`), read back and checked. An output never goes back to input (`EINVAL`). Other pins report no capabilities.
- BT_ON power cycles through `rpibtpower`: 10 of 10 cycles measured there.

`rpibtpower` sets "output" and then the level (`tools/rpibtpower.c`, `driveLevel`), which fits that order **[C]**. **Measured here** on the Pi 5 (FreeBSD 15.1-RELEASE-p7, `rpi5bt.ko` not loaded): `rpi5bt.ko` and the tools build with `-Werror` and no warning; with `rpigio` loaded (`hw.rpigio.write=1`) `gpioctl -l` lists pin 29 `BT_ON` on `/dev/gpioc0`; `rc.d/rpibt onestart` with `rpibt_gpio_device=/dev/gpioc0 rpibt_power_pin=29` failed at the patch stage 5 of 5 times (no `/dev/cuau1`), each time with pin 29 reading 0 afterwards, `dev.gpio.0.state` "attached", direction word `0xcfffffff`; `onestop` and `kldunload rpigio` succeeded. The direction word was already `0xcfffffff` when this run started (an earlier use of `rpigio` had switched bit 29), so the boot value `0xefffffff` is not re-measured here. `rpigio` has no `dev.gpio.N.pin.P.function` sysctl, so the pin guard of `rc.d/rpibt` does not check pin 29 on the Pi 5; that is intended.

**WL_ON.** Pin 28 shares the 32-bit data word with BT_ON. This repository never stores to it, and `rc.d/rpibt` has no reason to: the rule of the Wi-Fi project's tests applies on the Pi 5 too, where the Wi-Fi link is the board's only network.

**Pin function of 24-27 and 29.** The DTB's pin controller is `/soc/pinctrl@7d504100`, `brcm,bcm2712-pinctrl`, with groups `uarta_24_pins` (gpio24 rts, gpio25 cts with pull-up, gpio26 txd, gpio27 rxd with pull-up, function `uart0`) and `bt_shutdown_pins` (gpio29, function `gpio`) **[B]**. The register layout of this block is not public **[U12]**; no module of this repository reads or writes it. The firmware's `Peripherals.c:67-94` sets the function of AON 5 and GIO 28, 30-35 only ([hardware.md](hardware.md) section 3.3, from `uefi: Peripherals.c`) **[P]**; the VPU boot firmware applies `gpio=` lines of `config.txt` before the OS **[P: `config_txt.html#gpio-control`]**; this board's `config.txt` has none (section 6). What the boot firmware leaves on pins 24-27 is **[U10]**.

**Answer.** BT_ON on the Pi 5 is a gpio(4) pin from `rpigio`; this repository's part is the rc script and the UART.

## 4. The module: `rpi5bt.ko`

One module for the UART. It was a UART part and a GIO part; the GIO part is gone (section 3). Its tunable `hw.rpi5bt.gio` and state `hw.rpi5bt.gio_state` no longer exist: a loader.conf that sets `hw.rpi5bt.gio` has no effect now except one line in the kernel log at load naming `rpigio`, which BT_ON needs instead **[C]**.

| File | Role | State |
| --- | --- | --- |
| `driver/rpi5bt/rpi5btrule.c` | modes, guards (SMBIOS product, firmware list, SKU revision code, ACPI), state texts | host-tested, `tests/test_rpi5btrule.c`, 100 % lines |
| `driver/rpi5bt/rpi5btregs.c` | ACPI address from the DTB address, GSI from SPI, UART register offset, MCR clearing, divisor as `ns8250_divisor` | host-tested, same test, 100 % lines |
| `driver/rpi5bt/rpi5bt.c` | sysctl node, tunables, guard facts from `kern_getenv`, nexus child add/delete, check-mode reads | header-checked |
| `driver/rpi5bt/rpi5bt_uart.c` | UART part: identify, check, resources, MCR clear, probe/attach on uart(4) | header-checked |
| `driver/rpi5bt/rpi5bt_afe.c` | UART part, flow control: the class with AFE, `hw.rpi5bt.afe`, `afe_state`, release of the class at unload | header-checked |

"Header-checked": parsed by a host compiler against the 15.1 headers with the module's generated `*_if.h` and `opt_global.h`, warnings `-Wall -Wmissing-prototypes -Wstrict-prototypes -Wcast-qual -Wundef`. The module without the GIO part builds natively on the Pi 5 without warnings; it loads and unloads cleanly (section 6, "Loading the module").

**Tunables** (loader, read at load; all default 0) and state sysctls, as in [rpi5bt(4)](../man/rpi5bt.4):

| Tunable | 0 | 1 check | 2 use |
| --- | --- | --- | --- |
| `hw.rpi5bt.uart` | nothing mapped or read | child of `nexus0`, reserve `0x107d50c000`/0x20, read MCR, LCR, IER once (no RBR, IIR, LSR), log, release, delete the child | child named `uart` with the window and GSI 308; probe clears MCR bits 7 and 5, then `uart_bus_probe(dev, 2, 4, 96000000, 0, 0, 0)`; attach is `uart_bus_attach` |

`hw.rpi5bt.afe` (0 or 1) chooses the class the UART part probes with; it matters only with `hw.rpi5bt.uart=2`.

`hw.rpi5bt.uart_state` says what happened at this load ("off", "not used: reason", "checked: ...", "attached"); `hw.rpi5bt.afe_state` says "off", "off: bad value", "on: mcr 0x.." or "not taken: wrote 0x.. read 0x..".

**Flow control** **[C]**, read against **[F]**. With `hw.rpi5bt.afe=1` the probe sets `sc_class` to `rpi5btAfeClass` instead of `uart_ns8250_class`. The class lists the exported ns8250 methods (`uart_dev_ns8250.h:48-61`), the table of `uart_dev_ns8250.c:462-477`, the way `uart_dev_snps.c:89-104` builds its class, and replaces two:

- **attach** runs `ns8250_bus_attach`, which caches MCR (`uart_dev_ns8250.c:591`); then, under the hardware spin lock, it writes the cached value with bit 5 set, reads MCR back, and keeps the bit in the cache only if DTR, RTS, OUT1, OUT2, loopback and bit 5 read back as written (`rpi5btMcrAfeOk`, host-tested). Otherwise it writes the old value back and the state says "not taken".
- **detach** clears the bit in the register and the cache, then runs `ns8250_bus_detach`.

Why nothing else is replaced: after probe, MCR is written only by `setsig`, which takes the cache and changes DTR and RTS alone (`uart_dev_ns8250.c:1088-1093`), and by `ns8250_term` for a console (`:417`); `ns8250_bus_param` writes LCR and the divisor only (`:279-321`, `:835-869`). `sc_hwiflow` and `sc_hwoflow` stay 0, as the ns8250 probe leaves them (`#if 0`, `:1007-1018`), so `uart_tty` never sends `UART_IOCTL_IFLOW` or `OFLOW` (`uart_tty.c:186-189,298-302`); their ns8250 form writes a 16650 EFR behind LCR `0xbf` (`uart_dev_ns8250.c:742-770`), which this block may not have. With the AFE bit set, the RTS bit of MCR gates automatic RTS on a 16750-style UART: `ttydev_open` raises RTS on the first open (`tty.c:328-329`), `uart_tty_close` drops it (`uart_tty.c:190-191`). Termios `CRTSCTS` plays no part; `lib/btuartline.c` clears it. Resume runs attach again (`uart_core.c:823`), which sets the bit again.

Lifetime: `uart_bus_probe` compiles the class's method cache with `kobj_init` (`uart_core.c:517`) and uart(4) never calls `kobj_delete` on its softc, so the reference count never drops. The unload handler, after the child is deleted, sets the count to 0 and calls `kobj_class_free` (`kern/subr_kobj.c:229-257`), so no cache outlives the module.

**Guards**, in order, each failure logged once with the SMBIOS strings: `smbios.system.product` is `Raspberry Pi 5 Model B`; `smbios.bios.vendor` and `smbios.bios.version` are on the list (`worproject` `v0.3`, the release whose tables section 6 read); `smbios.system.sku` is a new-style revision code of type `0x17` (Pi 5 Model B, per the revision-code table **[P]**; the board reports `0000000000D04170` **[B]**); `acpi0` is attached. Then the child, the reservation, and (use mode) the interrupt mapping **[C]**.

**Load and unload** **[C]**. The driver is `DRIVER_MODULE(..., nexus, ...)`; `identify` runs when the module is loaded (`bus_generic_driver_added`, section 2) and acts on `nexus0` only, once. Unload: `driver_module_handler` first removes the driver, detaching the device (`devclass_delete_driver`), then calls the module's event handler (`subr_bus.c:5293-5302`) **[F]**, which deletes the child and unmaps the interrupt. A child whose probe or attach failed is deleted the same way. Detach releases what attach took, in reverse; it is also the cleanup path of a failed attach. The module never touches BT_ON.

**Known leaks** **[F]**: `nexus_add_child` allocates the child's `nexus_device` (resource list) and nothing frees it on `device_delete_child` (`nexus.c:212-228`, the comment at 224). A few dozen bytes per load of a use or check mode.

**rc script.** With `rpigio` (`hw.rpigio.write=1`) and `rpi5bt` (`hw.rpi5bt.uart=2`) loaded, on a board with only the console UART and no other gpio(4) controller (section 6, U13): `rpibt_tty="/dev/cuau1"`, `rpibt_gpio_device="/dev/gpioc0"`, `rpibt_power_pin="29"`, no power flags ([rpibt(8)](../man/rpibt.8), `tests/sh/test_rcd.sh` "start, Pi 5"). The unit of `gpioc` depends on the other gpio controllers. Order: `rpigio` and `rpi5bt` loaded, then `service rpibt start`.

**Not in scope**: GIO and the pin controller (section 3), flow control driven by termios `CRTSCTS`, the 32 kHz clock (**[U9]** in [hardware.md](hardware.md)), a kernel patch, DSDT replacement.

### First session on the board

Builds on the board are allowed; loading the module needs the owner's consent in that session. Each step names the way back. Steps 1 to 4 and 6 have run (section 6); step 6 did not get an answer from the radio, so step 7 has not run.

1. Build: `make module-pi5` (needs a 15.1 source tree; `SYSDIR=` if it is not `/usr/src/sys`). Read the warnings; nothing is loaded.
2. UART check: `kenv hw.rpi5bt.uart=1`, `kldload ./driver/rpi5bt/rpi5bt.ko`, `dmesg | tail`, `sysctl hw.rpi5bt`, `kldunload rpi5bt`. Answers U3 (MCR, LCR and IER all 0x00). Expected: one line with MCR, LCR, IER; `uart_state` "checked: ...". Way back: `kldunload`; nothing was written.
3. BT_ON: load `rpigio` from spagu/freebsd-rpi-soc with `hw.rpigio.write=1`, `gpioctl -l -f /dev/gpioc0` must list pin 29 `BT_ON`; its direction word and the 10 cycles are that repository's measurements (section 3).
4. UART use: `kenv hw.rpi5bt.uart=2` (afe 0), load. Expected: `uart1` on `nexus0`, `devinfo -rv` shows the window and an IRQ, `/dev/cuau1` exists. Answers U4 (probe passed); `vmstat -i` after `rpibtprobe` on the tty (radio still off: no answer expected, but transmit interrupts) gives U5 (SPI 276 counts). Way back: `kldunload rpi5bt`; if unload hangs or panics, the board's serial console and a power cycle.
5. Power line from `rc.d/rpibt`: `rpibt_gpio_device=/dev/gpioc0 rpibt_power_pin=29`, `service rpibt onestart`, with `rpi5bt` not yet loaded the patch stage must fail after the power cycle and the unwind must leave BT_ON at 0 (`gpioctl -f /dev/gpioc0 29`). Way back: `service rpibt onestop`, `kldunload rpigio`.
6. Both, then `service rpibt onestart` with the rc.conf values above, first at 115200: U1 is answered when the reset event comes back. It did not come back; section 5 lists what is left.
7. Flow control, only after step 6 answered: `service rpibt onestop`, `kldunload rpi5bt`, `kenv hw.rpi5bt.afe=1`, load again with `uart=2` (`rpigio` loaded). Expected: `sysctl hw.rpi5bt.afe_state` says "on: mcr 0x2b" (IE, RTS, DTR and AFE; the IE and DTR bits as the ns8250 probe leaves them). "not taken: ..." answers U15 with no: stop, flow control stays off. Then `service rpibt onestart` at 115200, `hccontrol -n ubt8hci read_bd_addr`, five `onestop`/`onestart` cycles, then the same at 3000000 (`rpibt_speed`). Way back: `kldunload rpi5bt`, `kenv -u hw.rpi5bt.afe`. A hang of the first HCI command with AFE on and not without it means CTS is inactive or the bit is not AFE on this block; the serial console still answers.

## 5. What is left, in sessions

| Row | Size | Model |
| --- | --- | --- |
| 1. Find out why the radio is silent on `uart1`: whether GIO 24 to 27 carry the UART function at OS start (U10, U12), whether the radio needs its 32 kHz clock (U9) or an RTS level from the SoC before it speaks | M | Opus |
| 2. When the radio answers: `service rpibt` at 115200, then 3000000; `hccontrol read_bd_addr`; ten start and stop cycles | M | Sonnet |
| 3. Only after row 2: board session step 7, flow control with `hw.rpi5bt.afe=1`, U15, the radio at 3000000 | S | Sonnet |

A request to the Wi-Fi project to drive `WL_ON` through this gpio(4) controller is that project's decision and not a row.

### Unknowns only a board answers

| Id | Question | Probe (no `/dev/mem`, no `dd` [R: `docs/boards.md:214`]) |
| --- | --- | --- |
| U1 | `uarta` clock at OS start (96 MHz?) | the first HCI exchange at 115200: the reset event arrives only if the divisor is right. **Open**: no reply at 115200 or at 3000000, so the clock is neither confirmed nor refuted |
| U2 | Tables: any SSDT, any extra device, MADT GIC and GSI base | **[B] answered, section 6**: no SSDT, no device at `0x107d50c000` or `0x107d508500`, GIC distributor `0x107fff9000`, GSI = SPI + 32 holds |
| U3 | MCR, LCR, IER of `uarta` left by the firmware | **[B] answered**: all three read 0x00 with `hw.rpi5bt.uart=1` |
| U4 | Does the block pass `uart_bus_probe` as a 16550 (IIR, MCR, loopback FIFO count) | **[B] answered, yes**: `hw.rpi5bt.uart=2` attaches `uart1` ("16650 or compatible") |
| U5 | GSI 308 delivered; not masked or owned by the VPU | **[B] answered for transmit**: `gic0,s276: uart1` counts up after `rpibtprobe`; a receive interrupt has not been seen |
| U6 | `gpiobus` and `gpioc` attach under a `nexus` child on this kernel | **[B] answered by `rpigio`**: `/dev/gpioc0`, section 3; seen again here |
| U7 | Level and direction of line 29 at boot | **[B] answered by `rpigio`**: input reading 0, direction word `0xefffffff`, section 3; seen again here |
| U8 | Does the VPU firmware write bank 0 at run time | `rpigio`'s own checked stores (its state sysctl); not asked by this repository |
| U9 | Does `acpi_dsdt_load` take effect on this loader and board (fallback only) | **[B]** `kenv` shows `acpi_dsdt_load="NO"` (default); whether an override would work stays **[U]** until needed |
| U10 | Function of GIO 24-27 and 29 at OS start | **Open**: `config.txt` has no `gpio=` line (section 6); the register value is not read by any module here (U12). The silent radio makes 24-27 the first suspect |
| U11 | What FreeBSD does in `Device Tree` mode on this firmware | none read-only (a firmware setting change); paper only, see (d) |
| U12 | Layout of the pin controller words and the function numbers | reads of the controller's words on two boots, one with a `config.txt` `gpio=` line for one pin (no module here does that now) |
| U13 | Unit numbers: `uart1`, `gpioc0` | **[B] before load**: only `uart0` (the PL011 console) and no `gpio` device exist; after a load: `devinfo`, `ls /dev/cuau* /dev/gpioc*` |
| U14 | GIO bank layout | **[B] answered by `rpigio`**: section 3; this repository no longer reads the bank. Pin 29 reads 1 and the direction word becomes `0xcfffffff` after `rpibtpower on` |
| U15 | MCR bit 5 is auto flow control on `uarta` (as on 16750-style UARTs), with RTS gating automatic RTS | `hw.rpi5bt.afe=1`: `afe_state` "on" shows only that the bit can be stored; the radio answering at 3000000 with `afe` 1, and losing bytes or stalling with `afe` 0, is the evidence (section 4, step 7) |

## 6. What the board's firmware tables and files say

Reads on the Pi 5 (FreeBSD 15.1-RELEASE-p7 GENERIC, UEFI firmware v0.3, ACPI mode), made with no module of this project loaded **[B]**. The last part of this section, "Loading the module", is what happened with `rpi5bt.ko` and `rpigio` loaded.

**ACPI.** `acpidump -t` lists the RSDP, XSDT and six tables under it besides the DSDT: FACP (HW_REDUCED), DBG2, GTDT, APIC (MADT), PPTT, SPCR, plus one table of 92 bytes whose signature `acpidump` does not print (the size fits an MCFG with the three PCIe segments the DSDT declares; not read further). There is no SSDT **[B]**. `acpidump -dt` of the DSDT (5341 bytes) declares `CPU0`-`CPU3`, `SOCB` (window `0x107c000000`, 64 MiB), `URT0`, `PCI0`-`PCI2` with `RES0`, `RP1B` with `XHC0` and `XHC1`, `SDC0` with `SDMM`, `SDC1` with `WLAN` **[B]**. Nothing in it names Bluetooth, a second UART, a GPIO controller, `UartSerialBus`, `GpioIo` or `GpioInt`; the only `OperationRegion` of a GPIO block is `0x107d517c00` (GIO_AON, in `SDC0`) **[B]**.

**What describes the radio's UART and power line.** Not ACPI. The only UART in the tables is `URT0`, `_HID ARMH0011` (PL011) at `0x107d001000`, `_DSD clock-frequency` 44 000 000, GSI 153; SPCR and DBG2 point at it too **[B]**. Nothing is declared at `0x107d50c000` (`uarta`), at `0x107d508500` (GIO bank 0) or at `0x107d504100` (pin controller), and `devinfo -u` shows those ranges and the GSI of `uarta` free **[B]**. The DTB file on the FAT partition (`bcm2712-rpi-5-b.dtb`, parsed as a file; this boot is ACPI, so FreeBSD does not see it) does describe them **[B]**:

| Node | Content |
| --- | --- |
| `/soc/serial@7d50c000` (alias `uarta`) | `brcm,bcm7271-uart`, `reg` `0x7d50c000` size `0x20`, `reg-names "uart"` only, `reg-shift` 2, `reg-io-width` 4, interrupt SPI `0x114` = 276 level high, `clock-frequency` 96 000 000, `skip-init`, `uart-has-rtscts`, `auto-flow-control`, `status okay`, `pinctrl-0` = `uarta_24_pins` and `bt_shutdown_pins` |
| `/soc/serial@7d50c000/bluetooth` (alias `bluetooth`) | `brcm,bcm43438-bt`, `max-speed` 3 000 000, `shutdown-gpios` = GIO node, pin 29, flag 0 (active high), `local-bd-address` (empty in the file) |
| `/soc/pinctrl@7d504100` | `brcm,bcm2712-pinctrl`, `reg` size `0x30`; `uarta_24_pins`: gpio24 rts, gpio25 cts (pull up), gpio26 txd, gpio27 rxd (pull up), function `uart0`; `bt_shutdown_pins`: gpio29 function `gpio`; `wl_on_pins`: gpio28 function `gpio` |
| `/soc/gpio@7d508500` (alias `gio`) | `brcm,brcmstb-gpio`, `reg` size `0x40`, `brcm,gpio-bank-widths` 32 and 4, `brcm,gpio-direct`; 36 line names, among them 20 `PWR_GPIO` and 24 to 31: `BT_RTS`, `BT_CTS`, `BT_TXD`, `BT_RXD`, `WL_ON`, `BT_ON`, `WIFI_SDIO_CLK`, `WIFI_SDIO_CMD` |
| `/pwr_button` | `gpio-keys`, `pinctrl-0` = `pwr_button_pins` |

The DTB addresses are the ACPI ones minus `0x1000000000` (`URT0` is `0x7d001000` in the DTB and `0x107d001000` in the DSDT; `SOCB` maps `0x107c000000`), so `uarta` is `0x107d50c000` and the GIO bank `0x107d508500` **[B]**. The DTB's `serial10` and `console` alias is the PL011 at `0x7d001000`, the same block FreeBSD uses as console (`hw.uart.console` is `dt:pl011,mm:0x107d001000` **[B]**).

**Interrupt numbering.** `URT0` declares GSI 0x99 = 153 and `vmstat -i` shows `gic0,s121: uart0`; the DTB gives SPI 0x79 = 121 for the same block. `SDC1` declares 0x132 = 306 and `vmstat -i` shows `gic0,s274` for `sdhci_acpi1`. GSI = SPI + 32 holds on this board, so `uarta` (SPI 276) would be GSI 308 **[B]**. The MADT is GICv2: distributor `0x107fff9000`, CPU interface `0x107fffa000`, GICV `0x107fffe000`, GICH `0x107fffc000`, no redistributor **[B]**; `devinfo -rv` shows `gic0` on `0x107fff9000` and `0x107fffa000` **[B]**. The VPU firmware does not mask SPI 276: transmit interrupts arrive (section 6, "Loading the module").

**What GENERIC attaches.** `devinfo -rv` under `acpi0`: `cpu0`-`cpu3`, `uart0` (PL011, `ARMH0011`), `pcib0` with `pci0` and `pcib1` (disabled `PCI0` and `PCI2`), `xhci0` (one USB serial adapter below it) and `xhci1`, `sdhci_acpi0` (`mmc0`, `mmcsd0`) and `sdhci_acpi1` (`mmc1`), `psci0`, `gic0`, `generic_timer0`, `pmu0` **[B]**. Nothing is attached to `uarta`, to the GIO bank or to the pin controller; there is no `gpio`, `gpiobus` or `gpioc` device, `gpioctl -l` fails with `gpio_open: No such file or directory`, and `ls /dev/gpioc*` finds nothing **[B]**. `/dev/cuau0` and `/dev/ttyu0` exist, from the PL011 console **[B]**. `sysctl kern.conftxt` shows `device uart`, `uart_ns8250`, `gpio`, `gpioled`, `gpioregulator` and several SoC GPIO drivers, but none for this SoC **[B]**. There is no device tree on this boot: `ofwdump -a` fails **[B]**.

**SMBIOS.** `kenv`: `smbios.system.product` `Raspberry Pi 5 Model B`, `smbios.bios.vendor` `worproject`, `smbios.bios.version` `v0.3`, `smbios.system.sku` `0000000000D04170` **[B]**: the values the module's guards expect.

**`config.txt`.** `armstub=RPI_EFI.fd`, `device_tree_address=0x1f0000`, `device_tree_end=0x210000`, `framebuffer_depth=32`, `disable_overscan=1`, `usb_max_current_enable=1`, `force_turbo=1`, `enable_uart=1`, `dtparam=uart0_console`. There is no `gpio=` line, no `dtoverlay=` line and no `dtparam=` that touches `uarta` or the GIO **[B]**. Overlays present on the partition are `disable-bt.dtbo`, `mmc.dtbo` and `pwm.dtbo`; `disable-bt.dtbo` targets the older SoC's UART and Bluetooth labels (`uart1`, `uart0`, `bt`, `bt_pins`), none of which exist in the Pi 5 DTB **[B]**. So nothing in `config.txt` configures the pins of `uarta`; their function at OS start stays [U10].

**For a UART driver this means.** The firmware tables give none of the four things the module has to supply itself: the register window (`0x107d50c000`, size `0x20`, from the DTB file), the interrupt (GSI 308, derived), the input clock (96 MHz, DTB only; `URT0` is a different block with 44 MHz) and the pin function and BT_ON line (DTB only). The ranges are free in the resource manager, so a nexus child can reserve them. That the DTB values match what the hardware does at run time is read for the register window, the interrupt and the 16550 behaviour (section 6, "Loading the module"); the clock [U1] and the pin function [U10] are not established.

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

The interrupt count of `uart1` rose from 4 to 13 over the probes and the start: transmit only, no receive interrupt and no overrun (`rx_overruns` 0). GIO pins 24 to 27 read 0 through `gpioctl` in every state, with and without BT_ON; what that register shows for a pad with another function is not known, so it neither supports nor excludes the UART function (U10). The power line, the UART attach and the interrupt work; the radio's reply, and with it the divisor (U1), the pin function of 24 to 27 (U10) and the 32 kHz clock (U9), are what is not established. Not run: the `afe` mode and the 10 start/stop cycles, which need an answering radio; `WL_ON` was never touched.
