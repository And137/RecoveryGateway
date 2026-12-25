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

Web UI: **Meshtastic → Multicast relay** (Network → Internet until mr13). API: `GET/POST /api/mesh-relay`
(same authentication as the rest of the API).

| Field | Meaning |
| --- | --- |
| Relay multicast between gateways | On/off. |
| Local interface | `Uplink` (the network the gateway joins as a client, or Ethernet) or `Gateway Wi-Fi (AP)`. Choose the side where the devices are. Only one. |
| Peer gateways | Up to 10 fields (the next one appears as you fill one), one Tailnet IPv4 address of another gateway in each. List every other gateway on every gateway. The tick *Meshtastic app (TCP 4403)* next to a field lets that gateway use the app through the tunnel too (see below); new peers start without it. |
| Other Tailnet devices: Meshtastic app (TCP 4403) | On (default): Tailnet addresses that are not a listed peer may use the app through the tunnel. |
| Groups | `address:port`, up to 4. Default `224.0.0.69:4403, 239.0.0.69:4403`. |
| Tunnel port | UDP port between the gateways, default 4430. The same on all gateways. |
| Bridge groups on the same port | On (default): local datagrams are also copied to the other groups of their port. Off: they go only to the peers. Datagrams from peers always go to every group of their port. |

Counters on the card: *Sent to peers*, *Received from peers*, *Dropped*
(duplicate, unknown peer, unknown group, other source, send errors) and *App
blocked (TCP 4403)* (refused connection attempts, the last source and when).

Example API call:

```sh
curl -X POST http://<gateway>/api/mesh-relay -H 'Content-Type: application/json' -d '{
  "enabled": true, "interface": "uplink",
  "peers": [{"ip": "100.64.0.2", "tcp": true}, {"ip": "100.64.0.7", "tcp": false}],
  "tailnet_tcp": false,
  "groups": "224.0.0.69:4403, 239.0.0.69:4403", "tunnel_port": 4430, "bridge_groups": true}'
```

`peers` holds up to 10 entries (5 before mr14), one per field (`"ip": ""` for an empty one);
`tcp` may be left out (false). The older form, a comma-separated string such
as `"100.64.0.2, 100.64.0.3"`, is still accepted: a peer already listed keeps
its TCP flag, a new one gets the relay only. `bridge_groups` and `tailnet_tcp`
are optional; leaving them out keeps the saved value. A GET returns `peers` as
the list of 5 entries.

### Who may use the Meshtastic app through the tunnel (from 3.1.0-mr13)

