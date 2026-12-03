# Low Energy on FreeBSD 15.1: what the netgraph stack does with it

This document records what the Bluetooth stack of FreeBSD 15.1 does with Low Energy (LE) on a link that carries standard HCI, and what it lacks. It was read on 2026-12-03 from the FreeBSD sources. Nothing here ran against the radio; the test plan in section 7 is untested.

## Sources and marks

| Mark | Meaning |
| --- | --- |
| **[F]** | FreeBSD 15.1-RELEASE-p7 sources (sparse checkout of `freebsd/freebsd-src`); file and line given, paths relative to the tree root, `sys/netgraph/bluetooth` abbreviated `ngbt/` |
| **[S]** | Bluetooth Core Specification, section named; the specification text was not on hand, sections are cited from memory and count as unverified until compared |
| **[U]** | unverified: the probe that would settle it is given |

Facts only. Layer background: [findings.md](findings.md) section 9 (this document extends it), [chip.md](chip.md) for H4.

## 1. HCI layer (`ng_hci`)

**Commands.** A command goes down unchecked; only the completion is post-processed.

- Command Complete of any LE opcode is dispatched to `process_le_params` (`ngbt/hci/ng_hci_cmds.c:231-233`, `817-868`). It accepts, with no further action, OCF 0x01-0x12, 0x14, 0x15, 0x17, 0x18, 0x1a-0x1f (event mask, buffer size, features, random address, advertising parameters and data, scan response, advertise and scan enable, create-connection-cancel, white list, channel classification and map, encrypt, rand, LTK replies, supported states, test commands) **[F]**.
- Create Connection (0x0d), Connection Update (0x13), Read Remote Features (0x16) and Start Encryption (0x19) must arrive as Command Status; as Command Complete they return `EINVAL` (`ng_hci_cmds.c:852-860`). The reverse holds in `process_le_status` (877-926) **[F]**.
- **LE Read Buffer Size is not interpreted** (`ng_hci_cmds.c:824`, `892`). The unit's buffer descriptor is set only by the classic Read Buffer Size, and only before the unit is READY (`ng_hci_cmds.c:692-723`) **[F]**.
- Defined in the header but absent from both switches: Read/Write Suggested Default Data Length 0x23/0x24 (`ngbt/include/ng_hci.h:1797-1810`), Read Buffer Size v2 0x60 (1812). Their Command Complete returns `EINVAL` from `ng_hci_process_event`. The event has already been copied to the raw hook (`ngbt/hci/ng_hci_main.c:719`), so userland sees it; the error goes back to whoever sent the packet into `drv` **[F]**.
- ng_hci itself sends one LE command: LE Create Connection for an L2CAP request (`ngbt/hci/ng_hci_ulpi.c:486-650`, parameters fixed at 618-640: scan interval and window 4 units, connection interval 0x0f, latency 0, timeout 0x0c80, CE length 1, own address public) **[F]**. It never sets the LE event mask or the LE host support bit.

**Events.** `NG_HCI_EVENT_LE` (0x3e) goes to `le_event` (`ng_hci_evnt.c:128-130`, `581-607`) **[F]**:

| Sub-event | Handling |
| --- | --- |
| 0x01 connection complete | `le_connection_complete` (471-569) |
| 0x02 advertising report | `le_advertizing_report` (379-469) |
| 0x03 connection update complete | `le_connection_update`: frees the event, "TBD" (571-577) |
| 0x04 remote features, 0x05 LTK request, 0x06 and later (remote parameter request, data length change, enhanced connection complete 0x0a, extended advertising) | freed silently (600-606) |

The return values of the three handlers are discarded (594-600). Vendor events (0xff) are freed without action (120). Any other unknown event returns `EINVAL` (205-208) **[F]**.

