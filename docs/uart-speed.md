# UART speed and flow control: running the radio above 115200 on stock GENERIC

The radio starts at 115200 bit/s ([chip.md](chip.md) section 3) and takes its patch at that speed. Above that the host PL011 must change speed, and the radio asks for RTS/CTS ([chip.md](chip.md) section 5). This document records what FreeBSD 15.1 GENERIC does about both, which ways exist to give the PL011 a baud clock and flow control without a kernel rebuild, and a procedure for the Zero 2 W. Written 2026-12-03 from sources; nothing here ran on a board or against the radio.

## Sources and marks

| Mark | Meaning |
| --- | --- |
| **[F]** | FreeBSD 15.1-RELEASE-p7 sources (`sys/`, `stand/`, `lib/`), file and line, paths relative to the tree root |
| **[R]** | read on the Zero 2 W (booted device tree dump `zero2w-device-tree.txt` of the Wi-Fi driver's repository, line given; the same dump as in [hardware.md](hardware.md)) |
| **[P]** | Raspberry Pi documentation: legacy `config.txt` page, `config.txt` boot options, the device tree section of the configuration page (read 2026-12-03) |
| **[T]** | ARM PrimeCell UART (PL011) Technical Reference Manual: register descriptions of `UARTCR`, `UARTFR`, `UARTIMSC`. Bit positions are quoted from the manual's register tables; the manual was not re-opened when this text was edited |
| **[U]** | unverified: the probe that settles it is given |

Facts only, no code taken over.

## 1. Ways to make `rclk` non-zero

The divisor is written only when `bas->rclk != 0 && baudrate != 0`: `baud = rclk * 4 / baudrate`, IBRD = `baud >> 6`, FBRD = `baud & 63` (`dev/uart/uart_dev_pl011.c:241-245`) **[F]**. `rclk` of a device is set once, in `uart_bus_probe` (`dev/uart/uart_core.c:554`): the argument from the FDT probe, else the class default, which is 0 for the PL011 (`uart_dev_pl011.c:379`), unless the device is a boot console or debug port, which then hands its own value over (`uart_core.c:557-570`) **[F]**.

| # | Way | Honoured? | What to write |
| --- | --- | --- | --- |
| 1 | `clock-frequency` on the PL011 node | **Yes.** `uart_fdt_get_clock` reads it as one 32-bit cell (`dev/uart/uart_bus_fdt.c:66-72`); `uart_fdt_probe` passes it to `uart_bus_probe` (`:291,298`). The same call serves the console probe (`:229,237`) **[F]** | `clock-frequency = <48000000>;` on `/soc/serial@7e201000`, label `uart0` (`__symbols__` holds it [R: dump `:2550`]). The booted node has `clocks`, `clock-names`, `arm,primecell-periphid`, `skip-init`, no `clock-frequency` [R: `:846-873`]; uart(4) never reads `clocks` (no use in `dev/uart`) **[F]**. Delivered by an overlay, two ways below |
| 1a | config.txt `dtoverlay=` of a project `.dtbo` | Firmware merges overlays into the base tree before it hands over: "the job of the loader ... to combine overlays with an appropriate base device tree" **[P]**. The booted tree has `overlay_prefix` and `u-boot,version` in `/chosen` [R: `:163,175`], so firmware and U-Boot ran before FreeBSD; that U-Boot passes the merged tree on unchanged **[U1]**. The overlay file goes to `overlays/` of the FAT partition; `dtc -@` is the documented build; root `compatible` `brcm,bcm2835` suits all Pi overlays **[P]** | [dts/rpibt-uart-clock.dtso](../dts/rpibt-uart-clock.dtso) |
| 1b | FreeBSD loader `fdt_overlays` | **Yes.** The EFI loader takes the firmware's tree (`stand/efi/fdt/efi_fdt.c:40-52`), loads the overlays (`:54-59`, `stand/fdt/fdt_loader_cmd.c:934-951`) and applies them (`efi_fdt.c:61-66`, `fdt_loader_cmd.c:430-520`); the list is `fdt_overlays` in `loader.conf` (`stand/defaults/loader.conf.5:494-497`), files searched on `module_path` which includes `/boot/dtb/overlays` (`stand/defaults/loader.conf:117`), `.dtbo` appended if missing (`fdt_loader_cmd.c:346-358`). The loader has run on this board: `/chosen` has `fixup-applied` [R: `:162`; set at `fdt_loader_cmd.c:982`]. **Trap:** an overlay is skipped ("not compatible") unless one string of its root `compatible` is in the board's root `compatible` (`:385-425,463-470`); the Zero 2 W root lists `raspberrypi,model-zero-2-w` and `brcm,bcm2837` [R: `:5-6`], so `brcm,bcm2835` alone fails. The `.dtso` lists three strings | same file, `fdt_overlays="rpibt-uart-clock"`, file in `/boot/dtb/overlays/` |
| 2 | `bus-frequency` on the parent | **Yes**, fallback when the node has no `clock-frequency` (`uart_bus_fdt.c:73-77`). Parent is `/soc`; it would reach every UART below it. Not used: needs a fragment on `/soc` for no gain **[F]** | n/a |
| 3 | `hw.uart.console` with `xo:` | **Console UART only.** `uart_getenv` parses `mm:`, `rs:`, `rw:`, `br:`, `dt:`, `xo:` (`dev/uart/uart_subr.c:195-286`; `:` or `=`, `:166-171`); `xo` sets `rclk`, `xo:0` sets `rclk_guess` (`:273-277`). The device then takes the console's value (`uart_core.c:562-564`). Address is a CPU physical address (`uart_cpu_arm64.c:66,122`): PL011 `0x7e201000` is `0x3f201000` (soc `ranges` `7e000000 -> 3f000000` [R: `:246-247`]). `br:` values not a multiple of 19200 (1500000, 3000000) become 0 (`uart_subr.c:310-320`) **[F]** | `hw.uart.console="mm:0x3f201000,rs:2,rw:4,dt:pl011,br:115200,xo:48000000"`. Useless for the radio: the radio's UART must not be the console (kernel messages go straight to it, [findings.md](findings.md) section 5). Useful as a probe, with `xo:0` (section 5 step 1) |
| 3a | `xo:0` guess | After `uart_pl011_param`, if `rclk == 0` and a baud is given, `rclk = div * baud / 4` from the divisor the firmware left (`uart_dev_pl011.c:265-271`) **[F]**. Console only | probe, see 3 |
| 4 | `hw.uart.dbgport` | **Not on GENERIC.** `uart_dbg.c` needs `options GDB` (`conf/files:3259`); arm64 `GENERIC` has no `std.debug`, `GENERIC-DEBUG` has it (`arm64/conf/GENERIC-DEBUG:7`, `conf/std.debug:8`) **[F]**. Whether the running kernel has `GDB` **[U2]** | n/a |
| 5 | `hint.uart.N.*` | **No.** Hints are read by `uart_cpu_x86.c:83-111` and ns8250 (`uart_dev_ns8250.c:593-614`), nowhere in the PL011 or in `uart_core.c` **[F]** | n/a |
| 6 | `sysctl dev.uart.N.rclk` | **No.** Created `CTLFLAG_RD`, no tunable flag (`uart_core.c:755-758`) **[F]** | n/a |
| 7 | loader prompt `fdt mkprop` | A property can be added to the loaded tree by hand (`fdt_loader_cmd.c:102,1746-1769`) **[F]**; interactive, so not a persistent setting; whether `loader.rc` can run it at boot **[U3]** | n/a |

**After `rclk` is 48000000.** `uart_tty_param` calls `UART_PARAM` with the termios speed (`uart_tty.c:286`); `uart_pl011_bus_param` always returns 0 (`uart_dev_pl011.c:507-517`). libc `cfsetspeed` stores any number (`lib/libc/gen/termios.c:151-156`) and the tty layer does not look speeds up (`kern/tty.c:1778-1792`). Divisors, truncating:

| Speed | divisor | IBRD / FBRD | actual | error |
| --- | --- | --- | --- | --- |
| 9600 (first open default, `sys/ttydefaults.h:53`) | 20000 | 312 / 32 | 9600 | 0 |
| 115200 | 1666 | 26 / 2 | 115246 | +0.04 % |
| 921600 | 208 | 3 / 16 | 923077 | +0.16 % |
| 1500000 | 128 | 2 / 0 | 1500000 | 0 |
| 3000000 | 64 | 1 / 0 | 3000000 | 0 (clock/16, the PL011's ceiling **[U4]**) |

Side effects **[F]**: every first open rewrites the divisor, at 9600 unless the program or the console sets another speed (`kern/tty.c:316-323`; console tty starts at `UART_IOCTL_BAUD`, which this driver answers 115200 (`uart_dev_pl011.c:461-463`, `uart_core.c:659-663`, `uart_tty.c:432`)). A `tcsetattr` reaches `param` only if flags or speeds changed (`kern/tty.c:1778-1783`). `ispeed != ospeed` is `EINVAL` (`uart_tty.c:268`).

**The tools refuse instead.** `rpibtfw` reads `sysctl dev.uart.N.rclk` of the tty (N from `cuauN` or `ttyuN`) before it opens the line and refuses a speed above 115200 while it is 0: message on standard error, exit status `EX_CONFIG`, nothing sent to the radio, nothing changed on the line. `rpibtfw -c -d tty -s speed` asks the same without a radio, and `rc.d/rpibt` runs it before the power cycle when `rpibt_speed` is above 115200. A tty that is not a numbered UART, or an unreadable value, is not refused. Checked by host tests against a stand-in `sysctl`; not run on a board.

**Read-back cannot tell.** `TIOCGETA` returns the stored termios (`kern/tty.c:1742-1744`), stored after `param` returned 0 (`:1784-1792`) **[F]**. With `rclk` 0 the speed does not change and `tcgetattr` still shows the new one. The only check is `sysctl dev.uart.N.rclk` non-zero **[F]**.

## 2. The speed when FreeBSD never writes the divisor

`uart_pl011_param` still zeroes CR, writes LCR_H (which latches the divisor) and re-enables (`uart_dev_pl011.c:210-254`), but leaves IBRD/FBRD as they were **[F]**. The speed is whatever the last boot stage wrote, or the reset state if none did. Today the console works on this board with `rclk` 0 [R: `docs/hardware.md`], so a stage set it; which value **[U5]**: probe, section 5 step 1.

`init_uart_baud` (default 115200) and `init_uart_clock` (default 48000000) are the firmware's initial UART0 settings, "only UART0", baud limited to clock/16 **[P: legacy `config.txt` page]**; that page is the legacy list, and the search summary of the docs says they are not supported on current Raspberry Pi OS, so whether the current firmware honours them on the Zero 2 W, with U-Boot after it, is open **[U6]**. If it does: `init_uart_baud` changes the speed at which the boot stages leave the port, i.e. the console speed when the PL011 is the console (U-Boot's and the loader's output too: the terminal must match). It cannot serve the radio: the radio starts at 115200, so a firmware speed other than 115200 breaks the first HCI Reset, and the speed change after the patch must happen later, from FreeBSD, which needs section 1. With the radio on the PL011 the console is another UART ([hardware.md](hardware.md) section 5), and `init_uart_*` do not touch that one. Verdict: leave both at default.

## 3. Flow control without driver support

**(a) Userland: `rpibtpower -r 31`** (`tools/rpibtpower.c:139-157,171-186`). The PL011 does not use the RTS pad itself: CR has no RTS bit set (`uart_dev_pl011.c:239`), `setsig` and `getsig` do nothing (`:444-449,612-617`) **[F]**. The program turns SoC pin 31 into a GPIO output, low, before the radio is powered, and back into an input after power-off. Sound as far as it goes: `bcm_gpio_set_flags` writes the pin function, overriding alt3 (`arm/broadcom/bcm2835/bcm2835_gpio.c:371-379`); the pin keeps the level without a process holding it; it assumes active-low RTS meaning "radio may send" ([chip.md](chip.md) step 2, polarity **[U7]**); release makes the pad an input, not alt3 again, until reboot (`:379`) **[F]**. For pins 30-33 to carry the UART at all, `disable-bt` must go: it empties `uart0_pins` ([hardware.md](hardware.md) sections 3.1, 4) **[R]**.

Lost: back-pressure. The radio is told "send" for the whole run; the host cannot stop it. The CTS pad (pin 30) is ignored too, so the host never pauses for the radio. RX side: 16-byte FIFO, interrupt at 3/4 full, so 12 bytes arrive before the handler runs and 4 are of slack (`uart_dev_pl011.c:129-142,252`); the hardware overrun interrupt is not enabled and `DR_OE` is not mapped (`:421,578-611`) **[F]**, so a lost byte is silent and shows only as a framing break in H4. Slack in time, byte = 10 bit (derived): 115200: 347 us; 921600: 43 us; 1500000: 27 us; 3000000: 13 us. UART interrupts run as a filter, `bus_setup_intr(..., uart_intr, NULL, ...)` (`uart_core.c:699`) **[F]**. Whether a loaded Zero 2 W meets 27 us (1500000) or 13 us (3000000) under a long ACL burst **[U8]**: probe, `rpibtprobe` or `l2ping -s` large at each speed with `sysctl dev.uart.0.rx_overruns` (counts only the software ring) and the framer's `badIndicator`/`skipped` counters. Expectation, not a measurement: 115200 safe, 921600 likely, 1500000 and above doubtful.

**(b) A loadable module setting CTSEn/RTSEn.** CR bits: CTSEn 15, RTSEn 14, RTS 11, UARTEN 0 **[T]**; the FreeBSD file defines only bits 9, 8, 0 (`uart_dev_pl011.c:94-97`). Access: `uart(4)` holds the register window with an active resource from attach (`uart_core.c:620-627`), so `bus_alloc_resource` in a module fails on it; a module could map the physical range itself (`cywfm` does this for another block, [hardware.md](hardware.md) section 3.1), or a program could use `/dev/mem` **[U9]**. Overwritten: `uart_pl011_param` writes CR to 0 and then to `RXE|TXE|UARTEN` (`:210-211,239,254`), at every first open (`kern/tty.c:316-323`), every `tcsetattr` that changes flags or speed (`kern/tty.c:1778-1783`) and console resume (`uart_tty.c:122-125`). Every such call clears the flow bits and drops the line for a moment (CR=0). A module would have to re-set them after each, racing the open and the rx interrupt without the driver's lock (`sc_hwmtx` is in the private softc, `uart_bus.h`, no stable interface); or patch the class's method table (`uart_pl011_methods`, static, `:356-371`) so `param` and `ioctl` are its own, which depends on the private layout of one kernel build. `sc_hwiflow`/`sc_hwoflow` could be set on the softc by a module: `uart_tty.c:213,291-302` would then stop gating TX on `SER_CTS` and call `UART_IOCTL(IFLOW/OFLOW)`, whose `EINVAL` is ignored (`:299,302`; `uart_dev_pl011.c:464-466`) **[F]**, but nothing is enabled in hardware by that. Verdict: technically reachable, not sound. It writes into a driver that rewrites the same register without a lock, on a private ABI. The userland pin of (a) is the only variant that does not fight uart(4); it gives no back-pressure.

**(c) What a proper fix in `uart_dev_pl011.c` is** (facts for the report, [freebsd-reports/](../freebsd-reports/) draft): handle `UART_IOCTL_IFLOW` and `UART_IOCTL_OFLOW` in `uart_pl011_bus_ioctl` (`:451-471`; request numbers `uart_bus.h:53-54`), setting CTSEn and RTSEn; set `sc_hwiflow`/`sc_hwoflow` in attach (`:411-428`; ns8250 has these two lines under `#if 0` at `uart_dev_ns8250.c:1007-1018` and handles both ioctls at `:742-770`), probably from the `uart-has-rtscts` property the Pi 4 node carries; keep the bits across `uart_pl011_param`, which now rebuilds CR from zero (`:210,239`); report CTS in `getsig` from FR bit 0 **[T]** and signal changes from the CTS interrupt (mask bit 1 **[T]**, not in `IMSC`/`ipend`, `:421,484-505`); drive the RTS bit in `setsig`. The RX trigger is already 3/4 (`:142`), which is where hardware RTS deasserts **[U10]**. Not on the Zero 2 W's node as booted: no `uart-has-rtscts` [R: `:846-873`], so the property could not be the only switch there.

## 4. Verdict

| Question | Answer |
| --- | --- |
| Can `rclk` be set without a kernel rebuild? | Yes, only by a `clock-frequency` on the PL011 node (overlay, firmware or loader). Loader tunables, hints, sysctl do not reach a non-console PL011 |
| Is flow control possible? | Hardware: no, in GENERIC. Radio's CTS held low by a GPIO: yes, without back-pressure |
| What is the radio's practical ceiling? | 115200 safe; above that unmeasured; 1500000 is exact on a 48 MHz clock; whether 43430A0/A1 take more than 2000000 is **[U]** ([chip.md](chip.md) section 3 step 13) |

## 5. Procedure: to run the radio above 115200 on the Zero 2 W

**Untested. Nothing below ran.** Keep a copy of `config.txt` and `loader.conf`; the board has no network ([hardware.md](hardware.md) section 5), so a mistake is undone by editing the SD card on another computer.

1. **Probe the baud clock (console still on the PL011).** In `/boot/loader.conf`: `hw.uart.console="mm:0x3f201000,rs:2,rw:4,dt:pl011,br:115200,xo:0"`; reboot; `sysctl dev.uart.0.rclk`. About 48 million means the boot stage left 115200 on a 48 MHz clock (section 1, row 3a). Any other value: stop, the clock assumption is wrong **[U5][U6]**. Way back: delete the line, reboot.
2. **Build the overlay on a host with `dtc`:** `dtc -@ -I dts -O dtb -o rpibt-uart-clock.dtbo dts/rpibt-uart-clock.dtso`. Not compiled so far (no `dtc` on the authoring host).
3. **Install it, one way.** Firmware: `cp rpibt-uart-clock.dtbo /boot/msdos/overlays/`, add `dtoverlay=rpibt-uart-clock` to `/boot/msdos/config.txt`. Or loader: `cp` to `/boot/dtb/overlays/`, add `fdt_overlays="rpibt-uart-clock"` to `/boot/loader.conf`. Reboot. Way back: remove the line and the file.
4. **Check:** `ofwdump -p /soc/serial@7e201000` shows `clock-frequency`; `sysctl dev.uart.0.rclk` is 48000000; the console (still PL011, 115200) is readable. Garbled: the clock is not 48 MHz, undo step 3 on the card. With the loader route the boot log says `applying DTB overlay` or `not compatible`.
5. **Free the PL011 for the radio:** [hardware.md](hardware.md) section 5 route B (`dtoverlay=disable-bt` removed, `enable_uart=1`; console moves to the mini UART, which needs the core clock fixed, risk **[U11]** there). Way back: restore `config.txt`.
6. **Power and RTS:** `rpibtpower -f /dev/gpioc0 -p 42 -R /dev/gpioc0 -r 31 on`. Way back: `... off`.
7. **Patch at 115200, then speed:** `rpibtfw -d /dev/cuau0 -s 1500000` (patch at 115200, speed change after the patch, [chip.md](chip.md) steps 10-13); `rpibtattach -d /dev/cuau0 -s 1500000`; `rc.conf`: `rpibt_speed`, `rpibt_rts_pin`. First confirm `sysctl dev.uart.0.rclk` is non-zero: with 0 the speed command is sent but the host never follows. Way back: `rpibt_speed="115200"`, power cycle.
8. **Watch loss** at each speed before trusting it: step 7 at 460800, 921600, 1500000, with a large `l2ping` and the framer counters ([U8]). Fall back to the last clean speed.

## 5a. What a board run showed

On the Zero 2 W the overlay, installed through `config.txt` (`dtoverlay=rpibt-uart-clock`, file in `overlays/`), was applied: `dev.uart.0.rclk` read 48000000 **[R]**. With route B the PL011 still sent nothing, at any speed ([testing.md](testing.md), section 2a), so steps 6 to 8 of the procedure have not run.

## 6. Unverified items and their probes

| # | Item | Probe |
| --- | --- | --- |
| U1 | U-Boot passes the firmware-merged tree, overlays included, to FreeBSD unchanged | after step 3 by firmware route: `ofwdump -p /soc/serial@7e201000` |
| U2 | Whether the running kernel has `GDB` (dbgport route) | `dmesg \| grep GDB`; `sysctl debug.kdb.available` |
| U3 | Whether `loader.rc` can run `fdt mkprop` at boot | read `/boot/loader.rc`, try on the loader prompt |
| U4 | PL011 limits: baud at most clock/16, IBRD at least 1 (ARM TRM, not read) | the TRM; a loopback at 3000000 |
| U5 | The divisor and speed the boot chain leaves | step 1 |
| U6 | Real UART clock is 48 MHz; `init_uart_*` honoured by current firmware | step 1, then step 4 (console readable) |
| U7 | RTS polarity the radio needs | scope, or first HCI Reset answered with pin 31 low |
| U8 | RX loss per speed without flow control | step 8 |
| U9 | `/dev/mem` usable; module mapping of the PL011 | `ls -l /dev/mem`, `sysctl kern.securelevel` |
| U10 | Hardware RTS deasserts at the RX FIFO trigger level | ARM TRM, not read |
| U11 | Mini UART console survives route B | [hardware.md](hardware.md) U11 |
