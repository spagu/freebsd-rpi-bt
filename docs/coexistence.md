# Coexistence with Wi-Fi

The two radios share one antenna. When both run, the Wi-Fi firmware divides the air time between them. This document holds what is known about the Wi-Fi firmware's coexistence settings, from the firmware images, their NVRAM files and two other drivers. Written on 2026-11-29; nothing here was measured. It is input for the coexistence task, which comes after a Bluetooth link works.

The Wi-Fi side is the driver `cywfm`. It reads the firmware's `btc_mode` once at load and shows it as the read-only `sysctl hw.cywfm.btc_mode`; it writes no coexistence setting.

## Sources and marks

| Mark | Meaning |
| --- | --- |
| **[F]** | FreeBSD 15.1-RELEASE-p7 kernel sources (`/usr/src/sys` on the Zero 2 W) and the manual pages installed on that board (mdoc source, `zcat /usr/share/man/...`); file and line given |
| **[L]** | Linux `drivers/net/wireless/broadcom/brcm80211/brcmfmac` (`master`, read from git.kernel.org on 2026-11-29): `btcoex.c`, `cfg80211.c`, `common.c` |
| **[O]** | OpenBSD `sys/dev/ic/bwfm.c` and `sys/dev/sdmmc/if_bwfm_sdio.c` (`master` of the source mirror, read on 2026-11-29) |
| **[R]** | from this repo or read on a board (file or command named) |
| **[U]** | unverified: to be checked on the chip, with the probe given |

Facts only, no code taken over.

## 1. The firmware's coexistence variables

**Names in the firmware images** (`strings`, RAM part only; the ROM may hold more) **[R]**:

| Image | Names |
| --- | --- |
| Pi 4, Pi 5: `cyfmac43455-sdio-standard.bin` 7.45.286 | `btc_mode`, `btc_params%d`, `btc_flags`, `btc_lescan_params`, `btc_dos_status` |
| CYW43456: `brcmfmac43456-sdio.bin` 7.45.96.252 | `btc_mode`, `btc_params%d`, `btc_flags` |
| Zero 2 W: `brcmfmac43436s-sdio.bin` 7.45.96.s1 | `btc_mode`, `btc_params%d`, `btc_flags` |

`btc_params%d` is the form in which the firmware reads NVRAM entries such as `btc_params8`. The word list of `cap` has no coexistence word on either board (it has `btamp`, which is Bluetooth AMP, a different feature) (read from the chips on 2026-11-29) **[R]**.

**NVRAM defaults** (the NVRAM files the Wi-Fi driver `cywfm` ships) **[R]**:

| Entry | Pi 4 (`brcmfmac43455-sdio.txt`; the Pi 5 uses the same file, the Wi-Fi driver has no own list for it) | CYW43456 (`brcmfmac43456-sdio.txt`) | Zero 2 W (`brcmfmac43436s-sdio.txt`) |
| --- | --- | --- | --- |
| `btc_mode` | 1 (lines 17 and 95, given twice) | 1 (17 and 95) | 1 (65) |
| `btc_params8` | `0x4e20` (96) | `0x4e20` (96) | `0x4e20` (66) |
| `btc_params1` | `0x7530` (97) | `0x7530` (97) | `0x7530` (67) |
| `btc_params50` | `0x972c` (98) | not set | not set |
| `boardflags` | `0x00480201`, comment "bit1 for btcoex" (21-22) | same | `0x00404201` (14) |

The block of the last three entries is headed "Improved Bluetooth coexistence parameters" (from Cypress, on the CYW43455 files). What each `btc_params` number means and what `btc_mode` 1 selects is not in any source read here **[U]**. The `boardflags` comment numbers its bit in a way the value does not settle (bit 1, value 2, is clear in all three files) **[U]**. The `ltecx*` entries of the CYW43455 files are LTE coexistence (WCI-2), not Bluetooth, and `muxenab=0x1` of the Zero 2 W file is the firmware's pin mux ("0x1 for UART enable"), not the Bluetooth UART of the SoC; neither is touched.

## 2. What the other drivers do

- **OpenBSD `bwfm(4)`** sets no coexistence variable at all: no `btc`, `coex` or Bluetooth name in `bwfm.c` or `if_bwfm_sdio.c` **[O]**.
- **Linux `brcmfmac`** writes no `btc_mode` (none of the three files read names it). It reads and writes `btc_params` with a register number: a read sends the number as the input word and gets the value back, a write sends the number and the value as two 32-bit words (`brcmf_btcoex_params_read()`, `brcmf_btcoex_params_write()`, `btcoex.c:98-127`) **[L]**. It does so only around DHCP: `cfg80211`'s critical-protocol hook for DHCP (`crit_proto_start`, `cfg80211.c:5909-5927`) samples `btc_params` 27 twelve times and, when bits `0x6` read 2 more than twice (an SCO or eSCO link), saves registers 66, 41, 68 and writes `0x2710`, `0x33`, `0x190`; after a timer it saves 50, 51, 64, 65, 71 and writes `0x8022`, 0, 0, 0, 0; the end of DHCP (`crit_proto_stop`, 5930-5940) or a disconnect (1774) restores them (`btcoex.c:21-34`, 139-190, 196-226, 405-481) **[L]**. The Bluetooth radio itself is run by a separate Linux driver outside `brcmfmac`, not read here.

## 3. Open questions

1. **[U]** What `btc_mode` 1 selects and what each `btc_params` register means. No source read so far says.
2. **[U]** Whether `btc_mode` 1 costs Wi-Fi air time while the Bluetooth radio is in reset. Probe: TCP both ways on one board with `btc_mode` 1 and 0. It needs a write to the Wi-Fi firmware, so it runs only with the owner's consent.
3. **[U]** Whether the DHCP window that Linux opens around an SCO link is needed here. It can be answered only with a Bluetooth audio link up.
4. **[U]** What the Wi-Fi driver would have to offer: a tunable for `btc_mode`, writes of `btc_params`, or nothing. Decided from measurements with both radios running.
