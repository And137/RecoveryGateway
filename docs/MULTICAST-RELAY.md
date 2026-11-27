# Multicast relay between gateways (Meshtastic over the Tailnet)

> **Modified version.** The multicast relay is an addition by And137 (2026-11-27)
> to RecoveryGateway, Mattboxx Edition 3.1.0. It is not part of the upstream
> project at <https://github.com/Mattboxx/RecoveryGateway>; please report
> problems with it to this fork, not upstream. Licence unchanged: GPL-3.0-only
> (see [LICENSE](../LICENSE) and [LICENSE-EXCEPTION.md](../LICENSE-EXCEPTION.md)).

The relay carries UDP multicast groups between two or more gateways through the
Tailnet. Its main use is Meshtastic's UDP mesh: Meshtastic nodes on Wi-Fi on
both sides of the tunnel hear each other as if they shared one LAN.

## Why it is needed

Meshtastic nodes with *UDP broadcast* enabled send every mesh packet to a
multicast group on port 4403. Routing between the two sides of a gateway pair
already works for unicast, but multicast stops at the edge of each subnet:

- lwIP in the gateway does not route multicast (no IGMP proxy, no PIM);
- WireGuard and Tailscale carry IP only, not Ethernet broadcast domains.

A full layer-2 bridge (for example VXLAN) is not possible either: a gateway
that joins a network as a Wi-Fi client (STA) can only send frames with its own
MAC address. The relay moves just the multicast groups, which is all
Meshtastic needs.

## How it works