- Connection complete: link type is `NG_HCI_LINK_LE_RANDOM` when the address type is non-zero, else `LE_PUBLIC` (485-486; the values 2 and 3 of the specification fold into random) (`ng_hci.h:121-124`). It matches a pending connection of that type and address (495-499). Without one (peer connected to us, or `hccontrol le_connect` through the raw hook) it creates a connection in state `W4_LP_CON_RSP`, sends `LP_ConnectInd` upward (520-535), then sets the handle, sends `LP_ConnectCfm` and marks it OPEN at once (547-561). No role, interval or timeout is kept **[F]**.
- Advertising report: for each report it skips the event type, takes the address type and address, finds or creates a neighbour entry of link type LE public/random (`ng_hci_misc.c:218-236`), copies up to 240 bytes of advertising data (`ng_hci.h:84`) and stores the trailing RSSI byte in `page_scan_mode` (379-469). The entry is visible to userland through the neighbour cache message, with `addrtype` and `extinq_data` (`ng_hci.h:625-635`; filled at `ngbt/hci/ng_hci_main.c:497-509`), `hccontrol read_neighbor_cache` (`usr.sbin/bluetooth/hccontrol/node.c:216`); entries age out after `net.bluetooth.hci.max_neighbor_age`, 600 s (`ngbt/common/ng_bluetooth.c:50,119`). Event type (connectable, scan response) is dropped **[F]**.
- Buffers: LE links take the same pool as BR/EDR. A new connection of any non-SCO type reads the ACL total (`ng_hci_misc.c:289-290`); Number of Completed Packets credits the ACL pool for LE handles (`ng_hci_evnt.c:1163-1167`); an ACL packet is accepted up to the classic ACL size (`ng_hci_main.c:800-815`). That is correct only if the controller reports an LE buffer length of 0 (shared buffers) **[S]** Vol 4 Part E 7.8.2; with a separate LE size the host would exceed it **[U]**: compare `read_buffer_size` and `le_read_buffer_size` on the chip.
- Encryption Change (0x08) is shared with BR/EDR and reaches L2CAP (`ng_hci_evnt.c:148`, `930-980`). Line 972 calls `ng_hci_lp_enc_change(con, ...)` also after the branch that found no connection (`con` is NULL there) **[F]**: a defect, reachable only with an event for an unknown handle **[U]**.
- The ISO sub-events and bits exist in the header only as masks (`ng_hci.h:290-326`). The LE Meta bit is written twice with different values: `NG_HCI_EVMSK_LE_META` 0x1000000000000000 (286) and `NG_HCI_EVENT_MASK_LE` 0x2000000000000000 (1022); the latter is what `hccontrol` uses and matches bit 61 **[S]** Vol 4 Part E 7.3.1 **[F]**.

## 2. L2CAP (`ng_l2cap`)

