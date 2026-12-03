# Patch files of the radios

The Bluetooth radio needs a patch file loaded after power-up before it is usable (format and use: [docs/chip.md](../docs/chip.md)). These are those files, unchanged, as the board vendor's distribution ships them. They are **not** under this repository's BSD-2-Clause licence.

## Files and licences

| File | Radio, boards | Size (bytes) | Copyright | Licence |
| --- | --- | --- | --- | --- |
| `broadcom/BCM43430B0.hcd` | 43430 family: Pi Zero 2 W (expected) | 44376 | Broadcom Corporation | [LICENCE.cypress](LICENCE.cypress) |
| `broadcom/BCM43430A1.hcd` | 43430 family, A1 silicon | 30049 | Broadcom Corporation | [LICENCE.cypress](LICENCE.cypress) |
| `broadcom/BCM4345C0.hcd` | CYW43455: Pi 4 Model B, Pi 5 Model B | 63806 | Broadcom Corporation | [LICENCE.cypress](LICENCE.cypress) |

Copyright holder and licence are taken from `debian/copyright` of the source repository (stanza `debian/firmware/broadcom/*`: "Copyright (c) 2000-2003 Broadcom Corporation", licence "Cypress Wireless Connectivity Devices Driver End User License Agreement (Source and Binary Distribution)"). The licence text here is copied from that file word for word. The file `LICENSE.cypress` that sits next to the patch files upstream holds a web page, not the text, so it was not used.

The same `debian/copyright` quotes the distributor of the files: "The firmwares are released to us ... by Cypress, on the expectation that we will release them to our users, both directly in our own images and indirectly via places such as the bluez-firmware repo."

## Which file a board needs

The radio reports an LMP subversion in its answer to `Read_Local_Version`, and the file follows from it:

| LMP subversion | File |
| --- | --- |
| `0x410C` | `BCM43430B0.hcd` |
| `0x2209` | `BCM43430A1.hcd` |
| `0x6119` | `BCM4345C0.hcd` |

The values come from the table of the Linux driver for this radio family. Which value each board reports is unverified **[U]** until `Read_Local_Version` has run on it.

## What the licence says

In short, and not as legal advice:

- You may **reproduce and distribute** the files **in object code form only**.
- **Only for use with** the integrated circuits of the licensor.
- You may **not** modify them, make derivative works, decompile, disassemble or reverse engineer them.
- No warranty. The licence ends if its terms are broken.
- Export control laws apply.

Read the full text before you pass these files on. If you do not accept the terms, delete this directory: the sources do not need it, and `tools/fetch-firmware.sh` then downloads the files instead.

## Source

`RPi-Distro/bluez-firmware`, directory `debian/firmware/broadcom/`, at the commit named in [tools/firmware.list](../tools/firmware.list). That file also holds the SHA-256 of every file. `tools/fetch-firmware.sh` checks the sum before it uses a file, whether it comes from here or from the network.

## Names

The files keep their upstream names, here and where they are installed.