1. On one chosen local interface (the uplink or the gateway's AP) the gateway
   joins the configured groups.
2. Every datagram heard there is wrapped in a 10-byte header and sent by
   **unicast** to each peer gateway on the tunnel port (UDP 4430 by default),
   normally to the peer's Tailnet IPv4 address.
3. The peer sends the datagram to the same groups on its own local interface.

Groups that share a port form one family. A datagram heard on any of them goes
to every group of that port on the far side. With **Bridge groups on the same
port** on, it is also copied to the other groups of its port on the near side.

Safety and loop prevention:

- one local interface only;
- the gateway ignores its own transmissions;
- what came from a peer is never sent back to the peers;
- a 5-second window drops repeats of the same datagram;
- datagrams from the tunnel are accepted only from a configured peer address
  and only for a configured port;
- 224.0.0.0/24 (IGMP, mDNS, LLMNR, …) is refused, except 224.0.0.69.

The LAN sees the gateway as the sender of relayed datagrams; Meshtastic does
not care, because the sender is identified inside the packet.

The relay is **off by default**. While off there is no task and no socket.

## Meshtastic: two multicast groups

Meshtastic firmware does not agree on one group:

| Firmware | UDP group |
| --- | --- |
| Stock Meshtastic and FW+ before Hydra build 38 (for example 2.7.13) | `224.0.0.69:4403` |
| FW+ Hydra build 38 and later (2.8.3-hdev) | `239.0.0.69:4403` |

Nodes on different groups do not hear each other over UDP, even on the same
LAN. List **both** groups on every gateway and keep bridging on; the relay
then also connects older and current nodes on the same network.

## Settings

Web UI: **Network → Internet → Multicast relay**. API: `GET/POST /api/mesh-relay`
(same authentication as the rest of the API).

| Field | Meaning |
| --- | --- |
| Relay multicast between gateways | On/off. |
| Local interface | `Uplink` (the network the gateway joins as a client, or Ethernet) or `Gateway Wi-Fi (AP)`. Choose the side where the devices are. Only one. |
| Peer gateways | Tailnet IPv4 addresses of the other gateways, up to 4, comma-separated. List every other gateway on every gateway. |
| Groups | `address:port`, up to 4. Default `224.0.0.69:4403, 239.0.0.69:4403`. |
| Tunnel port | UDP port between the gateways, default 4430. The same on all gateways. |
| Bridge groups on the same port | On (default): local datagrams are also copied to the other groups of their port. Off: they go only to the peers. Datagrams from peers always go to every group of their port. |

Counters on the card: *Sent to peers*, *Received from peers*, and *Dropped*
(duplicate, unknown peer, unknown group, other source, send errors).

Example API call:

```sh
curl -X POST http://<gateway>/api/mesh-relay -H 'Content-Type: application/json' -d '{
  "enabled": true, "interface": "uplink", "peers": "100.64.0.2",
  "groups": "224.0.0.69:4403, 239.0.0.69:4403", "tunnel_port": 4430, "bridge_groups": true}'
```

`bridge_groups` is optional in a POST; leaving it out keeps the saved value.

## Example: the setup this was built for

Step-by-step web UI walkthrough of this setup: [MESHTASTIC-TWO-GATEWAYS.md](MESHTASTIC-TWO-GATEWAYS.md).

Two gateways in one tailnet; example addresses, replace with your own.

```
 home LAN 192.168.1.0/24 (Wi-Fi router)              gateway A's own Wi-Fi 192.168.5.0/24
 ┌───────────────────────────────┐                   ┌──────────────────────────────┐
 │ Meshtastic nodes on the roof  │                   │ Meshtastic node(s) (FW+)     │
 │ (older FW+, group 224.0.0.69) │                   │ (group 239.0.0.69)           │
 │ Gateway B  (uplink)           │ ◄── Tailnet ────► │ Gateway A  (AP 192.168.5.1)  │
 │ 192.168.1.109, 100.64.0.2     │   UDP 4430        │ 100.64.0.3                   │
 └───────────────────────────────┘                   └──────────────────────────────┘
```

**Gateway B: joins the home Wi-Fi; the nodes are on the same network**

- Tailscale: advertise `192.168.1.0/24`, accept routes on. Source-NAT is not
  needed for the relay.
- Multicast relay: on; interface **Uplink**; peers `100.64.0.3` (gateway A);
  groups `224.0.0.69:4403, 239.0.0.69:4403`; tunnel port 4430; bridging on.

**Gateway A: its own AP; the nodes join the gateway's Wi-Fi**

- AP subnet `192.168.5.0/24`, *Advertise the AP subnet* on (approve the route
  in the Tailscale admin console). Do not advertise the home LAN from A too:
  two routers for the same prefix leave only one primary.
- Multicast relay: on; interface **Gateway Wi-Fi (AP)**; peers `100.64.0.2`
  (gateway B); same groups, port and bridging as B.

**Meshtastic nodes, on both sides**

- Network: Wi-Fi on, connected to the network on their side (home Wi-Fi or
  the gateway's AP); **UDP broadcast** enabled.
- Same channel name and key (PSK) as the nodes on the other side, otherwise
  they hear the packets but cannot read them.
- LoRa settings stay as they are. Notes:
  - Over UDP a node sends only the packets it transmits or rebroadcasts, not
    everything it receives over LoRa.
  - Packets that arrive over UDP show SNR 0 dB.

**Tailscale policy**: if your ACLs restrict traffic, allow UDP 4430 between
the gateways.

**Reaching devices on the other side (TCP, for example the Meshtastic app):**

- Both gateways: *Accept routes* on.
- Each gateway advertises only its own side's subnet.
- The home router has static routes to the AP subnets through gateway B.
- Leave *Source-NAT advertised routes* **off** on gateway B. SNAT rewrites the
  source of the replies to connections opened from the home LAN, so clients
  drop them.
- For tailnet clients (100.x) that reach the home LAN, add a router route
  `100.64.0.0/10 → gateway B` instead.
- From mr4, TCP to an accepted subnet route keeps its original source. Before
  mr4, a node behind a gateway's AP answered from the gateway's tailnet IP
  and the connection failed, while ping still worked.

### Testing it

- **UDP only, no LoRa.** Put the test nodes on different LoRa frequency slots
  (or presets) so they cannot hear each other over the air. The only shared
  path is then UDP through the gateways.
- **Check the counters.** On both cards *Sent to peers* and *Received from
  peers* grow with every message or traceroute.
- **Counters stay at 0.** No node on that side is sending on the listed
  groups. Check UDP broadcast on the nodes and the 224/239 group of their
  firmware.
- **"unknown peer" grows.** A peer address does not match the address the
  datagrams come from: use Tailnet addresses on both sides.

## Flashing

Release files: `firmware.bin` (application), `bootloader.bin`,
`partitions.bin`, `ota_data_initial.bin`, `factory-8MB.bin` (single image,
clean install only) and `SHA256SUMS.txt`. Target: ESP32-S3 with 8 MB of flash
or more and PSRAM (N8R8, N16R8), the same hardware as upstream 3.x.

Verify the files first: `sha256sum -c SHA256SUMS.txt` (Linux, macOS) or
`Get-FileHash firmware.bin` in PowerShell, and compare with the file.

Pick one way to install:

**1. Update a running 3.x gateway from its web UI (keeps settings)**

System → Firmware → *Manual upload (firmware.bin)*, choose `firmware.bin`.
The gateway verifies the image and restarts.

**2. USB, keeping settings** ([esptool](https://github.com/espressif/esptool); PlatformIO ships it too)

```sh
esptool --chip esp32s3 -p <PORT> --baud 460800 write-flash \
  0x0 bootloader.bin 0x8000 partitions.bin 0x19000 ota_data_initial.bin 0x20000 firmware.bin
```

`ota_data_initial.bin` makes the gateway start from this image even if it was
running from the second OTA slot. NVS (Wi-Fi, Tailscale identity, passwords)
is not touched. Older esptool versions spell the commands `write_flash` and `erase_flash`.

**3. USB, clean install (erases all settings)**

For a new board, or to start over:

```sh
esptool --chip esp32s3 -p <PORT> erase-flash
esptool --chip esp32s3 -p <PORT> --baud 460800 write-flash 0x0 factory-8MB.bin
```

After a clean install the board starts the first-boot setup access point,
`RecoveryGateway-Setup-XXXX` at <http://192.168.4.1/>. The setup code is
printed on the USB console. Each gateway needs its own Tailscale login; never
copy one gateway's identity to another.

If the port does not appear, hold BOOT while plugging in the USB cable.

**Updates.** From `3.1.0-mr2` the firmware reports a fork version
(`<upstream>-mr<N>`, for example `3.1.0-mr2`) and its online update check
(System → Firmware) looks at this fork's releases first, so *Check* and
*Install* offer only builds with the relay. The upstream releases are asked
only if this fork's repository does not exist (HTTP 404). Automatic checks
and installs stay off unless you turn them on.

`3.1.0-mr1` still reports `3.1.0` and checks the upstream releases: install
`mr2` once by hand (web upload or USB); from then on updates come from the
fork. An upstream image installed by hand replaces this build and removes the
relay; its saved settings stay in NVS and come back with a fork build.

Fork release tags must be `v<upstream>-mr<N>` (optionally `-beta.N` and so on
as a GitHub pre-release) with a `firmware.bin` asset. `-mr<N>` sorts above the
same upstream version and below the next one.

## Experimental: ESP32-S3 with 4 MB flash and 2 MB PSRAM (`-r2` files)

**Untested on hardware.** This build is for ESP32-S3FH4R2 boards, such as the
"SuperMini" (HW-747), which have **4 MB of flash and 2 MB of quad-SPI PSRAM**
in the chip. The standard image needs 8 MB of flash and 8 MB of octal PSRAM,
and restarts in a loop on these boards.

First check the board: `esptool --chip esp32s3 -p <PORT> flash-id`. It must
show `Embedded PSRAM 2MB` and a detected flash size of 4 MB or more.

Differences from the standard build (`env:esp32-s3-r2`,
`tools/r2_sdkconfig.py`, Kconfig `TSR_LEAN_4MB`):

- PSRAM in quad mode. Code and read-only data run from flash.
- 4 MB partition layout: two 1920 KiB OTA slots, so online updates still
  work, and NVS at the usual offset.
  - There is no `storage` partition, so no on-flash history or backups.
  - The image uses about 97 % of a slot.
- Built for size instead of speed:
  - `-Os` optimisation;
  - silent assertions;
  - INFO log messages compiled out (warnings and errors stay);
  - the common CA bundle instead of the full one;
  - an English-only web UI.
  - Expect lower throughput than the standard build. That is plenty for
    Meshtastic.
- Left out: W5500 SPI Ethernet, PPP for cellular modems, the SNMP agent and
  dynamic DNS.
- Kept: Wi-Fi uplink, AP, Tailscale, routing, the web UI and the multicast
  relay.
- The online updater installs only the release asset `firmware-r2.bin`,
  never the standard image.

Files: `firmware-r2.bin`, `bootloader-r2.bin`, `partitions-r2.bin`,
`factory-4MB-r2.bin`, plus the shared `ota_data_initial.bin`.

```sh
# new board, erases everything
esptool --chip esp32s3 -p <PORT> erase-flash
esptool --chip esp32s3 -p <PORT> --baud 460800 write-flash 0x0 factory-4MB-r2.bin
# update keeping settings
esptool --chip esp32s3 -p <PORT> --baud 460800 write-flash \
  0x0 bootloader-r2.bin 0x8000 partitions-r2.bin 0x19000 ota_data_initial.bin 0x20000 firmware-r2.bin
```

Never upload the standard `firmware.bin` to such a board through System →
Firmware → Manual upload. It does not fit the 1920 KiB slot and needs the
other PSRAM mode.

Keep the gateway lean. Leave off in the web UI everything the relay does not
need (all off by default):

- the cellular and USB Ethernet uplinks, which also take over the board's
  only USB port;
- MQTT/Home Assistant, ntfy, Telegram and e-mail notifications;
- the exit node and 4via6.

Results are welcome: whether it boots, and the free heap and PSRAM shown in
the web UI after a day of relaying.

## Limits

- IPv4 only; up to 4 peers and 4 groups; datagrams up to 1400 bytes.
- Wi-Fi multicast is sent at a low rate without acknowledgements; with weak
  signal some datagrams are lost on either side, tunnel or not.
- The original sender's IP address is not kept.
- Several groups on one port: the gateway cannot tell which group a local
  datagram was sent to. With bridging on it is sent to all of them; nodes drop
  the repeat by packet id.

## Source

- `main/mesh_relay.c`, `main/mesh_relay.h`: the relay, its settings and the
  HTTP API.
- `main/index.html`: the web card.
- `tools/test_mesh_relay.py`: host test of the parser, validation, frame
  format and duplicate window. Run it with `python tools/test_mesh_relay.py`
  (needs gcc).

Build: `platformio run -e esp32-s3`, as for upstream. Version: `PROJECT_VER` in
`CMakeLists.txt`. Update source: `main/ota_validation.h` (`OTA_REPO_FORK`).

---

## Po polsku (w skrócie)

Dodatek łączy przez Tailnet grupy multicast UDP między bramkami. Dzięki temu
węzły Meshtastic po Wi-Fi po obu stronach tunelu słyszą się nawzajem.

**Konfiguracja:** Network → Internet → Multicast relay.

- **Interfejs:** strona, po której są węzły. Uplink dla bramki podłączonej
  do domowego Wi-Fi, AP dla bramki z własną siecią.
- **Bramki:** adresy tailnet (100.x) pozostałych bramek.
- **Grupy:** `224.0.0.69:4403, 239.0.0.69:4403`. Starsze i stockowe
  oprogramowanie używa 224, aktualne FW+ 239.
- **Port tunelu:** 4430, taki sam na wszystkich bramkach.
- **Mostkowanie grup:** włączone. Wtedy stare i nowe węzły słyszą się także
  w tej samej sieci.

W węzłach włącz Wi-Fi i **UDP broadcast**.

**Wgrywanie:**

- **Z zachowaniem ustawień:** w panelu System → Firmware → Manual upload
  wskaż `firmware.bin`, albo użyj esptool z 4 plikami (polecenie wyżej).
- **Nowa płytka:** `erase-flash`, potem `factory-8MB.bin` pod 0x0.
- **Płytki z 4 MB flash i 2 MB PSRAM (np. SuperMini HW-747):** pliki `-r2`
  są odchudzone i eksperymentalne, jeszcze nietestowane. Panel jest tylko po
  angielsku, a wyłączone są W5500, PPP, SNMP i DDNS. Najpierw sprawdź
  `esptool flash-id`. Nie wgrywaj zwykłego `firmware.bin` na taką płytkę.
- **Aktualizacje:** od `3.1.0-mr2` System → Firmware sprawdza wydania tego
  forka, więc proponuje tylko wersje z przekaźnikiem. Automatyczne
  aktualizacje są domyślnie wyłączone. Wersję `mr1` trzeba raz zaktualizować
  ręcznie.
