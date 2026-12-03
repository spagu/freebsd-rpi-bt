# The radio: framing, commands, patch, speeds, address

What the Bluetooth radio of the Pi Zero 2 W (Wi-Fi chip 43430/43436 family, patch name family BCM43430A1/BCM43430B0), the Pi 4 Model B and the Pi 5 Model B (CYW43455, patch name BCM4345C0) expects on its UART, in the order a program sends it. Collected for the loader and the H4 framer ([plan.md](plan.md)). Read on 2026-12-03; nothing here ran against a radio.

## Sources and marks

| Mark | Meaning |
| --- | --- |
| **[S]** | Bluetooth Core Specification v5.4 (HTML edition), Volume 4 (HCI transport layers) Part A "UART Transport Layer", sections 1 to 4 read. Volume 4 Part E / Volume 2 Part E (HCI packet formats and commands) was **not** re-read; its layouts are the long-standing ones and are cross-checked against [L] and [Z] where marked "[S+L]" |
| **[L]** | Linux `master` of torvalds/linux: `drivers/bluetooth/btbcm.c` and `btbcm.h` (last commit touching `btbcm.c`: 371d165), `hci_bcm.c` (4dd10fb), `hci_h4.c` (5299db9), `hci_serdev.c`, `hci_uart.h`; file and function named |
| **[Z]** | BlueZ `master`, `tools/hciattach_bcm43xx.c` (last commit ae29fcb) and the table row `bcm43xx` in `tools/hciattach.c` |
| **[P]** | Raspberry Pi: `RPi-Distro/pi-bluetooth` `usr/bin/btuart`, `usr/bin/bthelper` (6d8eeb2); `raspberrypi/linux` branch `rpi-6.12.y` (75fdb7c) device trees `bcm2708-rpi-bt.dtsi`, `bcm271x-rpi-bt.dtsi`, `bcm2710-rpi-zero-2-w.dts`, `bcm2711-rpi-4-b.dts`, `bcm2712-rpi-5-b.dts`; `RPi-Distro/bluez-firmware` branch `pios/trixie` (924fde7), the four patch files, parsed by this project (hex dump) |
| **[F]** | FreeBSD `bb03631` (15.1 branch checkout used by the project): `share/man/man9/firmware.9` |
| **[U]** | unverified: to be checked on the chip, with the probe given |

Other BSDs: NetBSD `sys/dev/bluetooth` holds `btuart.c` (H4 over a tty) and no vendor commands for this family; OpenBSD has no Bluetooth stack. No BSD driver for this radio was found; the search was by directory listing and a grep of `btuart.c`, not exhaustive **[U]** (probe: grep the full NetBSD and OpenBSD trees for `0xfc18` / `bcm43`).

Facts only, no code taken over.

## 1. H4 framing

One indicator byte, then the packet **[S]** Part A §2 Table 2.1:

| Indicator | Packet |
| --- | --- |
| 0x01 | HCI Command |
| 0x02 | HCI ACL Data |
| 0x03 | HCI Synchronous Data (SCO) |
| 0x04 | HCI Event |
| 0x05 | HCI ISO Data |

Packet headers (all multi-byte fields little-endian) **[S+L]** (the receive tables of `hci_h4.c` and `h4_recv.h` list the same four inbound types: ACL, SCO, event, ISO):

| Type | Header after the indicator | Length field | Header size | Max payload |
| --- | --- | --- | --- | --- |
| Command | opcode LE16, length 1 byte | offset 2, 1 byte | 3 | 255 |
| ACL | handle and flags LE16 (12-bit handle, 2-bit PB, 2-bit BC), length LE16 | offset 2, 2 bytes | 4 | 65535 by the format; the controller's buffer size (Read Buffer Size) is the real limit. Linux sizes its buffer for 1024 (`HCI_MAX_ACL_SIZE`) |
| SCO | handle and flags LE16, length 1 byte | offset 2, 1 byte | 3 | 255 |
| Event | event code 1 byte, length 1 byte | offset 1, 1 byte | 2 | 255 (Linux buffer: 260 with header) |
| ISO | handle and flags LE16 (12-bit handle, 2-bit PB, 1-bit TS), length LE16 whose upper two bits are reserved | offset 2, 14 bits | 4 | 16383 |