- Fixed CIDs defined: signalling 1, connectionless 2, A2MP 3, ATT 4, LE signalling 5, SMP 6; dynamic LE range ends at 0x7f; LE minimum MTU 23 is defined and used nowhere (`ngbt/include/ng_l2cap.h:74-87`; no use in `ngbt/l2cap/*.c`) **[F]**.
- **ATT and SMP are local pseudo-channels.** Opening one does not signal anything: `ng_l2cap_l2ca_con_req` builds a connect response and marks the packet `M_PROTO2` (`ngbt/l2cap/ng_l2cap_ulpi.c:125-137`); `ng_l2cap_lp_deliver` hands it straight back to the receive path (`ng_l2cap_llpi.c:829-832`). The channel is keyed by HCI connection handle in the `lcid` field, not by CID (`ng_l2cap_ulpi.c:197-203`, `872-876`, `1008-1018`, `1237-1252`). Received CID 4 and 6 packets are looked up by handle and dropped without a log line if nobody has the channel open (`ng_l2cap_ulpi.c:1237-1252`, `silent`) **[F]**.
- Receive: CID 1 to the BR/EDR signalling parser, CID 5 to the LE one, CID 2 connectionless, anything else to data (`ng_l2cap_evnt.c:130-141`). Fragments with PB 0 or 2 start a PDU (`ng_l2cap_llpi.c:715`); transmit uses PB 0 on LE links (`ng_l2cap_llpi.c:549`, `ng_hci.h:397`) and splits at the classic ACL size (`ng_l2cap_llpi.c:582`, `ng_l2cap_main.c:276-284`). That PB 0 is accepted by a chip that also does BR/EDR **[S]** Vol 4 Part E 5.4.2 **[U]**.
- LE signalling (`ng_l2cap_evnt.c:278-348`): understands Command Reject, Connection Parameter Update Request (0x12) and Response (0x13); everything else gets Command Reject "not understood". The request is answered "accepted" with no check and no HCI LE Connection Update (360-366), the response is ignored (368-375); the host never sends a request (the case in `ng_l2cap_cmds.c:224` falls through into `panic`, unreachable today) **[F]**. The central must apply the update itself **[S]** Vol 3 Part A 4.20-4.21.
- **No LE credit-based channels** (LE Credit Based Connection Request 0x14 and later, LE PSMs): no code or constant (`ng_l2cap.h:308-319` ends at 0x13); `connect` with an LE address and CID 0 returns `EINVAL` (section 3) **[F]**.
- LE link from a socket: `connect` maps the address type to a link type (`ngbt/socket/ng_btsocket_l2cap.c:225-235`), sends `L2CA_Connect` with `linktype` (1244), L2CAP finds or requests the connection (`ng_l2cap_ulpi.c:84-98`), which becomes `LP_ConnectReq` and `ng_hci_lp_le_con_req` (`ng_hci_ulpi.c:91-111`) **[F]**.

## 3. Sockets

- `struct sockaddr_l2cap`: length, family, PSM, `bdaddr_t`, `l2cap_cid` (u16), `l2cap_bdaddr_type` (u8) (`ngbt/include/ng_btsocket.h:231-239`); types `BDADDR_BREDR` 0, `BDADDR_LE_PUBLIC` 1, `BDADDR_LE_RANDOM` 2 (`ngbt/include/ng_bluetooth.h:228-230`). The old 8-byte form is read as BR/EDR (`ng_btsocket_l2cap.c:2169-2172`) **[F]**.
- `connect(2)` (2140-2262) on a `SOCK_SEQPACKET` L2CAP socket (1984): PSM and CID together give `EINVAL`; BR/EDR needs a PSM; **LE needs CID 4 or 6, any other CID, including 0, gives `EINVAL`** ("not supported yet", 2182-2191). The source address type is forced to LE public (2234-2236) **[F]**. A userland program can therefore open an ATT channel to an LE device it names by address and type, and `send`/`recv` raw ATT PDUs; the MTU of the socket stays 672 (`ng_btsocket_l2cap.c:2016`, send limit 2589) and no ATT MTU exchange or ATT code exists, the program does it **[F]**. `rpibtatt(8)` of this repository is such a program (section 7).
- `bind` takes PSM and address only ("not support LE binding", 2105); `listen` needs a non-zero PSM (2498-2502): **no LE server side, no accept of an incoming ATT channel** **[F]**. `getpeername` reports CID 4 or 6 and the address type (2523-2548).
- Security: `SO_L2CAP_ENCRYPTED` (`ng_btsocket.h:253`, `ng_btsocket_l2cap.c:2366-2372`) makes `connect` wait for an Encryption Change event after the channel opens, and fail with `EPERM` if it reports off (465-473, 693-730). **Nothing starts encryption**: no SMP, no key storage, no LTK; `hccontrol` has no `le_start_encryption`, `le_connection_update` or LTK reply (`le.c:1238-1363`). Start Encryption and LTK Request Reply exist only as opcodes (`ng_hci.h:1770-1788`); a program could send them through a privileged raw HCI socket with a key it holds, and the LTK Request event (peripheral side) is dropped (section 1) **[F]**.
- Raw HCI socket: unprivileged sockets may send only LE set scan parameters and enable, read local features, read buffer size and white-list size (`ngbt/socket/ng_btsocket_hci_raw.c:878-883`); everything else, ACL data and the whole LE set needs `PRIV_NETBLUETOOTH_RAW` (933-935). The default event filter passes only Command Complete and Status (943-945); `hccontrol` widens it, LE meta included (`hccontrol.c:137-154`); vendor events are never passed to an unprivileged socket (817) **[F]**.

