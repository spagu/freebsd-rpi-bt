# Coexistence with Wi-Fi

The two radios share one antenna. When both run, the Wi-Fi firmware divides the air time between them. This document holds what is known about the Wi-Fi firmware's coexistence settings, from the firmware images, their NVRAM files and one other driver. Sections 1 to 3 come from the firmware images, NVRAM files and one other driver and were not measured; section 4 is one run on the Pi 4 with both radios active.

The Wi-Fi side is the driver `cywfm`. It reads the firmware's `btc_mode` once at load and shows it as the read-only `sysctl hw.cywfm.btc_mode`; it writes no coexistence setting. On the Pi 4 the sysctl reads 0 although the NVRAM file of section 1 sets 1 **[R]**; why is not known **[U]**.

## Sources and marks

| Mark | Meaning |
| --- | --- |
| **[F]** | FreeBSD 15.1-RELEASE-p7 kernel sources (`/usr/src/sys` on the Zero 2 W) and the manual pages installed on that board (mdoc source, `zcat /usr/share/man/...`); file and line given |
| **[O]** | OpenBSD `sys/dev/ic/bwfm.c` and `sys/dev/sdmmc/if_bwfm_sdio.c` (`master` of the source mirror) |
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

`btc_params%d` is the form in which the firmware reads NVRAM entries such as `btc_params8`. The word list of `cap` has no coexistence word on either board (it has `btamp`, which is Bluetooth AMP, a different feature) (read from the chips) **[R]**.

**NVRAM defaults** (the NVRAM files the Wi-Fi driver `cywfm` ships) **[R]**:

| Entry | Pi 4 (`brcmfmac43455-sdio.txt`; the Pi 5 uses the same file, the Wi-Fi driver has no own list for it) | CYW43456 (`brcmfmac43456-sdio.txt`) | Zero 2 W (`brcmfmac43436s-sdio.txt`) |
| --- | --- | --- | --- |
| `btc_mode` | 1 (lines 17 and 95, given twice) | 1 (17 and 95) | 1 (65) |
| `btc_params8` | `0x4e20` (96) | `0x4e20` (96) | `0x4e20` (66) |
| `btc_params1` | `0x7530` (97) | `0x7530` (97) | `0x7530` (67) |
| `btc_params50` | `0x972c` (98) | not set | not set |
| `boardflags` | `0x00480201`, comment "bit1 for btcoex" (21-22) | same | `0x00404201` (14) |

The block of the last three entries is headed "Improved Bluetooth coexistence parameters" (from Cypress, on the CYW43455 files). What each `btc_params` number means and what `btc_mode` 1 selects is not in any source read here **[U]**. The `boardflags` comment numbers its bit in a way the value does not settle (bit 1, value 2, is clear in all three files) **[U]**. The `ltecx*` entries of the CYW43455 files are LTE coexistence (WCI-2), not Bluetooth, and `muxenab=0x1` of the Zero 2 W file is the firmware's pin mux ("0x1 for UART enable"), not the Bluetooth UART of the SoC; neither is touched.

## 2. What the other driver does

- **OpenBSD `bwfm(4)`** sets no coexistence variable at all: no `btc`, `coex` or Bluetooth name in `bwfm.c` or `if_bwfm_sdio.c` **[O]**.

## 3. Open questions

1. **[U]** What `btc_mode` 1 selects and what each `btc_params` register means. No source read so far says.
2. **[U]** Whether `btc_mode` 1 costs Wi-Fi air time while the Bluetooth radio is in reset. Probe: TCP both ways on one board with `btc_mode` 1 and 0. It needs a write to the Wi-Fi firmware, which no run has done; section 4 was measured at the value the driver reads (0).
3. **[U]** Whether any coexistence setting has to change while an SCO or eSCO link is up. It can be answered only with a Bluetooth audio link up.
4. **[U]** What the Wi-Fi driver would have to offer: a tunable for `btc_mode`, writes of `btc_params`, or nothing. Decided from measurements with both radios running.

## 4. Wi-Fi alone and with Bluetooth active on the Pi 4

Pi 4 Model B, FreeBSD 15.1, `hw.cywfm.btc_mode` 0 as read, Wi-Fi associated on channel 1 (2.4 GHz, 802.11g), the Bluetooth radio on the mini UART with `rc.d/rpibt` ([testing.md](testing.md) section 2p). Nothing was written to the Wi-Fi firmware. The Bluetooth load was `hccontrol inquiry` repeated back to back: the only Bluetooth peer in reach refused connections, so `l2ping` traffic was not available. Each condition ran 30 pings at 0.2 s to the router and three transfers of 50 MB over TCP to a wired-side PC, one after the other. Measured **[R]**.

| Condition | TCP Mbit/s (three runs) | Ping to the router, mean, maximum, loss |
| --- | --- | --- |
| Bluetooth stack stopped, first set | 34.5, 36.0, 36.7 | 12.8 ms, 151 ms, 0 of 30 |
| Bluetooth stack running, inquiry repeating | 16.6, 35.4, 35.2 | 216 ms, 505 ms, 0 of 30 |
| Bluetooth stack stopped, second set | 36.7, 36.9, 36.7 | 15.2 ms, 122 ms, 0 of 30 |

The median over the six runs without Bluetooth is 36.7 Mbit/s; with the inquiry load it is 35.4 (96 percent), but the first transfer ran at 16.6. The ping mean rose from 13 to 15 ms to 216 ms while the radio inquired, and no ping was lost. Small packets waited far longer than a bulk transfer slowed; that fits an inquiry holding the antenna for long stretches, but the cause was not isolated **[U]**. Why the first transfer was slow is not known **[U]**. Three runs per condition are not a distribution, and the load was Bluetooth scanning, not a data link: throughput and latency with an `l2ping` or audio link, and with `btc_mode` changed, are **[U]**.