Section numbers of the packet formats (Vol 4 Part E §5.4.x) are from memory **[U]** (probe: read the section list of the spec).

**After a framing error.** The spec says: "The HCI UART Transport Layer assumes that the UART communication is free from line errors" (Part A §1) and "If the Host or the Controller lose synchronization in the communication over RS232, then a reset is needed" (Part A §4) **[S]**. It defines no resynchronisation marker in the byte stream. Part D (three-wire UART) is the spec's answer for lines with errors; the radios here use Part A.

**Implemented rule** (`driver/h4frame.c`, used by `ng_h4` and `lib/btuart.c`; not from the spec). The framer never sends anything. In a state that expects an indicator it drops every byte that is not 0x01 to 0x05 and counts it (`badIndicator`). A packet whose indicator is not in the accept mask (the node accepts ACL, SCO and event; command and ISO are skipped) or whose header plus declared payload does not fit the buffer (4101 bytes in the node) is skipped by its declared payload length and counted (`skipped`, `oversize`), which keeps the stream in step. A partial packet that stalls for longer than the idle time (1000 ms in the node) is dropped, counted (`idleResets`), and the next byte is taken as an indicator. A wrong length field that still fits is not detectable: the bytes it swallows are lost and the stream is in step again only at the next indicator the framer happens to see. Control: the `reset` message of `ng_h4` drops a partial packet.

**Proposed rule, not implemented** (the project's earlier plan): a receiver treats an unknown indicator byte, an impossible length (event or command above 255, ACL above the controller's buffer) or a packet that stalls for more than 100 ms as a framing error. It then (1) stops delivering packets upwards, (2) sends HCI_Reset (`01 03 0C 00`), (3) drops every received byte until it sees the 7 bytes `04 0E 04 nn 03 0C 00` (Command Complete for Reset, `nn` = Num_HCI_Command_Packets, normally 01), and (4) resumes. The 7-byte pattern is the only anchor, because it cannot be mistaken for a valid prefix of another packet type. Steps 2 and 3 cost a controller reset, which the spec itself calls for.

## 2. HCI basics

**Command packet** **[S+L]**: `01 | opcode LE16 | plen | params`. Opcode = OGF << 10 | OCF; OGF 0x3F is vendor-specific. 0xFC2E = OGF 0x3F, OCF 0x02E, sent as bytes `2E FC`.

**Command Complete** (event 0x0E) **[S+L]**: `04 0E len | Num_HCI_Command_Packets | opcode LE16 | return params`; the first return byte is the status (0 = success). `len` = 3 + length of return params. **Command Status** (event 0x0F): `04 0F 04 | status | Num_HCI_Command_Packets | opcode LE16`. The vendor commands below all answer with Command Complete; BlueZ reads its status at byte 6 of the event (`04 0E 04 01 op op st`) **[Z]**, Linux treats a non-zero status as failure **[L]**.

| Command | Opcode | Sent bytes | Reply (Command Complete) |
| --- | --- | --- | --- |
| HCI_Reset | 0x0C03 | `01 03 0C 00` | `04 0E 04 01 03 0C 00` |
| Read_Local_Version_Information | 0x1001 | `01 01 10 00` | `04 0E 0C 01 01 10 00 hv hr hr lv mf mf sv sv`: status, HCI version, HCI revision LE16, LMP version, manufacturer LE16, LMP subversion LE16 (9 bytes after the opcode) |
| Read_BD_ADDR | 0x1009 | `01 09 10 00` | `04 0E 0A 01 09 10 00 a0 a1 a2 a3 a4 a5`: status, then the address least significant byte first |
| Read_Local_Name | 0x0C14 | `01 14 0C 00` | `04 0E FC 01 14 0C 00 <248 bytes>`: status, then the name, NUL padded |