## 4. Userland

`hccontrol(8)` LE commands (`usr.sbin/bluetooth/hccontrol/le.c:1238-1363`; manual `hccontrol.8:147-166`) **[F]**:

| Command | What it does |
| --- | --- |
| `le_enable [enable\|disable]` | sets the event mask to default plus LE meta, and the LE event mask to 0x1f (347-373); sub-events up to LTK request only |
| `le_read_local_supported_features` | LE feature octets and names |
| `le_read_supported_states` | state mask as hex |
| `le_set_scan_param active\|passive interval window public\|random all\|whitelist` | ms to 0.625 ms units; **window is set to the interval whenever it is 4 or more** (`window = (window < 4) ? 4 : interval`, 75-136) |
| `le_set_scan_enable [enable\|disable]` | enable with duplicate filtering off (138-172) |
| `le_scan [-a] [-v] [-n count]` | sets 100 ms / 50 ms, scans, reads `count` HCI packets of any kind (not reports), prints each report, disables (627-740) |
| `le_set_advertising_param [-m -M ms] [-t type] [-o own] [-p peer type] [-a peer] [-c map] [-f policy]` | defaults 0x800 (1.28 s), ADV_IND, all channels (436-511) |
| `le_set_advertising_data`, `le_set_scan_response` `-n name -f flags -u uuid16,...` | one AD structure per option, 31 bytes (174-229, 231-259, 538-566) |
| `le_set_advertising_enable [enable\|disable]` | start or stop |
| `le_read_advertising_channel_tx_power` | dBm |
| `le_read_buffer_size [-v 1\|2]` | LE ACL length and count; v2 adds ISO |
| `le_read_white_list_size`, `le_clear_white_list`, `le_add_device_to_white_list`, `le_remove_device_from_white_list [-t public\|random] -a addr` | white list |
| `le_connect -a addr [-t public\|random] [-v]` | LE Create Connection with the fixed parameters of section 1; reads up to 3 packets, prints the handle after the connection-complete event (940-1088) |
| `le_read_channel_map handle`, `le_read_remote_features handle` | read; the second prints the features from the sub-event 0x04, which ng_hci frees but the raw hook still gets |
| `le_rand` | 64 random bits |

Also `read_le_host_support`, `write_le_host_support le_host[0|1] simultaneous_le[0|1]` (`host_controller_baseband.c:1493,1516,1950-1956`), `disconnect handle reason` (`link_control.c:864`), `read_neighbor_cache`, `read_connection_list` (`node.c:540,545`). `le_scan` indexes the reports of one event as a fixed-size array (`le.c:742-770`, `ng_hci.h:2138-2140`) although they are variable length, so the second report of an event is misread **[F]**.

A session with base tools only: `le_enable enable`; scan with `le_scan -a -v -n N` or the pair `le_set_scan_param`/`le_set_scan_enable`; advertise with the five commands of the manual's example (`hccontrol.8:198-206`); connect with `le_connect`, which gives a handle; then a program opens CID 4 through `connect(2)` (section 3) and speaks ATT itself; `disconnect` ends it. Node names must read `ubt<N>hci` for libbluetooth (`lib/libbluetooth/hci.c:760-790`, findings.md) **[F]**.

