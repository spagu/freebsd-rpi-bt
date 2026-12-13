# The radio: framing, commands, patch, speeds, address

What the Bluetooth radio of the Pi Zero 2 W (Wi-Fi chip 43430/43436 family, patch name family BCM43430A1/BCM43430B0), the Pi 4 Model B and the Pi 5 Model B (CYW43455, patch name BCM4345C0) expects on its UART, in the order a program sends it. Collected for the loader and the H4 framer ([plan.md](plan.md)). Read from the sources below; what a run on the Zero 2 W measured since is marked **[R]** and collected in section 10.

## Sources and marks

| Mark | Meaning |
| --- | --- |
| **[S]** | Bluetooth Core Specification v5.4 (HTML edition), Volume 4 (HCI transport layers) Part A "UART Transport Layer", sections 1 to 4 read. Volume 4 Part E / Volume 2 Part E (HCI packet formats and commands) was **not** re-read; claims that rest on those parts are marked "[S, not re-read]" and are the long-standing layouts |
| **[P]** | Raspberry Pi: `RPi-Distro/pi-bluetooth` `usr/bin/btuart`, `usr/bin/bthelper` (6d8eeb2); `RPi-Distro/bluez-firmware` branch `pios/trixie` (924fde7), the four patch files, parsed by this project (hex dump). Device tree facts of the boards are in [hardware.md](hardware.md) |
| **[F]** | FreeBSD `bb03631` (15.1 branch checkout used by the project): `share/man/man9/firmware.9`; `sys/netgraph/bluetooth/include/ng_hci.h` for the HCI packet and reply layouts |
| **[R]** | measured on the Zero 2 W: radio on the mini UART at 115200 bit/s, pin 31 (RTS) held low, the byte trace of `rpibtfw -v` and ten cycles of `tools/fw-test.sh` ([testing.md](testing.md) section 2f). Where a sentence names the Pi 4, the measurement is the Pi 4's ([testing.md](testing.md) sections 2m and 2p); otherwise it says nothing about the Pi 4 and Pi 5 radio |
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

Packet headers (all multi-byte fields little-endian) **[S, not re-read]**; command, ACL, SCO and event agree with FreeBSD's structures (`ng_hci.h:409-442`: header fields, and payload limits 0xff, 0xffff, 0xff, 0xff; handle, PB and BC bits `:390-392`) **[F]**. The ISO row has no counterpart in `ng_hci.h` and rests on the spec alone:

| Type | Header after the indicator | Length field | Header size | Max payload |
| --- | --- | --- | --- | --- |
| Command | opcode LE16, length 1 byte | offset 2, 1 byte | 3 | 255 |
| ACL | handle and flags LE16 (12-bit handle, 2-bit PB, 2-bit BC), length LE16 | offset 2, 2 bytes | 4 | 65535 by the format; the controller's buffer size (Read Buffer Size) is the real limit. |
| SCO | handle and flags LE16, length 1 byte | offset 2, 1 byte | 3 | 255 |
| Event | event code 1 byte, length 1 byte | offset 1, 1 byte | 2 | 255 |
| ISO | handle and flags LE16 (12-bit handle, 2-bit PB, 1-bit TS), length LE16 whose upper two bits are reserved | offset 2, 14 bits | 4 | 16383 |

Section numbers of the packet formats (Vol 4 Part E §5.4.x) are from memory **[U]** (probe: read the section list of the spec).

**After a framing error.** The spec says: "The HCI UART Transport Layer assumes that the UART communication is free from line errors" (Part A §1) and "If the Host or the Controller lose synchronization in the communication over RS232, then a reset is needed" (Part A §4) **[S]**. It defines no resynchronisation marker in the byte stream. Part D (three-wire UART) is the spec's answer for lines with errors; the radios here use Part A.

**Implemented rule** (`driver/h4frame.c`, used by `ng_h4` and `lib/btuart.c`; not from the spec). The framer never sends anything. In a state that expects an indicator it drops every byte that is not 0x01 to 0x05 and counts it (`badIndicator`). A packet whose indicator is not in the accept mask (the node accepts ACL, SCO and event; command and ISO are skipped) or whose header plus declared payload does not fit the buffer (4101 bytes in the node) is skipped by its declared payload length and counted (`skipped`, `oversize`), which keeps the stream in step. A partial packet that stalls for longer than the idle time (1000 ms in the node) is dropped, counted (`idleResets`), and the next byte is taken as an indicator. A wrong length field that still fits is not detectable: the bytes it swallows are lost and the stream is in step again only at the next indicator the framer happens to see. Control: the `reset` message of `ng_h4` drops a partial packet.