Reply sizes are those Linux checks: version 9 bytes, name 249 bytes (status plus 248), address 7 bytes (status plus 6) **[L]** `btbcm_read_local_version`, `btbcm_read_local_name`, `btbcm_check_bdaddr`. Linux reads the manufacturer as 15 (`bcm_proto.manufacturer`) **[L]**.

## 3. Bring-up order

Speeds: the radio starts at 115200 bit/s (`bcm_proto.init_speed`; `bcm43xx` row of `hciattach`) **[L][Z]**. Line settings 8 data bits, no parity, 1 stop bit are the spec's RS232 table; those lines were not in the fetched text **[U]** (probe: a captured Reset exchange at 115200 8N1).

1. **Power low, then high.** Drive the power line (`shutdown-gpios`, active high: high = radio on) low, then high **[P]** dtsi. Linux sleeps 100 to 120 ms after every change of that line, so each power cycle in Linux has at least 100 ms low and waits 100 to 120 ms after high before the first command **[L]** `bcm_gpio_set_power`. The data sheet's minimum low time is not known **[U]** (probe: shorten the low time until the Reset exchange fails). Proposal for this project: at least 100 ms low, at least 120 ms after high.
2. **Host UART at 115200, flow control on.** For the compatible `brcm,bcm43438-bt` Linux drives the host RTS line around the power-up (`drive_rts_on_open`) and refuses to start when the UART has no flow-control support **[L]** `bcm_open`. The polarity it drives RTS to is not stated in the source read **[U]** (probe: a scope on RTS during power-up).
3. **HCI_Reset** `01 03 0C 00`, expect `04 0E 04 01 03 0C 00`. Linux then waits 100 ms **[L]** `btbcm_reset`.
4. **Read_Local_Version** `01 01 10 00`. The LMP subversion picks the patch name in Linux (§8) **[L]** `btbcm_initialize`. BlueZ reads the local name instead (step 5) **[Z]**.
5. **Read_Local_Name** `01 14 0C 00` (BlueZ: the name's first bytes are matched as a prefix of the patch file name) **[Z]**. Linux reads it only after the patch, for the log **[L]**. The name before the patch **[U]** (probe: this command on each chip).
6. **Vendor reads, for information** (Linux only, before the patch): `01 79 FC 00` Read Verbose Config Version Info, 7 return bytes: [0] status, [1] chip id, [5..6] build LE16; `01 6E FC 00` Read Controller Features, 9 return bytes, [1] is the feature byte **[L]** `btbcm_read_verbose_config`, `btbcm_read_controller_features`. Neither picks the patch on a UART radio; the USB-only `0xFC5A` is not used here.
7. **Optional early speed change** (Linux does it before the patch, BlueZ too): see 11 and 12; at this point the radio runs the ROM code **[L]** `hci_uart_setup`, **[Z]** `bcm43xx_init`. A loader may skip it and download at 115200; the speed gain is for the 30 to 64 kB file only.
8. **Download Minidriver** `01 2E FC 00`, expect `04 0E 04 01 2E FC 00`. Wait **50 ms** (Linux and BlueZ agree) **[L]** `btbcm_patchram`, **[Z]** `bcm43xx_load_firmware`.
9. **Every record of the patch file** (§4), each sent with the H4 indicator, each answered by a Command Complete before the next is sent in Linux. BlueZ reads one event per record without checking its status and flushes the port after each **[Z]**.
10. **Launch RAM** is the last record (§4). Wait **250 ms** in Linux, **200 ms** in BlueZ **[L][Z]**. The radio is back at **115200** after the launch: BlueZ comments "Controller speed has been reset to def speed" and resets its host speed; Linux sets the host to 115200 right after the patch **[Z][L]** `bcm_setup`.
11. **HCI_Reset again** (both do), then optionally Read_Local_Version, Read_Local_Name and the vendor reads for the log. Linux repeats the whole `btbcm_initialize` here **[L]** `btbcm_finalize`.
12. **Write_BD_ADDR** if the address is a default one (§6): `01 01 FC 06 a0 a1 a2 a3 a4 a5`, address least significant byte first, expect `04 0E 04 01 01 FC 00`. The new address is in force after the next HCI_Reset (the Pi script resets after writing) **[P]** `bthelper`. BlueZ writes it before the final speed change **[Z]**.
13. **Final speed.** Optional `01 45 FC 01 01` Write UART Clock Setting (parameter 0x01 = 48 MHz, 0x02 = 24 MHz) only when the speed is **above 3000000**; Linux skips it when the device is flagged `no_uart_clock_set`, and flags 43430A0/A1 ACPI devices as limited to 2000000 because they "do not support 48MHz UART clock" **[L]** `bcm_set_baudrate`, `bcm43430_device_data`; BlueZ sends it for speeds above 3000000 **[Z]**. Then **Update UART Baud Rate** `01 18 FC 06 00 00 b0 b1 b2 b3` (two zero bytes, then the speed as LE32), expect `04 0E 04 01 18 FC 00`; **after** the Command Complete arrives, set the host UART to the same speed. Neither source waits between the event and the host switch **[L][Z]**. Pi default is 3000000: `00 00 C0 C6 2D 00`. A clock command is not needed up to 3000000.
14. **Sleep mode** (Set Sleep Mode `0xFC27`, §7) is sent by Linux only when a host-wake interrupt is configured, which the Pi device trees do not do. BlueZ never sends it **[L]** `bcm_setup`, `bcm_request_irq`, **[Z]**.
15. **SCO routing** (`0xFC1C`, Write PCM Interface Params, 5 bytes: routing, rate, frame sync, sync mode, clock mode **[L]** `btbcm.h`): the Pi helper sends `01 1C FC 05 01 02 00 01 01` to route SCO audio over HCI **[P]** `bthelper`; Linux sends PCM parameters only when the device tree has `brcm,bt-pcm-int-params`, which the Pi trees lack **[L]**. Meaning of each value **[U]** (probe: read back with `0xFC1D`, which returns status plus the 5 bytes **[L]**). Needed only for SCO over HCI; a first release can skip it.
16. The controller is now an ordinary HCI controller; the stack takes over.

## 4. The patch (.hcd) file

Parsed from `BCM43430A1.hcd`, `BCM43430B0.hcd`, `BCM4345C0.hcd`, `BCM4345C5.hcd` (all four obey the same layout, they end exactly on a record boundary) **[P]**:

- A file is a sequence of records without the H4 indicator: **opcode LE16, length 1 byte, `length` payload bytes**; 3 + length bytes per record. Parsing to the end of the file consumes it exactly. Linux walks it the same way, stops when fewer than 3 bytes remain, and rejects a record whose length runs past the end ("Patch is corrupted") **[L]** `btbcm_patchram`.
- All records but the last are opcode **0xFC4C Write RAM**: payload = **target address LE32, then up to 251 data bytes** (file maxima: 255 total payload in three files, 204 in `BCM4345C0`). The first record of each file has a 70-byte payload and its data begins with the ASCII tag `BRCMcfgS`, a configuration block that holds the default address (§6) and the name string.
- The last record is opcode **0xFC4E Launch RAM** with a 4-byte payload `FF FF FF FF`. The sent form: `01 4E FC 04 FF FF FF FF`, answer `04 0E 04 01 4E FC 00`. What the address 0xFFFFFFFF means (as against a real entry point) is not documented in the sources **[U]**.
- Download Minidriver (0xFC2E) is **not** in the file; the loader sends it first (step 8).
- No record in the file changes the speed or the address.

| File | Size | Records | Write RAM | Launch RAM | Longest payload |
| --- | --- | --- | --- | --- | --- |
| BCM43430A1 | 30049 | 121 | 120 | 1 | 255 |
| BCM43430B0 | 44376 | 174 | 173 | 1 | 255 |
| BCM4345C0 | 63806 | 323 | 322 | 1 | 204 |
| BCM4345C5 | 55676 | 235 | 234 | 1 | 255 |

`firmware/` and `tools/firmware.list` carry the first three files (the rows with a known board) and their SHA-256; BCM4345C5 was parsed from the same source but is not shipped.

Waits: 50 ms after Download Minidriver, 250 ms (Linux) / 200 ms (BlueZ) after Launch RAM, 100 ms after each HCI_Reset in Linux **[L][Z]**. Baud after the launch: 115200 (step 10). Version and name after the patch: Linux prints the LMP subversion as `(aaa.bbb.ccc)` and the HCI revision's low 12 bits as "build", read again after the patch **[L]** `btbcm_initialize`; the build number is expected to change from the ROM value to the patch's, and the name strings found in the files are `BCM43430B0 37.4MHz wlbga_iLNA_iTR [Baseline: 0092]` and `BCM43455 37.4MHz Raspberry Pi 3+-0190` **[P]**. Whether Read_Local_Name returns those strings after the launch **[U]** (probe: Read_Local_Name and Read_Local_Version before and after the launch).

## 5. Speed and flow control

| Case | Speed | Flow | Source |
| --- | --- | --- | --- |
| Pi OS kernel driver, PL011 on the radio (all three boards) | `max-speed` 3000000 | RTS/CTS | **[P]** dtsi; Pi 5 node has `uart-has-rtscts`, `auto-flow-control` |
| Pi OS kernel driver, mini UART (overlay `miniuart-bt`) | `max-speed` 230400 | none, no CTS/RTS pins | **[P]** `minibt` node (Zero 2 W and Pi 4 only) |
| `btuart` script, PL011 with the 4-pin `uart0_pins` (CTS/RTS present) | 3000000 | `flow` | **[P]** |
| `btuart`, PL011 without those pins | 921600 | `noflow` | **[P]** |
| `btuart`, radio on the mini UART | 460800 | `noflow` | **[P]** |
| BlueZ default row | 3000000 | `FLOW_CTL` | **[Z]** |

The in-tree Zero 2 W tree lists the PL011 pins 30 to 33 (four pins: CTS, RTS, TX, RX); the in-tree Pi 4 tree lists two (32, 33) plus a placeholder `bt_pins`, and `btuart` tests the live tree for four pins; which pins the Pi 4 firmware sets up **[U]** (probe: `ofwdump` of `uart0_pins` on the Pi 4). The radio needs RTS/CTS at power-up: the Linux driver refuses a UART without flow control and drives RTS during power-up (step 2). The effect of running 3000000 with no flow control (lost bytes when the host stalls) is the reason the Pi script picks lower speeds without it; the chip's behaviour without CTS asserted at power-up **[U]** (probe: tie CTS low, run steps 1 to 4 and 13).

## 6. The radio's address

- The patch holds a default: in the `BRCMcfgS` block of record 1, the tag 0x06, length 6, then the address in least-significant-byte-first order **[P]**:

| File | Bytes in the file | Address as printed |
| --- | --- | --- |
| BCM43430A1 | `AC 1F 12 A1 43 43` | 43:43:A1:12:1F:AC |
| BCM43430B0 | `AC 1F 37 B0 43 43` | 43:43:B0:37:1F:AC |
| BCM4345C0 | `AC 1F 00 C0 45 43` | 43:45:C0:00:1F:AC |
| BCM4345C5 | `AC 1F 00 C5 45 43` | 43:45:C5:00:1F:AC |

- A radio showing one of these has no address of its own. Linux's list of "no configured address" values holds 43:43:A0:12:1F:AC, AA:AA:AA:AA:AA:AA and 43:45:C5:00:1F:AC for this family, not the three others above; it then takes the device tree `local-bd-address` **[L]** `btbcm_check_bdaddr`, `hci_bcm.c`. The Pi trees carry `local-bd-address = [00 00 00 00 00 00]` with `fallback-bd-address` (do not override a valid one) **[P]**; who fills it **[U]** (probe: `ofwdump` of the node on a running board; the Zero 2 W was read with the radio off).
- The Pi helper treats any address starting `43:43:` or `43:45:`, or equal to AA:AA:AA:AA:AA:AA, as unset **[P]** `bthelper`. Rule from the board serial: take the 16 hex digits of `serial-number`, drop the first 8, keep the last three bytes (digits 3 to 8 of those 8), XOR each with 0xAA, and prefix `b8:27:eb`: printed `b8:27:eb:(s1^aa):(s2^aa):(s3^aa)` **[P]** `btuart`, `bthelper`. Example, tail bytes 12 34 56: `b8:27:eb:b8:9e:fc`. On FreeBSD the serial is read with `ofwdump -P serial-number /`, which prints the node, the property name, a hex dump and the value as a quoted string; `rc.d/rpibt` takes the quoted string (read on the Zero 2 W, 2026-12-03). `btuart` gives no address on a Pi 4 but `bthelper` computes the same rule for every board.
- **Write_BD_ADDR parameter byte order: least significant byte first**, the reverse of the printed form. The Pi helper sends `(s3^aa) (s2^aa) (s1^aa) EB 27 B8` **[P]**; BlueZ stores its address type the same way **[Z]**; Linux copies the 6-byte `bdaddr_t` unchanged **[L]** `btbcm_set_bdaddr`. For `b8:27:eb:12:34:56` the command is `01 01 FC 06 56 34 12 EB 27 B8`.

## 7. Sleep modes

Set Sleep Mode `0xFC27`, 12 parameter bytes **[L]** `btbcm.h`: sleep mode (0 disabled, 1 UART, 3 USB), idle threshold host, idle threshold device (units of 300 ms), BT_WAKE active level, HOST_WAKE active level, allow host sleep in SCO, combine sleep and low-power modes, tri-state UART TX, USB auto sleep, USB resume timeout, break to host, pulsed host wake. Linux's default set: `01 02 02 01 hw 01 01 00 00 00 00 01` with `hw` = 1 if the host-wake interrupt is active low, else 0; sent only when a host-wake interrupt exists **[L]** `default_sleep_params`, `bcm_setup_sleep`. No Pi device tree has a host-wake or device-wakeup line (only `shutdown-gpios`) **[P]**, and neither Pi OS path sends the command, so the radio runs on its power-up default there. What that default is, and whether the radio stops listening on its UART when idle without BT_WAKE, **[U]** (probe: after the patch, leave the link idle 10 s, send Read_Local_Version, see whether it answers; repeat with RTS/CTS traces). A host without wake-line handling should send the command with mode 0 (`01 27 FC 0C 00` followed by the other 11 bytes as above) if the idle probe shows sleeping; this is this project's proposal, to be confirmed by that probe.

## 8. What differs between the families

| | Zero 2 W (43430/43436 family) | Pi 4 B, Pi 5 B (CYW43455) |
| --- | --- | --- |
| Patch file | `BCM43430B0.hcd` expected; `BCM43430A1.hcd` for the older A1 silicon **[U]** (probe: LMP subversion from Read_Local_Version, 0x410C = B0, 0x2209 = A1 in Linux's table) | `BCM4345C0.hcd` (Linux table: subversion 0x6119) |
| Name used by Linux | `brcm/BCM43430B0.hcd`, tried after a board-qualified name `brcm/BCM43430B0.<first compatible string of the board>.hcd` **[L]** | `brcm/BCM4345C0.hcd`, same scheme |
| Name string in the patch | `BCM43430B0 37.4MHz wlbga_iLNA_iTR [Baseline: 0092]` | `BCM43455 37.4MHz Raspberry Pi 3+-0190` |
| Default address in the patch | 43:43:B0:37:1F:AC (A1: 43:43:A1:12:1F:AC) | 43:45:C0:00:1F:AC |
| `max-speed` in the device tree | 3000000 on PL011, 230400 on mini UART | 3000000 on PL011; Pi 5 uses a PL011 on the I/O controller (`uarta`, 3000000) |
| Power line | SoC GPIO 42 | Pi 4: GPIO expander line 0 (not a SoC pin); Pi 5: GPIO 29 of the `gio` bank **[P]** |
| UART clock command above 3 Mbit/s | Linux flags 43430A0/A1 as not supporting it (max 2000000, ACPI table only) **[L]** | none known to be needed; the Pi trees stay at 3000000 |
| Radio's reported chip name before the patch | **[U]** | **[U]** (probe: Read_Local_Name on each board) |

Which of the two Zero 2 W files its radio needs, and that no board-specific variant exists, is the first thing the first run on a board settles **[U]**.

## 9. Test vectors (hex)

| Direction | Bytes | Meaning |
| --- | --- | --- |
| host to radio | `01 03 0C 00` | HCI_Reset |
| radio to host | `04 0E 04 01 03 0C 00` | Reset complete |
| host to radio | `01 01 10 00` | Read_Local_Version |
| radio to host | `04 0E 0C 01 01 10 00 06 00 00 06 0F 00 19 61` | example reply only: HCI 6, rev 0, LMP 6, manufacturer 0x000F, subversion 0x6119 (the BCM4345C0 value in Linux's table); the other fields are made up **[U]** |
| host to radio | `01 09 10 00` | Read_BD_ADDR |
| radio to host | `04 0E 0A 01 09 10 00 AC 1F 00 C0 45 43` | unset address 43:45:C0:00:1F:AC |
| host to radio | `01 14 0C 00` | Read_Local_Name |
| host to radio | `01 2E FC 00` | Download Minidriver |
| radio to host | `04 0E 04 01 2E FC 00` | complete |
| host to radio | `01 4C FC 46 00 9C 21 00 42 52 43 4D 63 66 67 53 ...` | first record of `BCM4345C0.hcd` (indicator added, 70-byte payload, address 0x00219C00) **[P]** |
| host to radio | `01 4E FC 04 FF FF FF FF` | Launch RAM, end of every file |
| radio to host | `04 0E 04 01 4E FC 00` | complete |
| host to radio | `01 18 FC 06 00 00 C0 C6 2D 00` | Update UART Baud Rate, 3000000 |
| host to radio | `01 18 FC 06 00 00 00 C2 01 00` | same, 115200 |
| host to radio | `01 18 FC 06 00 00 00 10 0E 00` | same, 921600 |
| radio to host | `04 0E 04 01 18 FC 00` | complete (arrives at the old speed) |
| host to radio | `01 45 FC 01 01` | Write UART Clock Setting, 48 MHz |
| host to radio | `01 01 FC 06 56 34 12 EB 27 B8` | Write_BD_ADDR b8:27:eb:12:34:56 |
| host to radio | `01 1C FC 05 01 02 00 01 01` | PCM / SCO routing as the Pi helper sends it |
| host to radio | `01 79 FC 00` | Read Verbose Config; reply `04 0E 0A 01 79 FC 00` + 7 bytes |
| radio to host | `04 0F 04 00 01 01 FC` | Command Status layout example (status 0, 1 command slot, opcode 0xFC01) |
| framing | indicators 01 02 03 04 05; a stream starting `07` is a framing error | for the framer's test |