**GATT, HOGP.** No GATT client or server, no ATT parser, no SMP in `usr.sbin/bluetooth`, `usr.bin/bluetooth`, `lib/libbluetooth` (search for `gatt`, `hogp`, `att`: only `bdaddr_type`/`cid` initialisers). `bthidd`, `btpand` and `rfcomm_sppd` set `l2cap_bdaddr_type = BDADDR_BREDR`, `l2cap_cid = 0` (`bthidd/client.c:238-239`, `server.c:97-98`; `btpand/client.c:70-71`, `server.c:108-109`): classic HID and PAN only. `l2control` uses the raw L2CAP socket with BR/EDR only (`ngbt/socket/ng_btsocket_l2cap_raw.c:1220,1262`). `libsdp` was not in the checkout; SDP is a BR/EDR service in any case. No HID-over-GATT anywhere **[F]**.

## 5. What a user of the radio can do with LE on 15.1 using only base

| Capability | Present in 15.1 | Missing |
| --- | --- | --- |
| Scan, passive or active, see address, type, data | `le_scan`, neighbour cache (`ng_hci_evnt.c:379-469`) | event type and RSSI kept properly; second report per event decoded (`le.c:742-770`) |
| Advertise (connectable, scan response, name, UUID16 list) | five `hccontrol` commands (`le.c:436-566`) | any data type but name, flags, UUID16; extended advertising; a host-side server to accept the connection |
| Connect as central, raw ATT PDUs | `le_connect`, `connect(2)` with CID 4 (`ng_btsocket_l2cap.c:2182-2191`) | connection parameters as options (`ng_hci_ulpi.c:618-640` fixed), parameter update handling (`ng_l2cap_evnt.c:360-375`) |
| Accept a connection as peripheral | HCI event creates a connection (`ng_hci_evnt.c:520-561`) | ATT server socket (`listen` needs a PSM, 2498-2502); LE bind |
| Pairing, bonding, key storage (SMP) | none; CID 6 socket opens (`ng_btsocket_l2cap.c:2186`) | SMP, LTK/IRK storage, privacy, LE Secure Connections |
| Encrypt with a known key | `SO_L2CAP_ENCRYPTED` waits for the event; raw HCI opcode 0x19 | a command or call that sends Start Encryption; LTK reply (event dropped, `ng_hci_evnt.c:600-606`) |
| GATT client or server, service discovery | none | library, daemon, tools |
| HOGP (HID over GATT) | none | GATT client, SMP bonding, HID report mapping; `bthidd` is BR/EDR only |
| LE credit-based channels | none | all of it (`ng_l2cap.h:308-319`) |
| LE Data Length, 2M PHY, extended advertising, ISO | opcodes 0x23/0x24/0x60 defined, not processed (`ng_hci_cmds.c:817-868`) | events (sub-event 0x07, 0x0a and later freed), no tool |
| Own LE buffer credits | shared with ACL (`ng_hci_misc.c:289-290`) | LE Read Buffer Size handling (`ng_hci_cmds.c:824`) **[U]** if the chip needs it |

## 6. What LE adds to the transport's contract

- **Sizes.** An LE ACL packet is the same H4 type 0x02 with a 4-byte header; its payload is bounded by the controller's LE buffer length, at least 27 bytes **[S]** Vol 6 Part B 4.5.1; 251 with Data Length Extension **[S]** Vol 6 Part B 4.5.1.1. The node's 4101-byte reassembly buffer ([chip.md](chip.md) section 1) covers all of them. ng_hci takes one whole packet in one mbuf per `drv` message (`ng_hci_main.c:706-781`) **[F]**; nothing in the transport depends on LE sizes. The event packets of the LE meta event are at most 255 bytes of parameters.
- **ISO.** H4 indicator 0x05 is not known to ng_hci: `ng_hci_drv_rcvdata` handles ACL, SCO and event, and for any other first byte logs at the alert level and returns `EINVAL` (`ng_hci_main.c:719-781`; `NG_HCI_ALERT` prints at debug level 1, `ng_hci_var.h:46`, `ng_hci.h:554`; the unit starts at the warn level, `ng_hci_main.c:131`). The raw filter rejects the type too (`ng_btsocket_hci_raw.c:676-724`). Dropping ISO in the transport therefore loses nothing ng_hci could use and avoids one console line per packet **[F]**. ISO data arrives only if the host enabled it (LE Set Host Feature, the CIS and BIG event bits, Read Buffer Size v2); ng_hci does none of these, so the chip should not send any **[U]**: count the node's `skipped` counter during an LE session. The node must still frame them, to stay in step: header 4 bytes, length 14 bits ([chip.md](chip.md) section 1) **[S]** Vol 4 Part E 5.4.5.
- **Vendor events** (code 0xff, the patch-load completion events of [chip.md](chip.md)) are freed by ng_hci (`ng_hci_evnt.c:120`) and withheld from unprivileged raw sockets (`ng_btsocket_hci_raw.c:817`) **[F]**.
- **Errors back from `ng_hci`.** `EINVAL` from `ng_hci_process_event` (unknown event, Command Complete of an unlisted LE opcode, LE Command Complete where Status was expected) is a statement about the packet, not about the link; the packet has been consumed. A transport should count it and carry on **[F]**.
- **Order.** LE meta events, ACL data and Number of Completed Packets all come through the same `drv` hook in controller order; the node needs no LE-specific state **[F]**.