**Proposed rule, not implemented** (the project's earlier plan): a receiver treats an unknown indicator byte, an impossible length (event or command above 255, ACL above the controller's buffer) or a packet that stalls for more than 100 ms as a framing error. It then (1) stops delivering packets upwards, (2) sends HCI_Reset (`01 03 0C 00`), (3) drops every received byte until it sees the 7 bytes `04 0E 04 nn 03 0C 00` (Command Complete for Reset, `nn` = Num_HCI_Command_Packets, normally 01), and (4) resumes. The 7-byte pattern is the only anchor, because it cannot be mistaken for a valid prefix of another packet type. Steps 2 and 3 cost a controller reset, which the spec itself calls for.

## 2. HCI basics

**Command packet** **[S, not re-read]**, **[F]** `ng_hci.h:381-383,409-415`: `01 | opcode LE16 | plen | params`. Opcode = OGF << 10 | OCF; OGF 0x3F is vendor-specific. 0xFC2E = OGF 0x3F, OCF 0x02E, sent as bytes `2E FC`.

**Command Complete** (event 0x0E) **[S, not re-read]**, **[F]** `ng_hci.h:1970-1982` (Command Complete and Command Status): `04 0E len | Num_HCI_Command_Packets | opcode LE16 | return params`; the first return byte is the status (0 = success). `len` = 3 + length of return params. **Command Status** (event 0x0F): `04 0F 04 | status | Num_HCI_Command_Packets | opcode LE16`. The vendor commands below all answer with Command Complete, status at byte 6 of the event (`04 0E 04 01 op op st`): Download Minidriver, Write RAM and Launch RAM measured **[R]**, the others **[U]** until sent to a radio.

| Command | Opcode | Sent bytes | Reply (Command Complete) |
| --- | --- | --- | --- |
| HCI_Reset | 0x0C03 | `01 03 0C 00` | `04 0E 04 01 03 0C 00` |
| Read_Local_Version_Information | 0x1001 | `01 01 10 00` | `04 0E 0C 01 01 10 00 hv hr hr lv mf mf sv sv`: status, HCI version, HCI revision LE16, LMP version, manufacturer LE16, LMP subversion LE16 (9 bytes after the opcode) |
| Read_BD_ADDR | 0x1009 | `01 09 10 00` | `04 0E 0A 01 09 10 00 a0 a1 a2 a3 a4 a5`: status, then the address least significant byte first |
| Read_Local_Name | 0x0C14 | `01 14 0C 00` | `04 0E FC 01 14 0C 00 <248 bytes>`: status, then the name, NUL padded |

Reply sizes: version 9 bytes, name 249 bytes (status plus 248), address 7 bytes (status plus 6) **[S, not re-read]**; the same in FreeBSD's reply structures (`ng_hci.h:1109-1112,1462-1470,1499-1502`; name size `:82`, address size `:74`) **[F]**, and the radio answers `read_bd_addr` and `read_local_version_information`, and gives back names of 1 to 100 characters as set, behind `ng_h4` ([testing.md](testing.md) sections 2g and 2j) **[R]**.

## 3. Bring-up order

Speeds: after power-up the Zero 2 W radio answers at 115200 bit/s **[R]**, and so do the Pi 4 radio ([testing.md](testing.md) section 2m) and the Pi 5 radio ([pi5.md](pi5.md) section 6) **[R]**; the Pi 5 ROM stays at 115200 until the patch is loaded. Line settings 8 data bits, no parity, 1 stop bit are the spec's RS232 table; those lines were not in the fetched text; the Zero 2 W radio answers every command at 115200 8N1 **[R]**.