The peer list also decides who may open a TCP connection to port 4403, the
Meshtastic app's port, through the tunnel. This covers the TCP proxy of the
Bluetooth bridge (the gateway's own port 4403) and nodes behind the gateway
(for example Wi-Fi nodes on its access point, reached over an advertised
subnet).

- A listed peer with the tick: allowed. The peer counts with its Tailnet
  address and with the subnets it advertises, so the devices on its side get
  through as well (the most specific subnet decides).
- A listed peer without the tick: refused. It keeps the multicast relay, so
  its nodes still hear and reach this side's nodes over the mesh.
- Any other Tailnet address (for example a phone with the Tailscale app):
  the *Other Tailnet devices* switch, on by default.
- The local network (uplink and the gateway's Wi-Fi) is never filtered.

The flags apply with the relay off too. The Tailnet policy (ACLs) is checked
first; this filter can only narrow it. Settings saved by mr12 or older keep
working as before: their peers get the tick and the switch is on. A refused
connection shows in the *App blocked* counter. UDP, including the relay
itself, is not affected. Going back to mr12 or older: those builds cannot read
the new settings, so the relay starts off with default settings until it is
set up again.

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

## Meshtastic nRF52 node over Bluetooth (BLE image, from 3.1.0-mr9)

An nRF52 node (RAK4631, Pro-micro, Xiao nRF52840, RAK Killer) has no Wi-Fi,
so it cannot use Meshtastic's UDP multicast. The separate **BLE image** of
this fork connects to one such node over Bluetooth and does the UDP part for
it: the node's mesh frames go to the groups of port 4403 on the gateway's
local interface and, through the relay, to the peer gateways; frames heard
there go back to the node. The frames stay encrypted; the gateway needs no
channel keys.

Needed:

- On the node: a FW+137 firmware **`_bleudp` variant** (from build 1378;
  version suffix `BnF`, `BRak`, `BXn` or `BRK2`). The standard FW+137 builds
  do not offer the bridge.
- On the node: **UDP enabled** in the network config. The bridge follows the
  same switch that turns on UDP on an ESP32 node, and it is off by default.
  In the Mesh+ 137 app: Settings → Bluetooth → *UDP over Bluetooth gateway*;
  with the Meshtastic CLI: `meshtastic --set network.enabled_protocols 1`.
  Saving restarts the node.
- In the node's Bluetooth settings: pairing mode **Fixed PIN** (or No PIN).
  A random PIN shown on a screen cannot be typed by the gateway. With No PIN,
  tick *The node uses no PIN* on the gateway card.
- On the gateway: the BLE image (`firmware-ble.bin`, `factory-8MB-ble.bin`).
- The node within Bluetooth range of the gateway (a few metres, more with a
  clear line of sight).

Settings: the Meshtastic page.

1. **Multicast relay:** on, with the group(s) of port 4403 (default
   `224.0.0.69:4403, 239.0.0.69:4403`). In the BLE image the peer list may
   stay empty: then the node is bridged to the local network only.
2. **Meshtastic node over Bluetooth:** on; the node's address
   (`AA:BB:CC:DD:EE:FF`, or empty for the first node offering the bridge) and
   its fixed PIN. Saving a new address or PIN removes the old pairing.

The card shows the node, frames in both directions and the last problem
(for example a wrong PIN or a node without the bridge variant).

Phone next to the gateway: from FW+137 build 1379 the node keeps a second
Bluetooth link free while the bridge runs, so a phone can connect to it at
the same time as the gateway (one phone at a time). With build 1378 the
gateway takes the node's only link, and a phone cannot connect while the
gateway is connected. Bluetooth and Wi-Fi share the ESP32-S3 radio; the gateway scans with
a low duty cycle and only until it finds the node.

### Meshtastic app through the gateway (TCP proxy, from 3.1.0-mr10)

With FW+137 build 13710 or later on the node, the gateway can also pass the
Meshtastic app's network connection to the node over the same Bluetooth
link. Tick *Meshtastic app through the gateway (TCP port 4403)* on the card;
it is off by default. In the app, add a network node with the gateway's IP
address (on its access point or its uplink network), as for a Wi-Fi node.

- **A phone has priority.** The gateway may use the node's phone connection
  only while no phone is connected to the node over Bluetooth. When a phone
  connects, it takes over at once: the app on TCP is disconnected, and the
  gateway refuses new TCP connections until the phone leaves (the card shows
  it). The UDP bridge keeps running in every case.
- **One app at a time.** A second app is refused while the first one talks;
  it gets the connection after 15 s of silence.
- **No password on port 4403**, as on a Meshtastic node with Wi-Fi. Anyone who
  reaches the gateway's port can use the node like its owner. Turn the proxy
  on only on networks you trust. From mr13 the peer flags of the multicast
  relay card decide who may connect through the tunnel (see above).
- During a session the Bluetooth link runs with a short connection interval
  (7.5–15 ms instead of 30–50 ms), so the app loads the configuration and
  about 120 nodes in 10–15 s. The interval goes back when the app leaves.
- Builds 1378 and 1379 keep the gateway out of the phone connection; the card
  then shows the proxy as unavailable.

Updates: the BLE image's online update downloads `firmware-ble.bin`, so it
stays a BLE image. Installing `firmware.bin` by hand switches to the standard
image (the bridge settings stay in NVS).

### Node firmware update over Bluetooth (from 3.1.0-mr12)

The gateway can update the bridged node to the latest FW+137 bridge build
without a phone or USB. Below the card's counters, pick the board the node
really is (Xiao nRF52840 Kit, RAK4631, Pro-micro DIY or RAK Killer v2) and
press *Update node firmware*.

- The gateway downloads the latest
  [firmware-plus137](https://github.com/And137/firmware-plus137/releases)
  release for that board (`_bleudp` build, `-ota.zip`), checks it against the
  release's `SHA256SUMS.txt` and sends it to the node over Bluetooth (Nordic
  DFU). Where the bootloader reports the board model, the gateway checks it
  too and stops on a mismatch.
- It needs internet on the gateway and the node's fixed PIN. It takes 2–5
  minutes; the bridge and the app port are off meanwhile. The node keeps its
  settings.
- Console: `node_update <board>` (`seeed_xiao_nrf52840_kit`, `rak4631`,
  `nrf52_promicro_diy_tcxo`, `rak_killer_v2`).
- The Meshtastic app cannot update a node it reaches through the gateway
  over TCP (nRF52 boards take updates over Bluetooth or USB only); the Mesh+
  137 app points to this card.

Other changes in mr12:

- **Disconnect** button on the card while a node is connected. With an empty
  address the gateway then skips that node and looks for another one, until
  the next save or restart.
- The client list shows the IP address of a Meshtastic ESP32 node on the
  gateway's access point even when it never asked the gateway for one:
  the gateway probes the senders of relayed frames over ARP.
- The web UI is called **Mesh Gateway 137** and uses blue accents; the setup
  network of a new gateway is `MeshGateway137-Setup-XXXX`. The Bluetooth name
  stays "Mesh gateway", which the node firmware recognises.

### Standard or BLE image

Use the BLE image only for an nRF52 node. Gateways with Wi-Fi nodes only
(ESP32 nodes join the gateway's network directly) are better off with the
standard image. Measured on an ESP32-S3 N16R8, 7 minutes after boot with
Tailscale up; throughput is a 187 KB page of the web UI fetched over the
gateway's access point:

| | Standard | BLE, bridge off | BLE, bridge on |
|---|---|---|---|
| Free internal RAM | 108 KB | 100 KB | 76 KB |
| Lowest since boot | 72 KB | 64 KB | 40 KB |
| Wi-Fi throughput | 1.7 MB/s | 1.6 MB/s | 0.85 MB/s |
| Image size (of the 3.5 MB slot) | 73 % | 80 % | 80 % |

With the bridge off the BLE image starts no Bluetooth at all; it only keeps
the controller code in internal RAM. With the bridge on, Bluetooth takes part
of the radio time and the Wi-Fi runs with fewer receive buffers: plenty for
Meshtastic, noticeable for heavy traffic of clients behind the gateway.

The node sees the gateway as the Bluetooth device "Mesh gateway".

## Limits

- IPv4 only; up to 10 peers (a full mesh of 11 gateways) and 4 groups; datagrams up to 1400 bytes.
- The gateway keeps WireGuard sessions with at most 20 Tailnet devices at once (microlink); the other
  gateways count toward that, next to phones and computers that use it.
- Wi-Fi multicast is sent at a low rate without acknowledgements; with weak
  signal some datagrams are lost on either side, tunnel or not.
- The original sender's IP address is not kept.
- Several groups on one port: the gateway cannot tell which group a local
  datagram was sent to. With bridging on it is sent to all of them; nodes drop
  the repeat by packet id.

## Source

- `main/mesh_relay.c`, `main/mesh_relay.h`: the relay, its settings and the
  HTTP API.
- `main/ble_bridge.c`, `main/ble_bridge.h`: the Bluetooth bridge for an nRF52
  node (BLE image, env `esp32-s3-ble`, `tools/ble_sdkconfig.py`).
- `main/index.html`: the web cards.
- `tools/test_mesh_relay.py`: host test of the parser, validation, frame
  format, duplicate window and the TCP 4403 decision. Run it with `python tools/test_mesh_relay.py`
  (needs gcc).

Build: `platformio run -e esp32-s3`, as for upstream. Version: `PROJECT_VER` in
`CMakeLists.txt`. Update source: `main/ota_validation.h` (`OTA_REPO_FORK`).

---

## Po polsku (w skrócie)

Dodatek łączy przez Tailnet grupy multicast UDP między bramkami. Dzięki temu
węzły Meshtastic po Wi-Fi po obu stronach tunelu słyszą się nawzajem.

**Konfiguracja:** strona Meshtastic → Multicast relay (do mr13: Network → Internet).

- **Interfejs:** strona, po której są węzły. Uplink dla bramki podłączonej
  do domowego Wi-Fi, AP dla bramki z własną siecią.
- **Bramki:** adresy tailnet (100.x) pozostałych bramek, do 10 pól, po jednym
  adresie. Zaznaczenie *Meshtastic app (TCP 4403)* przy polu pozwala tej
  bramce i urządzeniom z ogłaszanych przez nią podsieci łączyć się aplikacją
  przez tunel z węzłami tej bramki (proxy Bluetooth i węzły Wi-Fi za bramką).
  Bez zaznaczenia zostaje tylko przekaźnik UDP. Przełącznik *Other Tailnet
  devices* (domyślnie włączony) dotyczy pozostałych adresów tailnet. Sieć
  lokalna (uplink i Wi-Fi bramki) ma dostęp zawsze. Od `3.1.0-mr13`;
  ustawienia ze starszej wersji zachowują dotychczasowy dostęp.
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
- **Węzeł nRF52 przez Bluetooth (od `3.1.0-mr9`):** osobny obraz BLE
  (`firmware-ble.bin`) łączy się z jednym węzłem nRF52 z wariantem FW+137
  `_bleudp` (od 1378) i robi za niego UDP. W węźle włącz UDP (w aplikacji
  Mesh+ 137: Ustawienia → Bluetooth → *UDP przez bramkę Bluetooth*) i ustaw
  Bluetooth na stały PIN. W bramce włącz przekaźnik z grupą portu 4403
  (bramki mogą zostać puste) i kartę *Meshtastic node over Bluetooth* z
  adresem węzła i PIN-em. Od FW+137 1379 telefon może się łączyć z węzłem
  razem z bramką (jeden telefon naraz); w 1378 bramka zajmuje jedyne łącze.
- **Aplikacja przez bramkę (od `3.1.0-mr10`, węzeł FW+137 13710+):** na
  karcie zaznacz *Meshtastic app through the gateway (TCP port 4403)* i w
  aplikacji dodaj węzeł sieciowy z adresem IP bramki. Telefon połączony z
  węzłem przez Bluetooth ma pierwszeństwo i rozłącza aplikację na TCP; most
  UDP działa dalej. Port 4403 nie ma hasła, więc włączaj to tylko w zaufanej
  sieci.
- **Aktualizacja węzła przez Bluetooth (od `3.1.0-mr12`):** na karcie
  wybierz płytkę węzła i naciśnij *Update node firmware*. Bramka pobiera
  najnowsze wydanie FW+137 (`_bleudp`) dla tej płytki, sprawdza SHA-256 i
  wysyła je do węzła przez Bluetooth (2–5 minut, potrzebny internet i stały
  PIN). Węzeł zachowuje ustawienia. Przycisk *Disconnect* rozłącza węzeł
  (przy pustym adresie bramka pomija go do zapisu lub restartu). Lista
  klientów pokazuje IP węzła ESP32 na punkcie dostępowym bramki. Panel
  nazywa się teraz Mesh Gateway 137.
- **Który obraz:** standardowy dla bramek z samymi węzłami Wi-Fi (ESP32), BLE
  tylko dla węzła nRF52. Włączony most zabiera około 30 KB pamięci
  wewnętrznej i połowę przepustowości Wi-Fi (tabela wyżej).
- **Aktualizacje:** od `3.1.0-mr2` System → Firmware sprawdza wydania tego
  forka, więc proponuje tylko wersje z przekaźnikiem. Automatyczne
  aktualizacje są domyślnie wyłączone. Wersję `mr1` trzeba raz zaktualizować
  ręcznie.