## 7. Test plan for a working radio (untested)

Node name as the start script created it, `ubt<N>hci` (placeholder `ubt0hci`); two Low Energy devices needed: any scannable one, and one that accepts connections. Run as root. Nothing below has run.

```sh
hccontrol -n ubt0hci reset
hccontrol -n ubt0hci read_bd_addr
hccontrol -n ubt0hci read_buffer_size
hccontrol -n ubt0hci le_read_buffer_size
hccontrol -n ubt0hci read_le_host_support
hccontrol -n ubt0hci le_read_local_supported_features
hccontrol -n ubt0hci le_enable enable
hccontrol -n ubt0hci le_scan -a -v -n 10
hccontrol -n ubt0hci read_neighbor_cache
hccontrol -n ubt0hci le_set_advertising_param
hccontrol -n ubt0hci le_set_advertising_data -n rpibt -f 06
hccontrol -n ubt0hci le_set_advertising_enable enable
hccontrol -n ubt0hci le_set_advertising_enable disable
hccontrol -n ubt0hci le_connect -a <addr> -t public -v
hccontrol -n ubt0hci read_connection_list
hccontrol -n ubt0hci disconnect <handle> 0x13
```

| Step | Expected output (by the source; **[U]**) |
| --- | --- |
| `read_buffer_size`, `le_read_buffer_size` | `Max. ACL packet size: N bytes`, `Number of ACL packets: N`; `ACL data packet length: N`, `Number of ACL data packets: N`. LE length 0 means shared buffers (section 1) |
| `read_le_host_support` | `LE Host support: 0x01` or `0x00`; if 0, `write_le_host_support 1 0` |
| `le_read_local_supported_features` | `LE Features:  0x.. ...` then the feature names |
| `le_enable enable` | `LE enabled` |
| `le_scan -a -v -n 10` | `Scan 1`, `Scan result, num_reports: 1`, `BD_ADDR xx:xx:xx:xx:xx:xx`, `Address type: Public Device Address` (or Random), with `-v` hex dump, parsed data and `RSSI: -NN dBm`; ends `Scan complete`. Ten packets of any kind end it, so fewer than ten reports is possible |
| `read_neighbor_cache` | the scanned addresses (entry per address, LE type) |
| advertising pair | each `Status` line absent on success; `LE Advertising enabled` / `disabled`; a second device sees the name `rpibt` |
| `le_connect ... -v` | `Handle: N`, then `Status: ...`, `Role: ...`, `Address Type`, `Address`, `Interval: ..ms` (18.75 ms requested), `Latency`, `Supervision timeout: 32000ms`; failure prints `Create connection failed. Status: ...` or no event within three packets |
| `read_connection_list` | one entry with that handle and link type LE |
| `disconnect` | the handle disappears; `ubt0hci` log shows the discon event |