1. **Power low, then high.** Drive the power line (`shutdown-gpios`, active high: high = radio on) low, then high ([hardware.md](hardware.md) section 3). No source read states the minimum low time or the wait after high. Measured on the Pi 4 radio with `rpibtpower -L` ([testing.md](testing.md) section 2p), `rpibtpower -w ms` setting the wait after high (0 to 10000, default 150) **[R]**: with a low time of 10 or 20 ms the Reset exchange worked in 20 of 20 power-ups each; 0 ms (only the gap between two program starts) 29 of 30, 50 ms 18 of 20, 100 ms 26 of 30. The misses were Reset answers lost while the version read right after was answered, and no low time separates them. For the wait after high: 50 ms and 100 ms 10 of 10, 150 ms 9 of 10, 20 ms, 10 ms and 0 ms 0 of 10 each, so the minimum on that radio lies between 20 and 50 ms. The Zero 2 W and Pi 5 **[U]** (probe: the same two sweeps). This project's choice, not a hardware requirement: 100 ms low, 150 ms after high.
2. **Host UART at 115200, flow control on.** The radio's UART has CTS/RTS wired on all three boards ([hardware.md](hardware.md) section 3). On the Zero 2 W the radio answers only while the host's RTS line (pin 31, the radio's CTS) is low: with the pin left alone it answered 0 of 4 commands, with the pin driven low across the power cycle every one **[R]**. Whether the level matters at the moment of power-up or only while bytes flow was not separated **[U]** (probe: a scope on RTS during power-up).
3. **HCI_Reset** `01 03 0C 00`, expect `04 0E 04 01 03 0C 00`. This project waits 100 ms before the next command (`rpibtfw -r ms` and `rpibtprobe -r ms` set it, 0 to 10000). On the Pi 4 radio waits of 100, 50, 20, 10 and 0 ms were followed by a working Reset and version read in 7, 10, 9, 8 and 10 of 10 power-ups; the misses are the lost Reset answers of step 1 and do not follow the wait, so no minimum above 0 ms was found there **[R]**. The Zero 2 W and Pi 5 **[U]**. On the Pi 4 the first HCI_Reset after a power-up is often not answered, and the commands after it are. In `tools/fw-test.sh -n 20` the first Reset was lost in 19 of 20 power-ups, and in 2 of those the radio answered nothing at all, so `probe` and `patch` passed 18 of 20; the same power-up and probe typed in a loop got the first Reset answered 20 of 20, and 10 of 10 with a patch load before each power-off **[R]**. Why the script's power-ups lose the first answer is not known **[U]**. `rpibtprobe` sends Reset a second time when the first gets no answer; `rpibtfw` does not; in the 2 silent power-ups its load failed.
4. **Read_Local_Version** `01 01 10 00`. The LMP subversion tells the chip revision; which value belongs to which patch file (§8) is **[U]** except for the Zero 2 W: its radio reports HCI version 7, revision 0x0000, LMP version 7, manufacturer 0x000F, subversion 0x2209, and takes `BCM43430A1.hcd` **[R]**.
5. **Read_Local_Name** `01 14 0C 00`. The name before the patch is the start of the patch file's name on the two radios read: `BCM43430A1` on the Zero 2 W **[R]**, `BCM4345C0` on the Pi 4 ([testing.md](testing.md) section 2m); on the Pi 5 `BCM4345C0` as well ([pi5.md](pi5.md) section 6) **[R]**.
6. **Vendor reads, for information** are not used: the vendor read commands that report the chip id, build and feature bits are not described in any source this project may use **[U]** (probe: the vendor's HCI command reference, or a captured Pi OS exchange). Nothing in this order depends on them.
7. **Optional early speed change**, before the patch, with the command of step 13; at this point the radio runs the ROM code. Whether the ROM code takes the command was not tried **[U]** (probe: step 13 right after step 3, then Read_Local_Version at the new speed). This project downloads at 115200 **[R]**; the gain would be for the 30 to 64 kB file only.
8. **Download Minidriver** `01 2E FC 00`, expect `04 0E 04 01 2E FC 00`. Wait **50 ms**: this project's choice, enough in every load measured **[R]**; on the Pi 4 radio 0, 10, 20 and 50 ms each gave 3 of 3 complete loads, so no minimum above 0 ms was found there (`rpibtfw -m ms`, default 50) **[R]**; the Zero 2 W and Pi 5 **[U]**.
9. **Every record of the patch file** (§4), each sent with the H4 indicator, this project waits for each Command Complete before the next record and checks its status (its choice); every record was answered with status 0 **[R]**. Whether the radio takes records sent without waiting **[U]**.
10. **Launch RAM** is the last record (§4). This project waits **250 ms**, enough in every load measured **[R]**. On the Pi 4 radio `rpibtfw -l ms` gave 3 of 3 complete loads at 250 ms, 2 of 3 at 100 ms and 0 of 3 at 50, 20 and 0 ms, so the minimum there lies between 100 and 250 ms and the default has little margin **[R]**; the Zero 2 W and Pi 5 **[U]**. The radio answers at **115200** after the launch **[R]**; those loads ran at 115200 throughout, so whether a launch after an early speed change (step 7) puts the radio back at 115200 is **[U]** (probe: after such a load, HCI_Reset at both speeds).
11. **HCI_Reset again** (this project's choice; answered after every load **[R]**), then optionally Read_Local_Version and Read_Local_Name for the log.
12. **Write_BD_ADDR** if the address is a default one (§6): `01 01 FC 06 a0 a1 a2 a3 a4 a5`, address least significant byte first, expect `04 0E 04 01 01 FC 00`. The new address is in force after the next HCI_Reset (the Pi script resets after writing) **[P]** `bthelper`. This project sends it before the final speed change (its choice).
13. **Final speed.** This project does not go above **3000000**. Whether a higher speed needs a clock command first, and that command's layout, are not in any source this project may use **[U]** (probe: the vendor's HCI command reference). Whether the 43430A0/A1 silicon takes speeds above 2000000 is not stated in any source read **[U]** (probe: Read_Local_Version to identify the revision, then a speed test on that chip). Then **Update UART Baud Rate** `01 18 FC 06 00 00 b0 b1 b2 b3` (two zero bytes, then the speed as LE32), expect `04 0E 04 01 18 FC 00`; **after** the Command Complete arrives, set the host UART to the same speed. This is the layout this project's loader sends; no run has changed the speed of a radio yet (section 10), so the layout, the speed the Command Complete comes back at and any wait before the host switches are **[U]** (probe: `rpibtfw` at a higher speed on a UART with a baud clock, then Read_Local_Version at the new speed). Pi default is 3000000 **[P]**: parameters `00 00 C0 C6 2D 00`.
14. **Sleep mode** (Set Sleep Mode `0xFC27`, §7) is not sent by this project.
15. **SCO routing** (`0xFC1C`, Write PCM Interface Params, 5 parameter bytes): the Pi helper sends `01 1C FC 05 01 02 00 01 01` to route SCO audio over HCI **[P]** `bthelper`. The name and meaning of each of the 5 bytes **[U]** (probe: the vendor's HCI command reference, or a captured Pi OS exchange). Needed only for SCO over HCI; a first release can skip it.
16. The controller is now an ordinary HCI controller; the stack takes over.

## 4. The patch (.hcd) file

Parsed from `BCM43430A1.hcd`, `BCM43430B0.hcd`, `BCM4345C0.hcd`, `BCM4345C5.hcd` (all four obey the same layout, they end exactly on a record boundary) **[P]**:

- A file is a sequence of records without the H4 indicator: **opcode LE16, length 1 byte, `length` payload bytes**; 3 + length bytes per record. Parsing to the end of the file consumes it exactly. This project's parser stops when fewer than 3 bytes remain and rejects a record whose length runs past the end as a corrupt file.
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

Waits: 50 ms after Download Minidriver, 250 ms after Launch RAM, 100 ms after each HCI_Reset; each can be set from 0 to 10000 ms with `rpibtfw -m`, `-l` and `-r`. All three defaults are this project's choices, enough in every load measured **[R]**. On the Pi 4 radio the waits after Download Minidriver and after Reset can be 0 ms, the one after Launch RAM cannot go below about 100 to 250 ms (steps 3, 8, 10); on the Zero 2 W the minimums are **[U]**. Baud after the launch: 115200 (step 10). Name strings found in the files: `BCM43438A1 37.4MHz Raspberry Pi 3-0141` (`BCM43430A1.hcd`), `BCM43430B0 37.4MHz wlbga_iLNA_iTR [Baseline: 0092]` and `BCM43455 37.4MHz Raspberry Pi 3+-0190` **[P]**. Version and name after the patch on the Zero 2 W: the HCI revision goes from 0x0000 to 0x01FC, the LMP subversion stays 0x2209, and Read_Local_Name returns the file's string instead of `BCM43430A1` **[R]**. On the Pi 4 radio `BCM4345C0.hcd` takes the HCI version from 7 to 9 (Bluetooth 5.0), the HCI revision from 0x0000 to 0x017e and the company from 0x000f to 0x0131; the LMP subversion stays 0x6119, the name goes from `BCM4345C0` to `BCM43455 37.4MHz Raspberry Pi 3+-0190` and the address from AA:AA:AA:AA:AA:AA to one under the Raspberry Pi vendor prefix; the load is 323 records in 6.4 s at 115200 **[R]**. The file for B0 silicon **[U]** (probe: Read_Local_Name and Read_Local_Version before and after the launch).

## 5. Speed and flow control

| Case | Speed | Flow | Source |
| --- | --- | --- | --- |
| Firmware's tree, PL011 on the radio (all three boards) | `max-speed` 3000000 | RTS/CTS wired | the dumps and the Pi 5 board's tree, [hardware.md](hardware.md) section 3; the Pi 5 UART node has `uart-has-rtscts`, `auto-flow-control` |
| Firmware's tree, mini UART node (Zero 2 W and Pi 4 only) | `max-speed` 460800 | flow control of that route **[U]** | the dumps, [hardware.md](hardware.md) sections 3.1, 3.2 (U7, U16) |
| `btuart` script, PL011 with the 4-pin `uart0_pins` (CTS/RTS present) | 3000000 | `flow` | **[P]** |
| `btuart`, PL011 without those pins | 921600 | `noflow` | **[P]** |
| `btuart`, radio on the mini UART | 460800 | `noflow` | **[P]** |

The FreeBSD copy of the mainline tree gives the PL011 the pin groups 30, 31 and 32, 33 on the Zero 2 W and the Pi 4 ([hardware.md](hardware.md) sections 3.1, 3.2), and `btuart` tests the live tree for four pins **[P]**; the Pi 4 firmware's own tree gives the PL011 only pins 32 and 33 and leaves 30 and 31 unmuxed (`dtc` of the card's `bcm2711-rpi-4-b.dtb`) **[R]**. Whether the radio needs RTS/CTS at power-up is step 2 **[U]**. The effect of running 3000000 with no flow control (lost bytes when the host stalls) is the reason the Pi script picks lower speeds without it; the chip's behaviour without CTS asserted at power-up **[U]** (probe: tie CTS low, run steps 1 to 4 and 13).

## 6. The radio's address

- The patch holds a default: in the `BRCMcfgS` block of record 1, the bytes `03 06` (file offset 0x1F in all three shipped files; 06 is the length), then the address in least-significant-byte-first order **[P]**:

| File | Bytes in the file | Address as printed |
| --- | --- | --- |
| BCM43430A1 | `AC 1F 12 A1 43 43` | 43:43:A1:12:1F:AC |
| BCM43430B0 | `AC 1F 37 B0 43 43` | 43:43:B0:37:1F:AC |
| BCM4345C0 | `AC 1F 00 C0 45 43` | 43:45:C0:00:1F:AC |
| BCM4345C5 | `AC 1F 00 C5 45 43` | 43:45:C5:00:1F:AC |

- Before the patch the Zero 2 W radio reports AA:AA:AA:AA:AA:AA, not the default of its file. After the patch it reports an address under the prefix d8:3a:dd, the same in ten power cycles, although no Write_BD_ADDR was sent and the file's default is 43:43:A1:12:1F:AC **[R]**. This radio has an address of its own, readable only once the patch runs; where it is stored **[U]**. The serial rule below was therefore not exercised on this board.
- On the Pi 5 `rpibtfw -S auto` finds no board serial under UEFI and leaves the file default 43:45:c0:00:1f:ac, so two Pi 5 boards would share an address; `rpibt_bdaddr` sets one **[R]**.
- A radio showing one of the file defaults after the patch has no address of its own. The Pi 5 board's device tree carries a 6-byte `local-bd-address` in the `bluetooth` node (all zero as dumped, [hardware.md](hardware.md) section 3.3); for the Zero 2 W and Pi 4 and for who fills it **[U]** (probe: `ofwdump` of the node on a running board; the Zero 2 W was read with the radio off).
- The Pi helper treats any address starting `43:43:` or `43:45:`, or equal to AA:AA:AA:AA:AA:AA, as unset **[P]** `bthelper`. Rule from the board serial: take the 16 hex digits of `serial-number`, drop the first 8, keep the last three bytes (digits 3 to 8 of those 8), XOR each with 0xAA, and prefix `b8:27:eb`: printed `b8:27:eb:(s1^aa):(s2^aa):(s3^aa)` **[P]** `btuart`, `bthelper`. Example, tail bytes 12 34 56: `b8:27:eb:b8:9e:fc`. On FreeBSD the serial is read with `ofwdump -P serial-number /`, which prints the node, the property name, a hex dump and the value as a quoted string; `rc.d/rpibt` takes the quoted string (read on the Zero 2 W, 2026-12-03). `btuart` gives no address on a Pi 4 but `bthelper` computes the same rule for every board.
- **Write_BD_ADDR parameter byte order: least significant byte first**, the reverse of the printed form. The Pi helper sends `(s3^aa) (s2^aa) (s1^aa) EB 27 B8` **[P]**. For `b8:27:eb:12:34:56` the command is `01 01 FC 06 56 34 12 EB 27 B8`.

## 7. Sleep modes

Set Sleep Mode is vendor command `0xFC27`; its parameter layout is not described in any source this project may use **[U]** (probe: the vendor's HCI command reference, or a captured Pi OS exchange). The Pi 5 board's `bluetooth` node has only `shutdown-gpios` and no host-wake or device-wakeup line ([hardware.md](hardware.md) section 3.3); the Pi 4's firmware tree has the same: both `bluetooth` nodes carry `compatible`, `max-speed`, `shutdown-gpios` and `status` and nothing else (read from the card's `bcm2711-rpi-4-b.dtb`, [hardware.md](hardware.md) section 3.2) **[R]**; the Zero 2 W's tree **[U]**. The Pi helper scripts do not send the command **[P]**, so on that path the radio runs on its power-up default. What that default is, and whether the radio stops listening on its UART when idle without BT_WAKE, **[U]** (probe: after the patch, leave the link idle 10 s, send Read_Local_Version, see whether it answers; repeat with RTS/CTS traces). The probe ran on both radios, with the radio's CTS asserted and nothing sent for 10 s: on the Zero 2 W HCI_Reset and the reads after it were answered, 1 of 1; on the Pi 4 the unpatched radio answered 3 of 3 and the patched radio 1 of 1 **[R]**. That shows no sleep with CTS asserted; with RTS released it was not tried. If the idle probe shows sleeping, a way to turn sleep off has to be found first (the layout above is **[U]**).

## 8. What differs between the families

| | Zero 2 W (43430/43436 family) | Pi 4 B, Pi 5 B (CYW43455) |
| --- | --- | --- |
| Patch file | `BCM43430A1.hcd` on the board measured (subversion 0x2209, name `BCM43430A1`) **[R]**; `BCM43430B0.hcd` for B0 silicon, whose subversion is not known **[U]** | `BCM4345C0.hcd` on the Pi 4 and the Pi 5 (subversion 0x6119, name `BCM4345C0`) **[R]** |
| Name string in the patch | `BCM43430B0 37.4MHz wlbga_iLNA_iTR [Baseline: 0092]` | `BCM43455 37.4MHz Raspberry Pi 3+-0190` |
| Default address in the patch | 43:43:B0:37:1F:AC (A1: 43:43:A1:12:1F:AC) | 43:45:C0:00:1F:AC |
| `max-speed` in the device tree | 3000000 on PL011, 460800 on mini UART | 3000000 on PL011; Pi 5 uses an SoC UART (`uarta`, `brcm,bcm7271-uart`, 3000000), not RP1 |
| Power line | SoC GPIO 42 | Pi 4: GPIO expander line 0 (not a SoC pin); Pi 5: GPIO 29 of the `gio` bank ([hardware.md](hardware.md) section 3) |
| UART clock command above 3 Mbit/s | 43430A0/A1 above 2000000 **[U]** (step 13) | none known to be needed; the nodes stay at 3000000 |
| Radio's reported chip name before the patch | `BCM43430A1` **[R]** | `BCM4345C0` on the Pi 4 and the Pi 5 **[R]** |

The Zero 2 W measured takes `BCM43430A1.hcd` **[R]**. Whether other Zero 2 W boards carry B0 silicon **[U]**.

## 9. Test vectors (hex)

| Direction | Bytes | Meaning |
| --- | --- | --- |
| host to radio | `01 03 0C 00` | HCI_Reset |
| radio to host | `04 0E 04 01 03 0C 00` | Reset complete |
| host to radio | `01 01 10 00` | Read_Local_Version |
| radio to host | `04 0E 0C 01 01 10 00 07 00 00 07 0F 00 09 22` | Zero 2 W before the patch: HCI 7, revision 0x0000, LMP 7, manufacturer 0x000F, subversion 0x2209 **[R]** |
| radio to host | `04 0E 0C 01 01 10 00 07 FC 01 07 0F 00 09 22` | the same radio after `BCM43430A1.hcd`: revision 0x01FC **[R]** |
| host to radio | `01 09 10 00` | Read_BD_ADDR |
| radio to host | `04 0E 0A 01 09 10 00 AC 1F 00 C0 45 43` | unset address 43:45:C0:00:1F:AC (built from the file; not seen on a radio) |
| radio to host | `04 0E 0A 01 09 10 00 AA AA AA AA AA AA` | Zero 2 W before the patch **[R]** |
| host to radio | `01 14 0C 00` | Read_Local_Name |
| host to radio | `01 2E FC 00` | Download Minidriver |
| radio to host | `04 0E 04 01 2E FC 00` | complete |
| host to radio | `01 4C FC 46 00 9C 21 00 42 52 43 4D 63 66 67 53 ...` | first record of `BCM4345C0.hcd` (indicator added, 70-byte payload, address 0x00219C00) **[P]** |
| host to radio | `01 4C FC 46 10 18 21 00 42 52 43 4D 63 66 67 53 ...` | first record of `BCM43430A1.hcd` as sent to the Zero 2 W (70-byte payload, address 0x00211810); answer `04 0E 04 01 4C FC 00` **[R]** |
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

## 10. What the Zero 2 W run measured

One board, radio on the mini UART at 115200 bit/s, pin 31 low while powered; the run is in [testing.md](testing.md) section 2f. The trace of one bring-up holds 128 commands and 128 Command Complete events: Reset, Read_Local_Version, Read_BD_ADDR, Download Minidriver, the 121 records of `BCM43430A1.hcd`, then Reset, Read_Local_Version and Read_BD_ADDR again.

| Claim above | Measured |
| --- | --- |
| Reply layouts of Reset, Read_Local_Version, Read_BD_ADDR, Download Minidriver, Write RAM and Launch RAM (§2, §4, §9) | as written, byte for byte; every status 0 |
| Record count of `BCM43430A1.hcd` (§4) | 121 sent, 121 answered |
| Waits of 50 ms, 250 ms and 100 ms (§3, §4) | enough in 11 of 11 loads; shorter waits were not tried on the Zero 2 W (`rpibtfw -r`, `-m`, `-l` set them); the Pi 4 radio's minimums are in step 3, 8 and 10 |
| Radio back at 115200 after the launch (§3 step 10) | the Reset after the launch is answered at 115200 |
| Patch time | 3272 or 3273 ms in ten cycles at 115200 |
| Version after the patch (§4) | HCI revision 0x0000 to 0x01FC; LMP subversion 0x2209 unchanged |
| Name (§3 step 5, §4) | `BCM43430A1` before, `BCM43438A1 37.4MHz Raspberry Pi 3-0141` after |
| Address (§6) | AA:AA:AA:AA:AA:AA before the patch; the radio's own address after it, no Write_BD_ADDR sent |
| RTS (§3 step 2) | the radio answers only with pin 31 low |
| Idle 10 s after the patch (§7) | still answers, with pin 31 low |

Where the bytes differed from the text: the version reply of §9 was an invented example (HCI 6, subversion 0x6119) and now shows the measured one; the address before the patch is AA:AA:AA:AA:AA:AA and not the file default; the default address in the file follows the bytes `03 06`, not a tag 0x06 and a length; the expected patch file was B0 and the radio takes A1. Not exercised: Write_BD_ADDR, the speed change, Read_Local_Name through `rpibtfw` (only `rpibtprobe` sends it).