Then the ATT step, with `rpibtatt(8)`:

```sh
rpibtatt -a <addr> -t public -n
```

It opens `socket(PF_BLUETOOTH, SOCK_SEQPACKET, BLUETOOTH_PROTO_L2CAP)`, `connect`s to the address with `l2cap_psm` 0, `l2cap_cid` 4 (the kernel compares it in host order, `ng_btsocket_l2cap.c:2183`) and `l2cap_bdaddr_type` 1 or 2, writes the ATT Exchange MTU Request `02 17 00` and reads the response `03 xx xx` **[S]** Vol 3 Part F 3.4.2; with `-n` it sends Read By Type `08 01 00 ff ff 00 2a` (handles 0x0001-0xffff, type 0x2a00, the GAP Device Name) and decodes `09 <len> <handle> <value>` **[S]** Vol 3 Part F 3.4.4, Vol 3 Part C 12.1. An Error Response `01 <request> <handle> <code>` **[S]** Vol 3 Part F 3.4.1.1 is decoded and named, and counts as an answer. While it waits it confirms indications (`1e`), answers requests of the peer with Request Not Supported (0x06) and skips notifications and commands. The PDU coding is in `lib/btatt.c`, the socket part in `tools/rpibtatt.c`.

What the source says about this path **[F]**: with no LE link to the address the socket's `L2CA_Connect` makes L2CAP request one (`ng_l2cap_ulpi.c:84-98`, `ng_l2cap_llpi.c:68-116`, marked outgoing at 114), which becomes LE Create Connection with the fixed parameters of section 1; L2CAP gives up after `net.bluetooth.hci.connection_timeout`, 60 s (`ngbt/common/ng_bluetooth.c:49`, `ng_l2cap_misc.c:516`), the socket after `net.bluetooth.l2cap.ertx_timeout`, 300 s (`ng_bluetooth.c:52`, `ng_btsocket_l2cap.c:2788`). The ATT channel opens without signalling (section 2) and the socket is connected at once (`ng_btsocket_l2cap.c:463-473`). Received CID 4 data reaches the socket by connection handle and source address (`ng_l2cap_ulpi.c:1008-1025`, `ng_btsocket_l2cap.c:1470-1477`, 2762-2774). After the socket closes, an outgoing link with no channel left is disconnected after 5 s (`ng_l2cap_misc.c:193-198`, `ng_l2cap_main.c:121`). Whether a link made by `hccontrol le_connect` through the raw hook is usable for the socket is item 5 of section 8 **[U]**.

Expected: `channel:    ATT (CID 4) open`, `mtu:        client 23, server N, in use 23`, `name:       handle 0x...., "..."`, exit 0; with `-q`, `connect=ok`, `mtu=ok`, `attMtu=23`, `name=ok`. Failure points to check: exit `EX_OSERR` (no `ng_btsocket`), `EX_UNAVAILABLE` with `EINVAL` (wrong CID or type), `EHOSTUNREACH` (no route: the HCI node is not connected to `l2cap`), `ETIMEDOUT` (no connection) **[F]**. `tools/le-test.sh -a <addr>` runs this step last when `rpibtatt` is on `PATH` ([testing.md](testing.md) section 4a). `rpibtatt` is host-tested only, against a scripted peer; it has not been built on FreeBSD **[U]**.

## 8. Unverified list

1. LE buffer length of the chip, shared or separate (section 1). 2. PB 0 on LE ACL accepted by a dual-mode chip (section 2). 3. Whether the chip emits any ISO packet or enhanced events with the LE mask 0x1f. 4. The NULL dereference at `ng_hci_evnt.c:972`. 5. Order of `LP_ConnectInd` reply against the HCI state for a raw-initiated connection (`ng_hci_evnt.c:520-561` and `ng_l2cap_llpi.c:207-282`). 6. Every output of section 7. 7. Section numbers marked **[S]**. 8. `rpibtatt` builds against FreeBSD's `<bluetooth.h>` and runs (section 7).
