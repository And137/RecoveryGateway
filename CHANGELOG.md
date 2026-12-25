# Changelog

All notable changes to this project are documented here. The format is
based on [Keep a Changelog](https://keepachangelog.com/en/1.1.0/), and
this project adheres to [Semantic Versioning](https://semver.org/spec/v2.0.0.html).

## [Unreleased]

### Added (And137 fork, not upstream)

- Multicast relay between gateways (2026-11-27, And137): carries UDP multicast
  groups such as Meshtastic's `224.0.0.69:4403` and `239.0.0.69:4403` through
  the Tailnet, bridges groups that share a port, off by default. Meshtastic
  page (Network → Internet until mr13), `/api/mesh-relay`. See
  [docs/MULTICAST-RELAY.md](docs/MULTICAST-RELAY.md).
- "Bridge groups on the same port" switch for the relay (mr2).
- Relay peers in five separate fields, each with a "Meshtastic app (TCP 4403)"
  flag, and an "Other Tailnet devices" switch (default on): who may open TCP
  4403 through the tunnel, to the BLE bridge's proxy and to nodes behind the
  gateway; the local network is never filtered. Settings from mr12 keep their
  access (mr13).
- Meshtastic page in the top bar (M+ icon) with the multicast relay and the
  Meshtastic node over Bluetooth, which leave Network → Internet. Up to ten
  relay peers, a full mesh of eleven gateways; a new field appears as the
  previous one fills. Settings record v4: mr13 and older settings are kept
  with their app access; going back to mr13 or older turns the relay off with
  its defaults. Duplicate window 64 datagrams (mr14).
- *Meshtastic gateway* choice in first-boot setup, first in the list: the
  relay with both Meshtastic groups on the home network or on the gateway
  Wi-Fi, the other gateways by Tailnet address (the relay stays off without
  one, except in the BLE image) and the app over the Tailnet or the local
  network only. With the app over the Tailnet it also shares the home network
  or the gateway Wi-Fi with the Tailnet, shown before saving like the other
  choices. A dashboard goal leads to the Meshtastic page. The encrypted setup
  command may now be 2048 bytes (was 1536) (mr14).
- Online updates come from And137/RecoveryGateway first; version `3.1.0-mr2`,
  where `-mr<N>` sorts above the same upstream version (mr2).
- Experimental ESP32-P4 image for the Waveshare ESP32-P4-Nano (mr6, untested
  on hardware): Wi-Fi and AP through the ESP32-C6 (esp_wifi_remote +
  ESP-Hosted 2.13 over SDIO), the built-in Ethernet port as uplink (EMAC +
  IP101), separate images for chip revisions v3.x and v1.x (assets
  `firmware-p4.bin` / `firmware-p4v1.bin`), portable C instead of the Xtensa
  checksum loop, no microSD log. Built with `tools/build_p4.sh`; see
  [docs/ESP32-P4.md](docs/ESP32-P4.md).
- The online updater checks the image's chip and revision range before
  erasing the inactive slot (mr6).
- ESP32-P4: update the ESP32-C6 co-processor from the web UI (System →
  Firmware → Wi-Fi co-processor; `/api/coproc`, `/api/coproc/ota`) with
  `network_adapter-esp32c6.bin` (ESP-Hosted 2.13.1 slave, built by
  `tools/build_p4.sh c6`, attached to the release) (mr7).
- Experimental `env:esp32-s3-r2` for ESP32-S3 with 2 MB quad PSRAM (mr3, mr5)
  **withdrawn**: the web UI ran, but the board restarted when the tunnel came
  up. Kept on branch `experimental/r2-4mb` until it can be tested on hardware.

### Fixed (And137 fork)

- ESP32-P4 with the factory ESP32-C6 firmware (mr8): the first RPC timeout at
  boot marks the C6 as legacy; requests it lacks (beacon timeout, firmware
  version) are then skipped, and TX power, station AID and power-save
  requests that time out are skipped until restart, so the web UI no longer
  waits 5 s per request (`main/coproc_compat.c`).
- ESP32-P4 first boot (mr7): ESP-Hosted SDIO buffers in PSRAM (boot loop on
  "mempool create failed"); setup SSID, `.local` name and MQTT id from the
  P4's base MAC (it has no Wi-Fi MAC: "Setup-0000"); BOOT button on GPIO35.

- TCP between a peer's subnet route and the AP subnet (for example the
  Meshtastic app at 192.168.1.x connecting to a node at 192.168.4.x through
  two gateways): the AP side's reply was masqueraded to the gateway's tailnet
  IP and dropped by the client. TCP to accepted subnet routes now keeps its
  source, as TCP to tailnet addresses already did (mr4).

- The multicast relay failed to compile in builds without dynamic DNS
  (include inside the DDNS guard) (mr3).

## [3.1.0] - 2026-11-21

### Changed

- Telegram and ntfy share the recovery command set and help. Replies explain
  why a command is rejected and report the final result to the requesting
  channel. Disabling commands also cancels queued commands and replies in
  that channel.

### Fixed

- Keep static Wi-Fi addressing when restoring a backup with encrypted
  credentials. Wi-Fi scans recover after startup failures and timeouts.
- Allow removing the last Wi-Fi uplink with confirmation. Keep an empty
  network list across restart instead of restoring a cached profile.
- Close temporary Service Gateway rules when the clock becomes invalid.
  Save DNS relay settings together with the access point configuration.
- Recover network workers after startup or allocation failures, and retry
  pending forwarding updates. Keep 4via6 flows and uplink-specific DNS
  handling consistent across reconnects.
- Remove the USB modem's temporary DNS override on return to the LAN. Restore
  the latest resolver supplied during a LAN lease renewal, including an
  initially empty slot, and preserve an existing IPv6 resolver.
- Keep the observed billing period when the clock moves backward, so returning
  to the same month preserves mobile usage and a triggered data pause.
- Save first-boot settings and profile rollbacks atomically, and preserve
  full-length Wi-Fi credentials.
- Restore MQTT command readiness after reconnect, and clean up tracked Home
  Assistant discovery entities after broker acknowledgement.
- Keep downloads off the main Web UI task. Stop stalled speed tests and
  report incomplete transfers without presenting them as successful measurements.
- Retry interrupted update checks and recover when an installed update cannot
  restart the device immediately.

## [3.0.30] - 2026-11-19

### Fixed

- **Saving the Ethernet or mobile data (SIM) uplink now shows the Restart
  button**, like the other settings that apply after a restart. Before, only
  a short note said to restart. The monthly data limit still applies at once
  and does not ask for a restart.
- System → About shows the RecoveryGateway repository as the source (the
  link already opened it; the text still showed the old name).

## [3.0.29] - 2026-11-19

### Fixed

- **A USB SIM stick on the same network as the home LAN** (for example a stick
  that always uses 192.168.1.x, like many home routers) no longer cuts the
  gateway off from the home devices. Before, traffic for the home network
  could leave through the stick: device checks, LAN → Tailnet access and
  subnet routing stopped working, and with the stick as the main uplink the
  home router's DNS could not be reached, so names did not resolve and
  Tailscale kept disconnecting and reconnecting. Home addresses now go through
  Wi-Fi or Ethernet; only the stick's own addresses (and its gateway while the
  stick carries the Internet traffic) go to the stick. Diagnostics → Route
  lookup shows the reason.
- **With mobile data as the main uplink, name lookups use it too.** A DNS
  server of the home network (learned from Wi-Fi) is replaced by the stick's
  while the stick carries the Internet traffic, and comes back when Wi-Fi or
  Ethernet does. A DNS server you chose outside the home network (for example
  1.1.1.1) is kept.
- System → About and the update page link the RecoveryGateway repository, and
  the release-notes link is shown again for its releases.

## [3.0.28] - 2026-11-19

### Changed

- **New name: RecoveryGateway** (formerly ESP32 Tailnet Gateway). Same firmware,
  same settings: nothing to reconfigure. The web interface, Home Assistant
  device, notifications, logo, covers, website and release files carry the new
  name. The first-boot Wi-Fi of a new device is now `RecoveryGateway-Setup-XXXX`.
- **New addresses:** the repository is now `Mattboxx/RecoveryGateway` and the
  website moved with it.
  Old website links open the same page at the new address.
- The updater looks for releases in `Mattboxx/RecoveryGateway` first.
  Gateways on 3.0.27 or older still look under the old name, where a redirect
  repository keeps this 3.0.28 release for them: check for updates, install
  3.0.28, and later updates come from the new repository.

### Website

- A "Which board?" button (a chip icon in the header on computers, buttons on
  the home, install and getting-started pages) leads to the tested boards.

## [3.0.27] - 2026-11-18

### Fixed

- **Key expiry times with a time zone offset or a late year** (possible with
  some control servers, for example "+01:00") are read correctly; before, one
  such device made the gateway refuse the whole device list and block the
  tunnel, like the 64-bit ID issue fixed in 3.0.26. Malformed times are still
  refused. The gateway's own key expiry shown on the Tailscale page also
  honours the offset.
- The user ID of the registration is read exactly (shown in the log).

## [3.0.26] - 2026-11-18

### Fixed

- **Tunnel blocked in tailnets with recently added devices.** The log showed
  "Authorization/peer update needs a full refresh; tunnel data blocked
  (stage=policy reason=peer-id ...)". Tailscale device IDs are 64-bit numbers;
  devices added recently have IDs larger than the gateway's JSON reader could
  hold exactly, so the gateway refused the whole device list and blocked the
  tunnel. IDs are now read exactly, also in device updates and removals.

### Added

- **Headscale with a private CA or a self-signed certificate**: a *Login
  server certificate* field on the Tailscale page, trusted only for the login
  server and its relays (the server name is still checked).
- **First connection without working DNS**: the Tailscale control server is
  found through a Tailscale relay at a built-in address, as the official
  client does.
- **ACL rules with "cap:" sources** admit the devices that hold that
  capability.
- **Two relays to other regions at once** for devices without a direct path.
- **LAN → Tailnet: up to 5 allowed devices per rule**, and a guide for sharing
  one service with another network (docs/SERVICE-GATEWAY.md).
- **Configuration profiles for every first-boot goal** (System → General):
  two new ones (*LAN → Tailnet services*, *Home Assistant*), shown in the
  setup's order, the goals chosen at first boot marked "chosen at setup",
  guided steps for everything added since 3.0, and the IoT profile also
  counts traffic per access point device. Profiles never open access, change
  routes or send data by themselves.
- **Date and time in the pre-crash log.**

### Notes of the 3.0.26 betas

3.0.26-beta.2 (3.0.26-beta.1 was an internal candidate, not published):

- **Fixed: tunnel blocked in tailnets with recently added devices**
  ("Authorization/peer update needs a full refresh; tunnel data blocked
  (stage=policy reason=peer-id ...)"). Tailscale device IDs are 64-bit
  numbers, and devices added recently have IDs larger than the gateway's JSON
  reader could hold exactly: the gateway refused the whole device list and
  blocked the tunnel. IDs are now read exactly, also in device updates and
  removals.

- **Headscale with a private CA or a self-signed certificate.** The Tailscale
  page has a *Login server certificate* field: paste the CA (or the server
  certificate) as PEM text. It is trusted only for the login server and its
  relays, from the next restart and only while a login server is set; the
  server name and validity are still checked, and firmware updates, MQTT and
  notifications keep using public certificates only. Saving or removing it
  needs the admin password.
- **First connection without working DNS.** When the Tailscale control
  server's name cannot be resolved and no working address is known yet, the
  gateway asks a Tailscale relay at a built-in address for it over a verified
  TLS connection, as the official client does. The address found is kept in
  memory only and the server is still verified by its certificate and key.
- **ACL rules with "cap:" sources work.** Such a rule now admits the devices
  that hold that capability (from their tailnet addresses), instead of nobody.
- **Two relays to other regions at once.** Devices homed on two different
  relay regions, both without a direct path, are reachable at the same time
  (one extra relay before). Each extra relay opens only when needed and closes
  after a minute without traffic.
- **LAN → Tailnet: up to 5 allowed devices per rule**
  ("192.168.1.20, 192.168.1.30"), and a guide for sharing one service with
  another network through a gateway placed there (docs/SERVICE-GATEWAY.md).
- **The pre-crash log shows date and time** for the lines of the crashed run
  when that run had the clock; the crash header no longer shows the time twice.
- Internal: the optional UDP helpers of the VPN library call the network stack
  from its own thread, and a full network queue can no longer use up the
  zero-copy send slots.

## [3.0.25] - 2026-11-18

### Fixed: Tailscale and Headscale access

- **Single-use auth keys no longer take the gateway offline.** The default key
  of the Tailscale admin console is single-use; the gateway presented it again
  at every reconnect and restart, the control server refused it ("invalid
  key") and the device stayed offline. The key is now used only to log in, as
  the official client does.
- **No 16-peer limit.** A tailnet with more than 16 other devices (stale ones
  count) was refused as a whole and every tunnel was blocked. Maps, policy and
  peer table are sized by the tailnet; 20 tunnels are in use at a time and are
  given to the peers that need them.
- **Other cases where the tailnet could not be used:** a gateway alone in its
  tailnet, ACL rules with "cap:" sources, more than 128 expanded ACL rules,
  peers with more than one advertised subnet, networks that block port 80
  (TLS on 443 is used) or NTP (time from the control server), DNS failures
  (last working control address, DERP map addresses), auth keys pasted with
  spaces, an expired node key that looped, peers homed on another relay region
  without a direct path, peer key renewal, a Headscale server that changed
  its key.
- WireGuard handshakes and keepalives are sent from the network thread (a
  race in the network stack could restart the device); a direct path that
  stopped working is given up after 30 s.
- Large DNS answers no longer reach access-point clients cut (DNS over TCP,
  proper truncation).
- Far fewer flash writes for the peer cache.

### Added

- **Clear Tailscale status**: why the gateway is not connected (key refused or
  needed, waiting for approval, key expired), node key expiry with a warning
  14 days ahead and renewal with a new auth key, Tailnet Lock with the signing
  command, messages from the control server, peers and tunnels in use, and why
  the control server refused a connection.
- **Leave tailnet** button: logs out at the control server (as `tailscale
  logout`), deletes the auth key and identity, turns Tailscale off.
- **Logs with date and time** (live view and microSD files).
- **USB uplinks** (experimental, not yet tested with real devices): USB LTE
  modems and 4G sticks with a SIM, USB Ethernet adapters and phone tethering,
  chosen in first-boot setup or on the Network page; connection and power
  guide in the README and on the website. Off by default.
- Monthly mobile data limit, traffic per access-point device, administration
  limited to the tailnet and the access point (all off by default).

### Changed

- **LAN → Tailnet tab redesigned**: three steps explain a rule; each rule has a
  "Stays open" choice (no time limit, 15 minutes … 7 days) applied with Save,
  so an edited rule no longer silently stops forwarding after a timer was
  used; clearer field names; a plain address means one device.
- Web sessions are bound to the address that logged in; the SNMP community is
  write-only.
- The **Max peers** setting is gone: it no longer limited anything.
- Health & resources moved to Diagnostics → Hardware; Telegram and ntfy
  commands laid out the same way; every string translated.

### Notes of the 3.0.25 betas

3.0.25-beta.25 adds to beta.24:

- **WireGuard handshakes and keepalives are sent from the network thread.**
  The WireGuard manager sent some packets
  (handshakes it started, handshake responses, cookies, the keepalive after a
  handshake) on the network stack directly, next to the network thread, a
  race that can restart the device (ARP table). They are now handed to the
  network thread as a copy; the data path is unchanged.
- **A direct path that stopped working is given up after 30 s** even when the
  peer is quiet (the case where the peer keeps talking through the relay was
  already handled since an earlier fix).
- **Leave tailnet** button on the Tailscale page: logs the gateway out of the
  control server as `tailscale logout` does (its node key expires there),
  then deletes the saved auth key and the gateway's tailnet identity, turns
  Tailscale off and restarts. The page says whether the control server
  confirmed it; if it could not be reached, remove the device in the admin
  console. Joining again needs an auth key and makes a new device.
- **Logs show date and time.** The live log on the Tools page shows each line
  as `I 2026-11-18 11:23:45 (12345) tag: ...` in the browser's time zone,
  also for lines written before the clock was set (they get their date as
  soon as it is known). microSD log files start each line with the date and
  time in the gateway's time zone once the clock is set. The pre-crash log
  of the previous start keeps the time since that start.
- The **Max peers** field is gone from the Tailscale page: it limited nothing
  since beta.16 (tailnet size is unlimited, 20 tunnels rotate automatically,
  both shown on the page). Saved values and backups are still accepted.

3.0.25-beta.24 adds to beta.23:

- **LAN → Tailnet tab redesigned.** Three short steps explain what a rule
  does. Each rule shows on one line whether it has a time limit and when it
  closes, with one choice: "Stays open: No time limit, 15 minutes, 1 hour,
  8 hours, 1 day or 7 days" (and optionally delete the rule when the time is
  up). Save applies the choice. Before, the timer lived in a separate
  section with seconds and "Arm / renew timer" buttons, and after a timer
  had been used once, every new or edited rule silently stopped forwarding
  until it was confirmed there. Now a rule that is not forwarding because of
  its time limit says so on the rule itself. Clearer field names ("Tailnet
  service address", "Port on this gateway", "Allowed LAN devices"); one
  device can be entered as a plain address (192.168.1.50). Service watch,
  time limit notices and backup/import are under "More options".
- **Peers homed on another relay region are reachable.** A DERP relay only
  delivers to devices connected to it. The gateway used one relay (its home
  region), so traffic it started toward a peer homed elsewhere with no
  direct path (LAN to tailnet, exit node, wake-on-LAN) was lost until that
  peer reached out first. When the home relay reports a peer missing, the
  gateway now opens one more relay connection to that peer's region, as the
  official client does, and closes it after 60 s idle. Nothing is opened
  otherwise; it can be compiled out (CONFIG_ML_DERP_AUX).
- The relay connection accepts the upgrade only with status 101 (as the
  control connection since beta.23), and a relay ping is answered by the
  writer task instead of the reader.

3.0.25-beta.23 adds to beta.22:

- **Why the control server refused the connection is shown.** The Tailscale
  page and the event history now say what the server answered (client
  version not supported, wrong URL or a proxy that does not pass the
  upgrade, access refused, rate limit, server or proxy error) instead of
  "Noise handshake failed". The answer is accepted only with status 101:
  before, "101" anywhere in an error page passed the check and the failure
  showed up later with a misleading message.

3.0.25-beta.22 adds to beta.21:

- **Headscale and HTTPS login servers reachable when DNS fails.** The last
  working address of the control server is now used on every path: the
  server key request (which comes first after a restart with Headscale and
  still needed DNS) and HTTPS on port 443, where the certificate is still
  checked for the server name.
- **A Headscale server that got a new key is picked up without a restart.**
  The key was fetched once and kept: after a server reinstall every
  connection failed until the gateway restarted. A failed handshake now
  fetches it again.
- **Far fewer flash writes for the peer cache.** Every map update rewrote
  the whole cache (about 7.7 KB) once per peer, around 140 KB per reconnect
  with 18 peers. Now only a peer whose data really changed is written.
  With a full cache the least recently used peer is replaced, also after
  the internal counter wraps (before, recent peers could be replaced).

3.0.25-beta.21 adds to beta.20:

- **Peer key rotation without interruption.** A peer that renews its key
  (seamless renewal sends the new key as a patch) moves to it at once: the
  old key loses access in the same update and the tunnel is replaced. Before,
  the update was refused and the whole map reloaded.
- **A peer without a tunnel slot that reaches out gets one at once** (its
  discovery message), as the official client configures peers when they
  connect; before it waited for the 30 s refill or longer.
- **Control server reachable when DNS fails**: the last address that worked
  is kept (written only when it changes) and used when the name cannot be
  resolved; the encrypted handshake still checks the server.

3.0.25-beta.20 adds to beta.19:

- **An expired node key no longer loops.** When the control server marks
  the node key expired, the gateway registers again (it reconnected every
  minute without registering, since reconnects skip registration), shows
  "node key expired" and renews the key at the next start with an auth key.
- **Ready for a Tailscale control key rotation.** The control server's key
  is built in; if the encrypted handshake fails, the current key is fetched
  over verified HTTPS and used (never over plain HTTP).

3.0.25-beta.19 adds to beta.18:

- **Control server liveness pings are answered** (over the encrypted
  control connection, as the official client does); other ping kinds are
  logged.
- **Messages from the control server** (for example an expiring key or an
  account issue) are shown on the Tailscale page, as plain text.
- **Tailscale's control server typed by hand** as the login server gets the
  same port 80 / TLS 443 fallback as the default.
- The Tailnet access audit (what was fixed in beta.16-19 and what is still
  open: very large maps without compression, IPv6 inside the tailnet, some
  protocol features) is in docs/TAILNET-ACCESS-AUDIT.md; Tailnet IPv6 limits
  are documented in docs/CONFIGURATION.md.

3.0.25-beta.18 adds to beta.17 fixes for cases where the Tailnet could not
be used at all:

- **A gateway alone in its tailnet (or the first device) works.** The first
  map of a session omits Peers when the tailnet has no other devices; the
  gateway then never had peer authority, blocked the tunnel when a device
  joined, and looped on every reconnect. The first map of a session is now
  complete as the protocol defines it, even without Peers or PacketFilter.
- **ACL rules with "cap:" sources** (node capabilities and posture) no
  longer refuse the whole policy and block all traffic: such a source
  admits nobody here and the other rules apply.
- **Networks that block port 80** (or proxy it): after two failed attempts
  the gateway reaches Tailscale's control server over TLS on port 443, as the
  official client does, and back.
- **Networks that block NTP**: the clock is set from the control server's
  time until NTP answers. Without a clock, node key expiry kept the policy
  "pending" and blocked the tunnel.
- **DERP relay**: a failed connection tries the next node of the region,
  and the node's address from the DERP map is used when DNS fails.
- **Auth keys pasted with a space or a line break** are saved and used
  without them (they were refused as "invalid key").
- **A registered gateway starts without a saved auth key** (the key is only
  needed to log in; it can be removed after registration), and the
  "waiting for approval" state clears when the approval arrives in the map.
  Control server ping requests are logged (not answered yet).
- Own and peer tailnet addresses are the first IPv4 of the list, not item 0
  (IPv6-first lists); map responses up to 768 KB (about 250-500 peers in an
  official map, was 512 KB); registration that needs a new auth key or a
  console change retries every 5 minutes instead of 30 s.

3.0.25-beta.17 adds to beta.16 (beta.16 was a local candidate):

- **Every advertised subnet is reachable.** A peer could carry only its own
  address and ONE more route in the WireGuard layer: a second subnet, or a
  subnet next to an exit route, failed to attach (logged only) and was
  unreachable. Up to 32 per peer now (extra entries in PSRAM, used only by
  peers that have them). Routes kept per peer for routing rose from 8 to 16,
  and accepted routes in total from 32 to 64; anything beyond is reported in
  the log instead of being dropped silently.
- **No limit on ACL rules.** Expanded rules (sources x destinations) were
  capped at 128 and a larger policy was refused whole, blocking the tunnel;
  the rule table is now sized by the policy. Named filter groups: 32.
- **Node key expiry.** The Tailscale page shows when this gateway's node key
  expires and warns 14 days ahead (also in the event log, once a day).
  When the key expires, entering a valid auth key renews it at the next
  start for the same device (old key sent as OldNodeKey), without a factory
  reset.
- **Clear registration state.** The Tailscale and Status pages say why the
  gateway is not connected: auth key refused or needed, waiting for approval
  in the admin console, node key expired. The old "Auth key invalid" badge
  was shown for working tag-owned devices and is gone.
- **Tailnet Lock** is detected and shown with the `tailscale lock sign`
  command for this gateway (it does not verify node signatures itself).
- **Peers and tunnels** in use are shown on the Tailscale page; 20 tunnel
  slots instead of 16 at about the same internal RAM (WireGuard handshake
  state and the peer job queue moved to PSRAM); faster ownership checks with
  many peers (sorted index); reconnects skip the registration request after
  a successful one in the same start.

3.0.25-beta.16 fixes two Tailnet defects present since the first MicroLink
releases, reported by a user on official Tailscale (3.0.24):

- **Single-use auth keys no longer take the gateway offline.** The default
  auth key in the Tailscale admin console is single-use. The gateway sent
  it again at every control reconnect and restart; the control server
  refuses a used key even for a registered device, so the device appeared
  in the console and then stayed offline with "invalid key". The key is
  now presented only to log in, as the official client does: once the
  device is registered with it, reconnects and restarts register the known
  identity without it. A record of the registered identity (node key and a
  hash of the auth key, never the key) is kept in flash. If the key is
  refused, the device retries once without it (it may already be
  registered); if the device was deleted in the console, it stops with
  "enter a new auth key" instead of retrying forever. A device that needs
  approval or an authorization link is no longer treated as connected.
- **No 16-peer limit.** A tailnet with more than 16 other devices (or a
  device with more than 16 routes) was refused as a whole
  ("Authorization/peer update needs a full refresh ... reason=peer-update")
  and every tunnel was blocked; stale devices count. The map, the policy
  and the peer table are now sized by the tailnet (PSRAM); 300 and 2000
  peer maps are tested. Tunnel slots (in internal RAM) stay limited to 16
  at a time: when they are full, a peer that comes online or needs one
  takes the slot of an offline peer, then of the one quiet longest (2
  minutes at least); a peer in use or the priority peer never loses its
  slot.
- **Clearer reasons and safer identity storage.** A refused map now names
  the check (peer-key, peer-prefixes, duplicate-peer, too-large ...).
  Saving new identity keys checks for errors instead of logging success,
  and public keys are derived from the stored private keys.

3.0.25-beta.15 adds to beta.13 (beta.14 was a local candidate), from the
serial log of board A during the stable/beta comparison (the first two are
present in 3.0.24 too):

- **No microSD probe at boot while the SD recorder is off.** Boards without
  a card logged three SD init errors and spent a moment on every boot. The
  card is now looked for when the recorder is on, the first time its status
  is shown (Diagnostics or the microSD card), or when the recorder is
  enabled (a card inserted later is found then).
- **MQTT waits for a network address** before its first broker attempt, which
  always failed at boot ("Host is unreachable") and logged errors. An
  address on the LAN side (Wi-Fi or Ethernet, for a broker on the local
  network) or on the Internet uplink (also mobile) is enough.
- **Refused web connections are closed silently.** With administration
  limited to the tailnet and the access point, every LAN connection to the
  web page made ESP-IDF log "session creation failed" as an error, so a LAN
  device retrying filled the log. The connection is now closed at once
  without reading a request or logging; System returns the count as
  `admin_refused`.

3.0.25-beta.13 adds the following to beta.8
(beta.9 to beta.12 were local candidates on the way: beta.11 made DNS over TCP
ask the resolver over UDP first, after board A showed that its home router
refuses DNS over TCP and caps UDP answers at 512 bytes; beta.13 passes answers
up to 16 KB over TCP, after microsoft.com answered with more than 4 KB).

### Security

- **Web sessions are bound to the client address that logged in.** The web
  page uses plain HTTP; a session cookie copied off the local network or the
  access point is refused from any other address (the owner's session stays
  valid). A new login is needed when a device changes network.
- **Administration can be limited to the tailnet and the access point**
  (System → Access, off by default). Connections to the gateway's other
  addresses (the LAN one) are closed. While the gateway is not connected to
  the tailnet the local network keeps access, so the owner cannot be locked
  out; the setting can only be turned on from a browser that keeps access.
- **The SNMP community is write-only** like the other secrets: the API no
  longer returns it (an empty field keeps the saved one), and the card warns
  while it is still "public".

### Changed

- **Health & resources moved to Diagnostics → Hardware**, next to memory and
  partitions, with its own Refresh button.
- **Telegram and ntfy commands laid out the same way**: notifications first,
  then a "Remote commands" section with a short explanation, the settings
  side by side and the command reference at the end (it was scattered across
  the grid in Telegram and placed oddly in ntfy). Command options look
  inactive while commands are off; the same words are used for forgetting a
  saved token; the ntfy status line counts alerts and commands instead of
  listing part of the commands.
- Settings search finds the new functions by name and by synonym (data
  limit, traffic, administration access, resources, community, commands),
  also in Italian, German, French, Spanish and Chinese.
- The DNS relay cache is two-way set-associative: two busy names that hash
  to the same place no longer evict each other.

### Added

- **Traffic per access-point device** (Network → Clients, off by default):
  bytes each device sent and received through the gateway. While off the
  packet path only checks a flag and nothing is stored.
- **Event when mobile data starts or stops carrying the Internet traffic**
  (a warning in failover mode, where it means Wi-Fi and Ethernet are down);
  changes shorter than 30 s are not reported.
- **Signal and operator for Huawei HiLink 4G sticks** in USB network mode,
  read once a minute from the stick's own local web API (experimental, not
  validated with a physical stick).

### Fixed

- **DNS answers larger than 1 KB reached access-point clients cut.** The DNS
  relay received at most 1024 bytes, passed longer answers on cut (no
  "truncated" flag) and cached them. It now asks resolvers for at most 1024
  bytes (EDNS size of the forwarded query), turns a longer answer into a valid
  "truncated" reply, never caches truncated answers, and answers DNS over TCP
  on the same addresses (one connection at a time, bounded waits), so clients
  can fetch large answers (long TXT/SPF records, HTTPS records, DNSSEC).
  Present since the relay's first version.
- **USB network sessions could free a send buffer still in use.** A frame
  being sent while the session closed (unplug, error) could write into a
  transfer already freed. The send slot is now claimed before the session
  check and the close waits for every slot (bounded) before freeing.
- **PPP over a USB modem could block the gateway's network core.** Each PPP
  frame waited up to 50 ms for the previous USB transfer. Frames now go into a
  send queue in PSRAM, drained transfer by transfer; a frame that does not fit
  is dropped whole, never waited for.

### Added

- **Monthly mobile data limit** (Network → Cellular uplink). Counts mobile data
  in both directions (PPP and USB network sticks), warns once at a chosen
  percentage and once at the limit (event history and notifications), and can
  stop using mobile data until the next month. The month can start on any day
  from 1 to 28. Off by default: nothing is counted or written while off. The
  counter is saved after at least 1 MB and 10 minutes, or at a warning, so up
  to that much use can be missed after a power cut.
- **Remote console warning.** When the plain-TCP remote console is enabled on
  the local network or the access point, every start records a security
  warning: the password typed there can be read on that network.
- DNS relay diagnostics show queries over TCP and oversized answers.

- **Cellular uplink over USB.** Besides a modem wired to UART pins, the
  Cellular card (and the mobile-network choice of first-boot setup) can use
  the board's native USB port: USB LTE modems with a
  serial AT port (PPP, the same SIM PIN/APN/registration logic as UART) and
  4G sticks with a USB network function (RNDIS, CDC-ECM or CDC-NCM, DHCP from
  the stick). Sticks that start as a CD-ROM are switched to modem mode with
  the usb_modeswitch reference messages. The AT port is found from known
  layouts, standard CDC-ACM or an AT probe; a manual interface choice exists.
- **Ethernet uplink over USB.** Besides the W5500 SPI module, the Ethernet
  card (and the Ethernet choice of first-boot setup) can use a USB Ethernet
  adapter or phone USB tethering (CDC-ECM, CDC-NCM
  or RNDIS), with another USB configuration chosen automatically when the
  first is vendor-only (Realtek RTL8152/RTL8153).
- Both are off by default and cost no task, heap or USB host stack while off,
  and since beta.7 no internal RAM either: the USB driver's transfer code runs
  from flash and USB, cellular and Ethernet state is kept in PSRAM, so 3.0.25
  leaves about 0.6 KB more internal RAM free than 3.0.24;
  the USB port becomes a USB host only when one of them is enabled with its
  USB connection. The USB connection always leaves 40 KB of internal RAM to
  the rest of the gateway; if that is not possible, the card says how much is
  needed and free. When internal RAM is short, a USB device runs with one
  transfer per direction (slower) instead of being refused. Not yet tested
  with real modems, sticks, adapters or phones.
- The Cellular and Ethernet cards show their states and the firmware's
  messages in the chosen language, and a "Waiting" badge between attempts.
- The simple-mode note ("N advanced sections are hidden") and the remaining
  notification titles (ntfy test, save and errors, restart and reload) are
  translated.
- Only while a USB connection is enabled, the Wi-Fi keeps 16 static receive
  buffers instead of 24, giving about 12.8 KB of internal RAM to the USB
  device (Wi-Fi traffic peaks a little slower). Without USB nothing changes.
- When USB is chosen for Ethernet or the mobile network, first-boot setup and
  the Network page show a power warning: the board does not supply 5 V on its
  USB port, how to power the device (powered OTG Y-cable, its own supply, the
  USB-OTG pad for experts only), the 2 A peaks of LTE modems and what the
  fewer Wi-Fi receive buffers mean, with a link to the USB guide. In setup, a
  titled step separates the choice of uplink from the choice of pins or USB.
- USB connection and power guide on the website (*USB modems, sticks and
  Ethernet adapters*) and in the README, with suggested devices for a first
  test.

### Changed

- A modem on UART pins and a W5500 are still saved in the 3.0.24 format, so
  going back to an older firmware keeps them working. Settings that use the
  USB port are saved in a new format that older firmware ignores (that uplink
  stays off there).
- Translations: every Web UI string, including the TCP checks and setup texts
  of 3.0.21-3.0.24, in Italian, German, French, Spanish and Chinese.

## [3.0.24] - 2026-11-15

### Fixed

- **Short Wi-Fi drops about twice a day** ("Wi-Fi station disconnected
  (reason 200)", also with 3.0.24). The router paused its beacons every
  ~12 h 06 min and the gateway gave up after 6 s, then repeated DHCP and the
  Tailnet control connection. It now waits 15 s for beacons (`/api/status`
  `sta.beacon_timeout_s`), so such pauses pass without a drop; a router that
  is really gone is noticed 9 s later.
- With notifications on *Problems*, a Wi-Fi station drop is no longer sent by
  itself: an uplink that stays down is still reported after the grace period
  ("Internet uplink lost"), and *All events* still sends every drop. The drop
  stays in the local event history.
- Validate gateway Wi-Fi names and passwords before saving. A 32-byte network
  name now keeps its final byte.
- Restore encrypted Wi-Fi credentials with the matching access-point mode.
  A rejected settings write stops the backup restore before rebooting.

## [3.0.23] - 2026-11-14

### Added

- **Network → Gateway Wi-Fi** can switch the access point to an open network without a password, as first boot can, and close it again with a new password. Other AP edits never change the security mode.

### Fixed

- On phones and tablets, the idle timer under the lock button stays inside the top bar.

## [3.0.22] - 2026-11-14

### Added

- Choose the name on the home network (`name.local`) during first boot, next to the tested address. The board's own name stays the default.
- The gateway Wi-Fi can be an open network when the user explicitly chooses it at setup, with a warning. It keeps a password by default, and setting a password on the Network page closes it again.

### Changed

- First boot groups the choice of functions by goal, marks which ones need Tailscale and summarizes what each choice turns on now and what to set up after the restart. Wake-on-LAN and device checks are listed first and work without Tailscale.
- The Tailscale step asks one question, connect now or not now; the key fields appear only for "connect now".
- The gateway Wi-Fi has its own box named after its mode: emergency Wi-Fi, or access point for IoT devices when it stays on. Its password is no longer pre-generated.
- Network options and extras are expandable sections with a description and a count of what is on; a choice never opens them or moves the page.

### Fixed

- Unticking a first-boot choice turns off only the options it had turned on.
- Phones no longer scroll an invisible page behind the setup wizard, and each setup step starts at its top.

## [3.0.21] - 2026-11-14

### Added

- Save up to four named IPv4 and TCP port checks without a MAC address. Run them from Devices & Recovery or schedule them, with optional alerts when a previously reachable port stops responding.
- Use `probe NAME` over Telegram or ntfy to run a saved TCP check, and `checks` to list the last results. Both commands work with Tailscale disabled.

## [3.0.20] - 2026-11-14

### Changed

- First boot offers a Wake-on-LAN preset and an explicit path to continue without Tailscale. Other roles remain available.
- Telegram and ntfy settings include a command reference for sending Wake-on-LAN, checking a saved device and verifying recovery.

## [3.0.19] - 2026-11-13

### Fixed

- Confirm an OTA image after local administration starts and the initial boot window ends. Reserve the restart task before a manual upload writes to flash.
- Check due Recovery profiles fairly and preserve a completed probe result at the deadline.
- Retry pending ntfy results and preserve the queue when unrelated settings change.
- Avoid unnecessary mDNS re-probing when the active interface and its IPv4 address stay the same.

### Changed

- Adjust Wi-Fi receive admission under load while reserving capacity for control traffic.

## [3.0.18] - 2026-11-12

### Changed

- Migrate to ESP-IDF 6.1, preserve DHCP DNS in recovery mode, and separate
  the TCP/IP and WiFi tasks across the two cores.
- Apply LAN-to-Tailnet TCP and UDP translation on the selected Ethernet
  uplink, including replies on a LAN shared with WiFi.
- Start Tailscale and follow the available Internet uplink on WiFi, W5500
  and supported cellular modems. Remote updates, notification integrations,
  health and DNS use that uplink. LAN service mappings stay on Ethernet or
  WiFi, and the access point provides local access on cellular-only setups.
- Wake-on-LAN and the local hostname follow the LAN interface. Updated the
  Ethernet and cellular setup descriptions.
- Require a successful WiFi connection test before setup can continue with
  WiFi settings and show the assigned address with a copy button.
- Send one recovery result to enabled notification channels per manual
  operation. Scheduled device checks alert on a new loss of reachability.

### Fixed

- Keep the mobile navigation controls visible when a page is scrolled.
- Cancel pending mDNS work on the old interface during uplink changes to
  prevent a reboot after Wi-Fi connects.
- Restore Wi-Fi traffic counters, local packet filters and STA TTL handling
  when a physical network interface is brought up or recreated.

## [3.0.18-beta.8] - 2026-11-11

- Apply LAN-to-Tailnet TCP and UDP address translation on the selected
  W5500 uplink, including replies when Wi-Fi shares the same subnet.

- Run the TCP/IP thread on core 1, separate from the Wi-Fi task on core 0.
- Place the two FreeRTOS queue operations used for packet hand-offs in IRAM.
- Keep DHCP DNS available to setup and recovery AP clients under ESP-IDF 6.1.
- Show current build information and concise author credits on System → About.
- Preserve the GPLv3 and original upstream notices of the pinned Mattboxx MicroLink fork in firmware packages.

## [3.0.18-beta.3] - 2026-11-11

- Keep the mobile menu and its close button visible when opened from a scrolled page.
- Preserve scroll when dismissing the menu and start newly selected pages at the top.
- Link to the MicroLink fork used by the firmware and show its upstream credits separately.

## [3.0.18-beta.2] - 2026-11-11

- Migrate the firmware to ESP-IDF 6.1, with pinned W5500, ESP-MQTT and cJSON components.
- Update TLS, secure setup and firmware checksum code for the newer cryptography APIs.
- Use the shared ChaCha20-Poly1305 implementation for Noise control traffic with the existing wire format.
- Initialize the Service Gateway's port-map table after the AP netif is ready so LAN-to-Tailnet rules stay available in recovery-only mode.

## [3.0.17] - 2026-11-10

- Update to ESP-IDF 5.5.6 and require DERP certificate verification.
- Preserve configuration on NVS startup failures and report failed factory erases.
- Use the active LAN uplink for the updater, notification polling and local checks.
- Keep Tailnet-only recovery lookups off uplink DNS and reject stale Telegram polls.
- Save integration command modes and channel settings together.

## [3.0.16] - 2026-11-10

### Changed

- Device monitoring settings now appear in Device Registry. Selected devices show when global monitoring is paused.
- Remote recovery commands, temporary-access expiry notifications and resource guard controls are grouped with their respective functions and saved separately.

## [3.0.15] - 2026-11-10

### Fixed

- Enterprise Wi-Fi requires a server certificate trusted by the built-in CA bundle. Enterprise-only installations should verify their RADIUS certificate chain and recovery access before updating.
- DNS answers cached under one resolver or uplink configuration are kept separate.
- MagicDNS keeps known private names local while the gateway connects. Headscale's private suffix is remembered after its first connection.

## [3.0.14] - 2026-11-09

### Added

- Settings search in all six interface languages.
- MagicDNS for the gateway's own name, optional split DNS and extra records.
- Status summary with uplink, tailnet, traffic rate and Client WiFi.

### Fixed

- The mobile page stays in place while the menu or settings search is open.

## [3.0.14-beta.4] — 2026-11-09 (pre-release)

### Fixed
- Phones: with the side menu open, the page underneath kept scrolling and
  jumped (a regression of beta.2). The page is locked while the menu or the
  settings search is open; drags outside the open panel are ignored.
- The chip that counts hidden sections stays on the same line as the
  section bar on every page (it wrapped below it, e.g. System on phones).
- Settings search works in Chinese (the page text was dropped when matching)
  and knows common German, French, Spanish and Chinese synonyms.

### Changed
- Italian, German, French, Spanish and Chinese: every text of the
  interface is translated (65 new strings, among them the settings search,
  MagicDNS, Telegram user id help, update progress and support choices);
  the MagicDNS status line is now built from translatable pieces.

## [3.0.14-beta.3] — 2026-11-09 (pre-release)

### Added
- Settings search: the magnifier in the top bar, Ctrl+K or "/" opens it.
  It finds pages, sections, cards and options as you type, ignoring case and
  accents, with word beginnings, one typo in longer words and common
  synonyms in English and Italian (for example "aggiornamento" finds the
  firmware update). Enter opens the page and section, highlights the setting
  and puts the cursor in its first field; advanced settings are marked and
  shown when chosen. The list is read from the page only when the search
  opens, so page loading is unchanged.

## [3.0.14-beta.2] — 2026-11-09 (pre-release)

### Changed
- The Web UI loads as fast as 3.0.13: no staggered card entrance and no
  travelling light on the summary line; identical requests made at the same
  time are sent once.
- The free internal RAM node uses the same colours as the others.
- Uplink WiFi and access-point card icons corrected.
- The same light motion on every page: a short fade when a page or section
  opens, card hover, and a brief highlight on values that change.

### Fixed
- After swiping the section bar, the page could be dragged sideways past
  its edges; the page no longer scrolls sideways and cannot be pinch-zoomed.

## [3.0.14-beta.1] — 2026-11-09 (pre-release)

### Added
- MagicDNS: the gateway answers its own tailnet name as well as its peers'.
- Tailnet DNS settings (new switch, off by default): extra records and
  split DNS from the Tailscale or Headscale admin console are answered or
  sent to their DNS server; with "Override local DNS" set there, other names
  go to the tailnet's DNS server while the tunnel is up. DNS over HTTPS/TLS
  and IPv6 servers are skipped and counted.
- The gateway's own connections (MQTT, ntfy, email, HTTP) can use a MagicDNS
  name as their server (new switch, off by default). Tailnet names never go
  to the public resolver.
- Status page: the summary is one signal line from the home WiFi to the
  tailnet, with a Client WiFi node while the access point runs, the uplink
  rate next to the state and small trend lines when trends are on.

### Changed
- Status page cards mark their state with a short bar in the corner; values
  that change are briefly highlighted; cards settle in softly. Motion pauses
  in hidden tabs and stops when the system asks for reduced motion.
- Top bar: when sections do not fit, a chip next to them shows how many are
  hidden and scrolls to them; on phones it is a full-size touch target.

## [3.0.13] — 2026-11-08

### Changed

- MQTT/Home Assistant: the state also carries the readable reset cause
  (`reset_cause`, new "Reset cause" sensor) that ntfy, Telegram and email
  report, next to the numeric `reset_reason` code, which is kept.
- Telegram and email word every event as ntfy does (same title and message:
  power-on with the reset cause, restarts, Tailscale problem and recovery) and
  also announce an available update once per version.
- Telegram remote commands use long polling on one reused connection: a
  command runs as soon as it is sent instead of at the next poll, and the
  TLS handshake every poll (about 2 % of a core at 15 s) is gone. The poll
  interval is now the wait after an error or while commands are paused.

## [3.0.12] — 2026-11-08

### Added

- Diagnostics > Connection & security shows how long the last startup took to
  reach Wi-Fi, an IP address, the web interface, the clock, the control
  server and the first tunnel (`boot_timeline` in `/api/system/diag`, with
  every control stage and the first map fetch). RAM only, no flash writes.
- Telegram remote commands with the same options as ntfy (`info`,
  `wol NAME`, `recover NAME`, `check NAME`; only from the configured chat; off
  by default). Commands sent before they were switched on, or more than 10
  minutes old, are ignored.
- Diagnostics > Connection & security shows the X25519 implementation in use,
  the time of the last and longest key-exchange operation (WireGuard and
  control plane) and the measured field-product cycles.

### Performance

- Startup and control-server reconnects about 20 s faster: after the network
  map MicroLink measures the latency of every DERP relay region, and one
  region that does not answer (usual) kept it waiting for its whole 25 s
  budget while the control session, the relay and the tunnels waited. The
  budget is now 5 s, like the Tailscale client's. Measured on the board over
  three boots: control session up after 13.3-14.1 s instead of 33.5-34.5 s,
  first tunnel after 12.8-13.5 s instead of 33.6-35.3 s. The budget now also
  includes the DNS lookups and the probe sends: on the 3.0.12 image the first
  tunnel is up after 10.4-11.3 s and the control session after 11.2-12.1 s.
- X25519 key exchange about 45 % faster: the 256-bit field product runs on the
  ESP32-S3 vector unit (PIE), measured on the board at 386 cycles against 691
  for the scalar assembly and 1,064 for C, and is fused with the field
  reduction (a complete multiplication in 513 cycles); squares use it too and
  the multiplication by the curve constant has its own short path. One
  operation now takes about 7.4-7.6 ms instead of 12.9-14.6 ms. The device
  compares each routine with C before use and keeps the fastest one that
  matches.
- The control plane (connection to the coordination server, DISCO keys for
  every peer, DERP) uses the same fast X25519 instead of a separate C copy;
  it now also masks the received point's top bit as RFC 7748 requires.

### Changed

- Licence: from this release the Mattboxx Edition is distributed under the GNU
  GPL version 3 (`GPL-3.0-only`), with an additional permission to combine it
  with ESP-IDF and Espressif's binary-only libraries and additional terms on
  attribution, marking of modified versions and the Mattboxx name
  (`LICENSE-EXCEPTION.md`). This covers all Mattboxx code from 8 November
  2026, including code first published in earlier releases; copies of
  releases up to 3.0.11 keep the MIT terms they were published with. The
  original firmware's MIT notice is kept verbatim in `licenses/upstream/`;
  MicroLink and the other components keep their own licences.

### Fixed

- System settings: a TX power left at the default (0) no longer becomes a
  fixed override when another System setting is saved; the field shows the
  saved value and the radio's current power beside it. Removing an override
  now asks for the reboot that restores the default.
- Reset history: USB, JTAG, eFuse, power-glitch and CPU-lockup resets are
  stored by name instead of UNKNOWN, and a fault reset that coincides with a
  firmware change (for example a brownout during the first boot after an
  update, which rolls the update back) is kept as "after BROWNOUT" next to
  FLASH/ROLLBACK. No additional flash writes.
- Diagnostics: a brownout reset explains that the supply voltage dropped
  instead of pointing to a missing core dump, and the reset history counts
  brownouts; with two or more in the last ten boots it shows "Multiple brownout
  resets detected. Check power supply and USB cable."

## [3.0.11] — 2026-11-08

3.0.9 and 3.0.10 were not published; their changes are part of this release.

### Changed

- The support button in the top bar shows only its heart icon; its tooltip
  and accessible label are unchanged, and the bar has more room.
- Packets relayed through DERP are read as soon as they arrive: the idle
  relay reader used to sleep 10 ms between checks, so a relayed packet could
  wait up to that long before processing.
- WireGuard handshakes take less time: X25519 squares with 36 instead of 64
  multiplications, and multiplies with a hand-written Xtensa routine (the
  product unrolled with the column sums in registers, about 30 % fewer
  instructions), compared with the C version on the device before first use
  (`crypto_asm.x25519_mul`). Measured on the board: 12.9 ms per key
  agreement, against 14.6 ms with the faster squaring alone. Handshake work
  runs in the task that decrypts
  incoming packets, so packets arriving during a handshake wait less.
  `/api/system/diag` → `crypto_asm` reports the last and longest X25519
  duration (`x25519_us_last`, `x25519_us_max`).
- Adding peers no longer stalls the data path: the static key agreement
  with each peer (one X25519, about 15 ms measured on the board) was computed
  when the peer was added, for every peer of the Tailnet map at start and on
  every map change. It is now computed at the first handshake with that peer,
  so peers that never talk to the gateway cost nothing.
- Relayed (DERP) traffic is handled at the same priority as direct traffic:
  the relay reader and writer ran below the web server and the integrations,
  so relayed packets could wait behind them under load. They rest 10 ms
  after 40 ms of continuous work so the web interface stays responsive.

## [3.0.8] — 2026-11-07

### Changed

- The UDP/TCP checksum uses the ESP32-S3 vector unit (PIE): eight 16-bit
  words per instruction into its 40-bit accumulator. As before, the gateway
  compares it with lwIP's own function on the device before first use and
  falls back to the scalar assembly loop, then to lwIP, if a result differs;
  `/api/system/diag` → `fast_checksum.impl` says which one runs. Measured on
  the board: 365 cycles for 1,400 bytes, against 2,264 for lwIP and 1,633 for
  the 3.0.7 loop.
- The Status page follows what is switched on: the main cards (uplink,
  Tailscale, system) come first; "Your features" shows a live tile for each
  feature that is on, with what it is doing now, and lists the rest once as
  available; the gateway Wi-Fi card appears only while the access point runs.
- "Suggested next steps" are computed from the gateway's state, most urgent
  first and at most three: Tailnet not connected or waiting for its policy,
  weak Wi-Fi signal, MQTT broker unreachable, exit node waiting for a restart,
  Tailnet names without the DNS relay, failing dynamic DNS, low memory, no web
  password, saved devices without monitoring, checks without any alert
  channel, an available update. Problems stay until solved; tips can be
  hidden for a week. Goals already configured move to the end, marked.
- Diagnostics → Hardware shows a "Connection & security" section: assembly
  self-tests and checksum cycles, TLS distrust counters, DNS relay stray
  answers, control-plane losses, the last reconnect with its stages, DERP
  reconnects and dropped packets.
- Every block of the Status page uses the same spacing.

### Fixed

- The guided-goal tiles lost their "recommended" mark when the capability
  list arrived and the tiles were drawn again.
- "No peers" on the Status page was not aligned with the rows above it.
- While the web page loaded, the dashboard (navigation and page layout) was
  briefly visible behind the sign-in screen before the browser knew whether
  the session was signed in. The page now starts hidden and shows the
  dashboard only after the gateway confirms the session; no data was shown,
  since every API already required the sign-in.

## [3.0.7] — 2026-11-07

Stable release. It includes every change of the 3.0.7 pre-releases listed
below and the following.

### Fixed

- Tailnet traffic still stopped when the coordination server closed the
  control session (HTTP/2 END_STREAM, GOAWAY or RST_STREAM), the most common
  way it ends: the gateway treated the close like a malformed policy and
  revoked it, so the "keep the last policy" behaviour of 3.0.7-beta.7 never
  applied to it (observed: an outage of about two minutes on 2026-11-05). A
  closed session is now a transport loss: traffic continues with the last
  policy (or follows the selected control-loss setting) until the new session
  delivers a fresh one. Messages received just before the close are applied
  first. Malformed or unauthorised map data still blocks immediately.
- The DERP relay connection dropped when a DERP frame header arrived split
  across two TLS records, which is ordinary stream behaviour (a TLS read stops
  at a record boundary); the header is now read in full. Relayed packets are
  also moved in place instead of being copied into a second allocation.
- Security: the AP DNS relay accepted the first datagram on its upstream
  socket as the answer. A late answer to an earlier query, or a forged
  datagram from any host able to reach that port, could be returned to the
  client and cached under another name. Answers must now come from the server
  the query was sent to, carry the query's ID (now random for every upstream
  query; the client's ID is restored) and repeat its question. Other
  datagrams are discarded and counted (`upstream_stray` in the DNS cache
  diagnostics).
- The IPv6 STUN parser could read one byte past a response ending in an
  empty mapped-address attribute.
- Handshake messages with a wrong MAC, which anyone able to reach the
  WireGuard port can send, wrote two log lines each; a flood now produces one
  warning per 30 s with a count.
### Changed

- The IPv4 UDP/TCP checksum, computed for every encrypted WireGuard packet
  sent, runs through a hand-written Xtensa loop (eight 16-bit words per
  zero-overhead iteration) instead of lwIP's one-word loop. The result is
  identical: before first use the gateway compares it with lwIP's own
  function on random data, every alignment and split buffers, and keeps
  lwIP's function if anything differs. `/api/system/diag` → `fast_checksum`
  reports the outcome and the cycles both take for 1,400 bytes: 1,633
  against 2,260 on the board (28 % fewer).
- The exit-node DNS service (PeerAPI DNS-over-HTTP for devices using this
  gateway as their exit node) runs on a minimal built-in server instead of a
  second general-purpose web server instance, which used about 2.5 KB of
  internal RAM and three network sockets even with no client. Behaviour is
  unchanged: GET and POST /dns-query, keep-alive, only known Tailnet peers on
  the tunnel address. Latency comes first: up to three connections as before,
  idle connections kept for 120 s (longer than clients keep them), answers
  sent in one packet without delay, and a lost UDP answer from the upstream
  resolver is asked again after 0.6 s instead of failing over to TCP (which
  many home routers do not serve).
- Each control-plane reconnect after a loss logs one warning with how long
  each stage took, and `/api/operations` → `tailnet_reconnects` reports
  `last_reconnect_ms` and `last_reconnect_stages`.
- `/api/system/diag` reports each task's run time (`tasks[].runtime_us`,
  `tasks_runtime_total_us`) and what the exit-node DNS service used at start
  (`exit_dns`).
- Less noise in the warning log: routine WireGuard handshake work (about
  32 ms) is no longer reported as a slow periodic run, and the duplicate
  answer to a handshake sent both directly and through the relay is logged
  at most once every 30 s.
- Encrypting and decrypting tunnel packets no longer zeroes buffers that are
  overwritten anyway.

## [3.0.7-beta.8] — 2026-11-04 (pre-release)

### Security

- Certificates issued under the eight eMudhra intermediate CAs compromised in
  October 2026 are refused on every TLS connection: control server, DERP
  relays, online updates, MQTT, ntfy, Telegram/e-mail, DDNS and the speed test.
  Their private keys can be derived from the public certificates, and the
  roots they chain to were still trusted by the firmware's certificate store,
  so someone able to intercept the board's traffic could present a valid
  certificate for any name. This is the firmware's counterpart of Tailscale
  bulletin TS-2026-013. WireGuard traffic between peers was never affected.
  `/api/system/diag` → `tls_distrust.refused_chains` counts refused attempts.
  Not covered: enterprise (EAP) Wi-Fi server validation with the built-in
  certificate store.
- The October 2026 "Tailworm" findings (Tailscale SSH, Serve/Funnel, app
  connector, Headscale) do not apply: the firmware has none of those features
  and uses its own DERP client.

## [3.0.7-beta.7] — 2026-11-03 (pre-release)

### Fixed

- Traffic over the Tailnet stopped for 30–115 s whenever the control-plane
  connection dropped (for example the coordination server closing the
  long-poll), even though Wi-Fi, DERP and the WireGuard tunnels were still
  up. Like the official Tailscale client, the gateway now keeps enforcing the
  last policy it received until a fresh one arrives. Nothing new is granted
  meanwhile, and a malformed policy, an explicit disconnect or an expired key
  still block immediately.

### Added

- Tailscale → "Advanced: control-plane outage" selects what happens while the
  coordination server is unreachable: keep the last policy (default, like the
  official client), keep it for a limited time (1 minute to 24 hours), or
  block traffic immediately (strict, the previous behaviour). It applies
  immediately, without a restart. `/api/tailscale` exposes it as
  `control_loss_mode` (`keep`, `bounded`, `strict`) and `control_loss_grace_s`,
  and reports `runtime.control_stale`.
- A control-plane loss while traffic continues is recorded as an informational
  event, "Tailnet control connection lost: <cause> (traffic continues with the
  last policy)", followed by "Tailnet control connection restored". It does
  not open an outage or send an important-event notification. When the
  limited time ends or the relay is lost too, the usual "Tailnet connection
  lost" event follows.

## [3.0.7-beta.6] — 2026-11-03 (pre-release)

### Changed

- A lost control-plane connection names what ended it, with its HTTP/2
  error code or network error, for example "Tailnet connection lost: control
  server sent GOAWAY (code 0)". The other causes are: server closed the
  connection, connection error, map session ended, stream reset, or invalid
  map data.
- Periodic DERP heartbeat/status lines and successful WireGuard handshake
  steps are informational again. They had filled the warning log within
  about 100 s and pushed out the warnings explaining a disconnection.

## [3.0.7-beta.5] — 2026-11-02 (pre-release)

### Fixed

- Warnings were not kept anywhere when the console was set to errors and no
  microSD card was fitted, so the reasons for a Tailnet or uplink reconnect
  were lost. The in-memory log (and the pre-crash log) now keeps warnings and
  errors regardless of the console level.

### Added

- Tailnet events name their cause:
  - "Tailnet connection lost: control-plane map stream silent", or the
    watchdog, PING, connection or key-expiry cause;
  - "Tailnet connected after N failed attempts (last: registration failed)",
    or the other failed step.
- Notifications recognise both the plain and the detailed texts.
- `/api/operations` → `tailnet_reconnects`: per-cause counters since boot,
  plus the last loss and the last failed attempt.
- A control-plane netmap that cannot be parsed is reported with its error
  offset, size and HTTP/2 frame details.

## [3.0.7-beta.4] — 2026-11-02 (pre-release)

### Changed

- Faster WireGuard data path on the ESP32-S3:
  - ChaCha20 and Poly1305 run as hand-written Xtensa assembly from internal
    instruction RAM.
  - Each assembly routine is compared with the portable C code at first use,
    and the device keeps using C if they disagree.
  - `/api/system/diag` reports the result as `crypto_asm` (1 = in use).
- The WireGuard socket is read in batches instead of one datagram per wake-up.
  The network input queue is larger (64), and the UDP receive queue too (16).
- The receive tasks and the web UI server run at the network stack's
  priority, so returning traffic and the web UI are no longer starved during
  heavy uploads.
- Small tunnel packets (pings, TCP acknowledgements, keepalives, handshakes)
  are decrypted before queued full-size data packets, so they do not wait
  behind a running transfer. The WireGuard replay window grows from 32 to 64
  packets to allow that reordering.
- Under overload the gateway drops bulk forwarded traffic first. It keeps
  ARP, DHCP, DNS, ICMP, WireGuard, the web UI and its own control
  connections. Bulk traffic may occupy at most 24 queue slots, fewer than
  before, which keeps queueing delay short.

Measured on one ESP32-S3 N16R8 reference gateway against 3.0.6 in the same
session (Wi-Fi uplink at about −53 dBm, LAN client to a Tailnet peer through
the gateway, medians; measured on the same code before the web UI backlog
change below):

| | 3.0.6 | 3.0.7 beta |
|---|---:|---:|
| One stream, download | 5.1 Mbit/s | 7.7 Mbit/s (+51 %) |
| One stream, upload | 5.7 Mbit/s | 6.3 Mbit/s (+10 %) |
| Four-stream upload | 5.9 Mbit/s | 6.2 Mbit/s (+6 %) |
| Four-stream upload runs with a flow stalled for 5 s or more | 3 of 4 | 0 of 4 |
| Tunnel ping idle / under load | 9 / 34 ms | 4.5 / 31 ms |
| Web UI status p95, worst run under load | 1.5 s | 0.4 s |

- With one busy stream the web UI p95 is about 80 ms higher than on 3.0.6
  (0.32 s against 0.24 s).
- Free internal RAM during traffic stays above 43 KB, about 2 KB less than
  3.0.6.
- Results depend on the radio link and the peer.

### Fixed

- Under sustained upload a TCP flow could stall for 8–12 s or time out: full
  network queues dropped the returning acknowledgements. Tunnel pings were
  lost the same way.
- In a burst of parallel web UI requests some were reset or waited more than
  10 s. When its 4 client slots were full, the server closed the least
  recently used session, usually a request accepted a moment earlier, and
  dropped connection attempts beyond a five-entry wait queue.
  - New connections now wait in a 12-entry queue for a free slot.
  - Only sessions idle for 5 s are closed, so a page that is open and
    refreshing is never disconnected.
- A temporary Service Gateway rule deleted before its deadline no longer
  produces a "temporary service rule(s) closed" announcement at expiry. The
  lease is still closed.

### Added

- `/api/operations` `forward_drops`: counters for frames dropped or refused on
  the forwarding path, kept in RAM only and reset at boot. Covered: shed under
  overload, refused by the input queue, Wi-Fi transmit, WireGuard
  transmit/receive queues and packets missing before decryption.

## [3.0.6] — 2026-10-29

### Fixed

- GitHub firmware downloads tolerate temporary TLS/HTTP read pauses within
  bounded inactivity and total deadlines, while retaining HTTPS, checksum,
  board/version and exclusive-writer checks.
- Browser firmware uploads tolerate receive timeouts and erase only the
  declared image size. Failure diagnostics distinguish stalls, closed
  connections and flash errors; unacknowledged cleanup prevents another write.
- Upload progress distinguishes bytes sent from device verification. Lost
  responses are not treated as proof of a failed install or silently retried.

## [3.0.5] — 2026-10-29

### Added

- Optional MQTT power-return events for Home Assistant automations, with a
  native event entity, notification switch and boot diagnostics. Events are
  not retained; boot identifiers support duplicate suppression and retained
  state supports catch-up when Home Assistant starts later. Software restarts
  and Wi-Fi/MQTT reconnections do not generate a possible-blackout event.

## [3.0.4] — 2026-10-29

### Fixed

- ntfy restart messages describe the hardware reset cause in plain language
  instead of a numeric reason. Selected power-on notifications add
  `(possible blackout)`; software restarts and faults never receive that label.

## [3.0.3] — 2026-10-29

### Added

- Separate power-on (blackout recovery) and other-restart notification choices
  for Telegram, email and ntfy. First power-up/cable reconnection can also
  produce a power-on reset; crash and watchdog events remain distinct.
- Configurable Telegram/email connectivity warning delay (15–3600 seconds,
  default 60), independent of startup notifications.
- Notification failures include bounded, credential-free memory and retry
  diagnostics using existing logs, preserving log buffer sizes and allocation.
- Destination user id label and expandable Telegram setup guide.

### Fixed

- Telegram/email connectivity warnings default to a continuous 60-second
  Wi-Fi or Tailnet outage. Brief recoveries remain eligible for enabled local history without a
  delayed warning; repeated disconnect events do not restart the window.
  A queued long-outage warning becomes a recovery summary if connectivity
  returns before delivery. Other warnings, security events and tests keep
  their existing event selection.
- Notification queue completion cannot remove a newer message after the
  in-flight head was evicted. A failed delivery-task allocation is retried
  with bounded backoff without requiring another message.
- Notification status refresh preserves unsaved Telegram/email edits, ignores
  stale responses and prevents concurrent saves of the same channel. The
  Automation Refresh button also refreshes these notification cards.

## [3.0.2] — 2026-10-25

A reliability fix, no new features. Settings and the partition layout are
preserved; going back to 3.0.1 keeps them too. Includes the fixes of the
unpublished 3.0.2-beta.1 plus all-or-nothing saves for the remaining
settings pages.

### Fixed

- **Settings could be left half saved.** Notification (Telegram and email),
  event history/trends/settings-copy switches and tailnet names were saved
  one NVS key at a time: if a later write failed, the page showed an error
  but some switches had already changed and applied at the next start. Each
  group is now saved as one record, all or nothing; a damaged record means
  "off". Settings from 3.0.0/3.0.1 are migrated, and the old keys are still
  written so that a return to 3.0.1 keeps the settings.
- **The same could happen on the Network, Tailscale, System and MQTT pages,
  in 4via6 settings and in a secrets restore.** These saves now form one
  transaction: before each key is changed its previous value is recorded in
  an undo journal in NVS; if any write fails nothing of the request is kept,
  and a save cut short by a power loss is undone at the next start. Live
  changes (time zone, session timeout, web password switch, transmit power,
  modem sleep, AP auto-off, TTL, DNS relay, MTU, 4via6) are applied only
  after the whole save succeeded. Previously a Tailscale save with an
  invalid 4via6 subnet was refused only after the other Tailscale settings
  had been written; it is now refused before anything is stored. A failed
  Wi-Fi list save no longer changes the running list.

### Tested

- Automated offline campaign on the release source, including new
  fault-injection tests of the actual storage code on a simulated NVS (a
  failure at every write) and of the undo journal (a simulated power cut
  before every NVS operation of a save and again during the recovery).
  Handler wiring is covered by build and code review, not by end-to-end
  fault injection on each page.
- On an N16R8 test board, with the exact release image: System, Network,
  Tailscale and MTU settings saved in one request each were kept after a
  restart; a Tailscale save with an invalid 4via6 subnet was refused and
  changed nothing; the published 3.0.1 read all of them after switching
  back, and 3.0.2 again after returning; feature and page checks passed.
  The migration of 3.0.0/3.0.1 notification, history and tailnet-name
  settings was checked on the same board with 3.0.2-beta.1 (same storage
  code for those records). No physical NVS fault or power cut was injected
  on the board.

## [3.0.1] — 2026-10-25

Previously available as 3.0.1-beta.1. New optional services stay off until
configured. Existing 3.x settings and the partition layout are preserved.

### Added

- **Dynamic DNS** back in the image (Network → Internet): DuckDNS, Cloudflare
  or any HTTPS update URL. Cloudflare learns the public address from its own
  trace endpoint when Tailscale has not seen it. Off until a provider is
  chosen ([guide](docs/DDNS.md)).
- **First boot asks how the gateway reaches the Internet:** Wi-Fi, an
  Ethernet cable (W5500, default wiring filled in, cable first, Wi-Fi as an
  optional backup) or a mobile network (SIM: APN, PIN, wiring, roaming, data
  consent; alone it needs a Tailscale auth key and offers no exit node, with
  Wi-Fi it is the backup). The time zone is taken from the browser.
- **French and German**, and the first-boot setup in every language with a
  language picker. All six languages cover every string of the UI.
- **Status:** recent events and the optional features at a glance, each
  linking to its settings.
- **Profiles** also switch on the new features: Gateway adds a settings copy
  before updates, Recovery the event history, IoT tailnet names for Wi-Fi
  clients, Monitoring the event history and trends.

### Changed

- **System:** *Firmware* (installed firmware, updates, migration) and
  *Backup & reset* (backup file, settings copies, reset) replace
  Maintenance; old links still open Firmware.
- **Telegram and email** have separate cards, each with its own Save, test
  and event choice.
- **Faster pages:** each language is a small cached script loaded only when
  used (page about 156 KB instead of about 230 KB gzip), and an unchanged
  page is answered with an empty 304.
- Email errors say what to do first (sign-in required, app password, From
  address refused), then the server's words.

### Fixed

- Gzip response headers are retained on the main and first-boot pages instead
  of displaying compressed bytes as text.
- Phones: the bar with the page groups no longer covers the top of the page
  while scrolling; focused fields and opened links stop below the header.

## [3.0.0] — 2026-10-25

Stable platform release: 8 MB partition table for ESP32-S3 N8R8 and N16R8,
one firmware image with every language and Ethernet, optional cellular
uplink, and new local features that are all off until switched on.
2.x gateways move over with the 2.1.0 bridge (over the network) or with one
USB install; settings are kept ([guide](docs/MIGRATION-3.0.md)). Same
source as 3.0.0-beta.2 apart from the version number and one layout fix in
the Firmware update card. Pre-releases: 3.0.0-beta.1 and 3.0.0-beta.2
(2.0.4-beta.3 was cancelled before publication and continued here).

**Supported boards:** ESP32-S3 with 8 MB octal PSRAM and at least 8 MB of
quad flash — N8R8 and N16R8 modules and boards (for example
ESP32-S3-DevKitC-1 N8R8/N16R8, ESP32-S3-WROOM-1/1U N8R8/N16R8). Tested on
N16R8. Not supported: 4 MB flash (stay on 2.x), 2 MB quad PSRAM (R2), no
PSRAM, octal-flash modules (WROOM-2, N16R16V, N32R8V) and other ESP32 chips
([hardware](docs/HARDWARE.md)).

### Added

- **Move from 2.x without a cable:** the 2.1 bridge, installed by the 2.x
  updater, downloads 3.x from GitHub, verifies it and rewrites the boot
  loader and partition table; settings are kept and a 3.x that does not
  start returns to the bridge. Tested end to end on a N16R8.
- **One image** with every Web UI language and the W5500 Ethernet driver
  (OFF until configured), on a new 8 MB layout with 3.5 MB update slots.
- **Cellular uplink (experimental):** UART modem with a SIM, primary or
  failover, write-only SIM PIN and APN password ([guide](docs/CELLULAR.md)).
- **Event history** (Tools → History): starts, crashes, updates, uplink and
  tailnet changes, failed admin logins, settings copies, kept in the new
  storage area of the flash.
- **Trends** on Status: internal and PSRAM memory, uplink traffic, Wi-Fi
  signal, CPU and online peers; 6 hours in detail, about 45 days in summary.
- **Settings copies** (System → Settings copies): up to three copies of all
  settings, by hand or before each update, restored at the next start;
  never downloadable, erased by a factory reset.
- **Tailnet names for local devices** (Tailscale page): devices on the
  gateway's Wi-Fi, and optionally on the home network, resolve tailnet
  peers by name (`nas`, `nas.tail1234.ts.net`).
- **Telegram and email notifications** (Automation), next to ntfy.
- **Throughput test** (Tools): the gateway downloads from a URL, or the
  browser downloads from the gateway.
- **Setup wizard:** a *Monitor and get alerts* role and optional extras
  (event history, trends, settings copy before updates, tailnet names).
- All of these are **off by default** and use no memory, processor time or
  flash writes while off.
- **Trends chart** on Status: a tile per measure (current value and a small
  line) opens a full chart with time and value axes, legend, hover readout
  and lowest/average/highest; while trends are off the card offers a
  one-click switch.
- Actions that need a password session (migration, restoring or deleting a
  settings copy, factory reset, new tailnet identity) say up front that the
  **web UI lock** must be on — *Require the admin password* in System →
  Access — instead of failing with a bare error.

### Changed

- **Web UI reorganised:** the long pages show one group of cards at a time
  (Network, Tailscale, Diagnostics, Automation, System) with links straight
  to a group; every page has the same width (a stray tag made all pages
  after Network full-width); Wake-on-LAN moved to Devices & Recovery.
- Application tables (scan cache, firewall lists, saved networks, Service
  Gateway rules, 4via6 flows, DHCP reservations, WoL devices, Devices &
  Recovery store, console capture) moved from internal RAM to PSRAM, leaving
  more internal RAM for WiFi, lwIP and the VPN.
- 64-byte data-cache lines for code and data in PSRAM. Free internal RAM
  measured on a N16R8: about 44 KB on 3.0.0-dev.2 versus about 17 KB on
  2.0.4-beta.2; speed to be confirmed on hardware.
- Resource admission guard defaults: 8 KB free internal RAM and a 4 KB
  largest block (were 16 KB / 8 KB). Estimates, not measured limits; saved
  settings are unchanged.

### Not included

- Dynamic DNS (DuckDNS, Cloudflare) is not in the build; it may return in a
  later release. SNMP stays available (off by default).

### Tested

- Automated offline campaign (unit, integration and browser tests, firmware
  build) on the release source.
- On an N16R8 test board: USB update keeping settings; real network
  migration 2.x → 2.1.0 bridge → 3.0.0-beta.1 from the GitHub releases, keeping
  settings and the tailnet identity; event history, trends, settings copies,
  tailnet names with real peers and the LAN DNS listener, SNMP v2c, the
  throughput test; a 20-minute run with every option on at once (history,
  trends, tailnet names, SNMP, notifications, HTTP, DNS and SNMP load):
  no errors or restarts, about 44–47 KB of free internal RAM.
- Email on the board: TLS (port 465) and STARTTLS (587) to a real provider
  with certificate checks, up to the sign-in step; servers with a wrong or
  self-signed certificate are refused. SNMP v2c answered with the configured
  community and ignored a wrong one.
- Not yet tried: delivery with a real email account or Telegram bot, an
  N8R8 board, a real cellular modem, W5500 Ethernet hardware.

### Fixed

- The 2.1 bridge reported *no 3.x release found*: the GitHub release list
  had grown beyond its read buffer. Updaters now read 10 releases into a
  512 KB buffer, and `tools/check_release_list.py` warns before the list
  outgrows the 2.x updaters already in the field.
- Factory reset said *triggered* even when the gateway refused it.
- System → Maintenance: the *Running* version sat mid-row and the
  automatic-install settings were clipped by their left border.
- MQTT and ntfy stopped connecting with no explanation when the resource
  admission guard was on: at the normal ~17 KB of free internal RAM the old
  default threshold paused all optional work. The Health & resources card now
  warns while the guard is pausing work, the MQTT badge reads *Paused by the
  resource guard* and the ntfy test says the same.
- *Check now* answered `ESP_ERR_INVALID_STATE — refresh before another
  action`. Refusals now say why (another check running, the same device
  checked less than a minute ago, or the resource guard) and the page keeps
  working.
- The configuration profile selector showed *Gateway* whatever was active; it
  now shows the active profile, or *No profile applied*.
- Network: the *Device-wide network* card touched the *Uplink networks* card.

## [2.1.0] — 2026-10-25 (migration bridge for 2.x)

A 2.x update whose only job is to move a gateway to the 3.0 flash layout
over the network. Installed by the 2.x GitHub updater like any update; then
System → Maintenance → *Move to the 3.0 flash layout* (needs the web UI
lock and a signed-in session) downloads 3.0 from GitHub, verifies it,
writes it next to the running firmware, rewrites the boot loader and
partition table and restarts into 3.0. Settings and the tailnet identity are
kept; a 3.0 that does not start returns to 2.1.0. English only, no Ethernet
or cellular driver. Tested end to end on an N16R8 from the real GitHub
release ([guide](docs/MIGRATION-3.0.md)).

## [2.0.4] — beta 2, 2026-10-24

### Improved

- The Service Gateway card on the Status page appears only while a service
  rule is **enabled** or temporary access is open, just above *What do you
  want to do?*. Choosing the role during setup, or saving a disabled rule,
  no longer brings it back.
- iPhone and iPad: the sign-in, password and setup screens no longer show the
  dashboard underneath when the on-screen keyboard opens.
- Menu order follows the setup flow: Status, Network, Tailscale, Firewall,
  Devices & Recovery, Automation, Diagnostics, System. Devices & Recovery has
  its own icon.
- Phones: the menu button opens and closes the menu; the menu opens below the
  bar so the button stays visible.
- Devices & Recovery: cards are spaced like the other pages, switches sit one
  per line, fields use columns on wide screens and each device profile has a
  header with its state. In simple mode the guard thresholds are an advanced
  setting and the connectivity checks card keeps its title.
- Field rows on Network, Automation and System use the same column layout.
- Devices & Recovery: *Check now* and *Recover with WoL* show the result live.
  While a job runs the page re-reads its state every 2 s, updates only the
  device badge and job line (unsaved edits stay), and stops when the job ends.
  Badges read *Reachable · 12 ms*, *Not reachable*, *Checking the service…*.
- Devices & Recovery: every field explains what it is for and shows an
  example while empty; optional ports are empty instead of 0.
- The `.local` name is easier to change: *Change* next to *Name on this
  network* on the Status page opens the hostname field, which previews the
  address it gives and says when a restart is needed. Status and Network show
  the name that answers now until the restart.
- Status refresh pauses while the browser tab is hidden and catches up at once
  when you return, instead of waiting up to 30 s.

## [2.0.3] — 2026-10-24 (beta)

### Improved

- **Status page:** live status comes first. The Service Gateway card appears
  only when service rules exist, a temporary rule is open or that role was
  chosen in the first-boot wizard; *What do you want to do?* moved to the end
  of the page and still offers every guide.
- The Uplink card shows the board's own name on the network
  (`esp32-tailnet-xxxx.local`, as a link).
- A recovery-only access point is shown as **Standby** (it turns on if the home
  WiFi is lost) instead of *Disabled*.
- Internal RAM: the summary says *Free internal RAM*, and its bar is coloured by
  absolute headroom, so the normal ~20 KB is no longer shown as an alarm.
- Firewall in simple mode shows a summary of active rules instead of an empty page.
- Network: the hostname hint describes the actual behaviour (DHCP name and
  `name.local`; empty uses the board's own name, shown in the field) and the
  TTL override moved to the advanced settings; the LAN → Tailnet card is named
  *LAN → Tailnet service gateway*.
- Long values in status rows wrap at natural points instead of mid-word on phones.
- No guide opens by itself at sign-in any more: the roles chosen during setup
  are highlighted in *What do you want to do?*. The exposure acknowledgement
  of a guide is asked once per browser; new service rules still start disabled.
- New strings translated into Italian, Spanish and Simplified Chinese.

## [2.0.2] — 2026-10-23

### Fixed

- GitHub firmware installation could restart with a panic while beginning the
  update. Cache-sensitive flash operations now use the existing internal-stack
  admin server, separately from the HTTPS downloader's PSRAM stack, without
  reserving another task stack at the expense of VPN startup. This applies to
  both **Install latest update** and scheduled automatic installation.
- An affected 2.0.0/2.0.1 installation needs one manual firmware upload or USB
  update to receive the correction; keep existing settings when using USB.
- A firmware update could hang until restart when the admin server's internal
  work message was lost under low memory. The updater now notices an operation
  that never started, retries it once and then reports a timeout; an operation
  already running is always completed.
- Restore VPN startup memory headroom with the SDK's standard panic handler.
  Reset history and pre-crash capture remain; full reporting after an
  unrecoverable cache fault is best-effort.

### Preserved

- Existing settings, app identity, partition layout and update verification.
- English-only Web UI in the experimental W5500 image; WiFi translations stay.

## [2.0.1] — 2026-10-23

### Fixed

- First-boot setup could not pair on real hardware: every setup request was
  refused with "setup is only available through the device AP". The web
  server receives IPv4 clients as IPv4-mapped IPv6 addresses; the same defect
  made the sign-in attempt limit treat all clients as one address.
- The BOOT-button watcher of the setup could overflow its stack and restart
  the gateway, which also discarded the pairing in progress.
- A restart during setup after the Wi-Fi test (power loss, unplugging) could
  leave the gateway in normal mode without an admin password. The Wi-Fi test
  is no longer stored before Finish; the setup simply starts again.

### Added

- Each gateway answers to its own name on the home network,
  **esp32-tailnet-xxxx.local** (the code of its setup Wi-Fi), and uses it as
  its DHCP name unless a hostname is set. The setup summary and final page
  link to the address received during the Wi-Fi test and to this name.

### Improved

- Pairing window extended to 10 minutes, with clearer messages when the
  gateway restarted or the setup was opened in a second window.
- Crash diagnostics keep working when code cannot be fetched from external
  memory (panic handler in internal RAM).

### Changed

- The **experimental W5500** image serves the Web UI in English only, to fit
  the application partition with the new name responder. The WiFi image keeps
  the Italian, Spanish and Chinese translations.

## [2.0.0] — 2026-10-23

### Added

- ESP32 Tailnet Gateway — Mattboxx Edition identity, black/green artwork,
  documentation website and three installation paths: browser, Easy Install
  for Windows/macOS/Linux, and advanced firmware downloads.
- Physically paired first-boot wizard for an unconfigured ESP32-S3, with
  sealed setup requests, a user-created admin password and guided WiFi,
  Tailnet and role configuration. Existing installations retain their settings.
- Selective LAN → Tailnet destination tests, timed rules, Service Watch,
  rule guides, counters and sanitized rule transfer, separate from AP forwarding.
- Device registry and bounded Smart Recovery, layered health checks,
  connectivity guidance, configuration profiles and local diagnostic export.
- Responsive Simple/Advanced administration, capability-aware controls,
  MQTT/Home Assistant, ntfy events and operational SNMP metrics.
- Optional **experimental W5500 Ethernet** image with explicit hardware setup.

### Improved

- PSRAM-backed optional task stacks and a shared task reaper reduce internal
  RAM pressure across service start/stop cycles. VPN startup requests are
  coalesced and task-start failures are explicit rather than silently lost.
- Increase the MQTT manager's PSRAM stack headroom for synchronous transport
  error handling during WiFi reconnection.
- Original-packet authorization, bounded flow/fragment handling, API origin
  screening, persistent-setting validation and optional-service isolation.
- Existing Tailscale/Headscale, direct/DERP, subnet routing, AP gateway,
  exit-node roles, 4via6, firewall, WoL and user-controlled OTA are preserved.

### Migration

- Legacy bridge **0.1.38-Mattboxx-1.100** adds the 2.x version/update path while
  retaining the app identity, NVS namespace and partition layout.
- Repository renamed to `Mattboxx/esp32-tailnet-gateway`. Installations on 1.13
  or earlier that missed the bridge need one manual update with `firmware.bin`
  or the Easy Install keep-settings option; historical releases remain intact.
- Original Csontikka firmware and MicroLink credits and licenses are preserved.
  Version 2.0.0 identifies this edition, not an upstream firmware release.

## Development history incorporated into 2.0.0

### 0.1.38-Mattboxx-1.14-dev.8 — local stability correction, not released

- Move the optional SNMP task stack to PSRAM on supported builds, with matching
  SDK teardown, so a fragmented internal heap need not allocate its 4 KiB stack.
  The control block still requires internal RAM; failed starts remain explicit.
- Correct local SNMP qualification to walk all 109 current objects and detect
  worker-creation failures separately from generic allocation log messages.
- Preserve the stable OTA slot with explicit LAN-bound test transport and
  pinned-version/image/layout guards. No policy or authentication relaxation.

### 0.1.38-Mattboxx-1.14-dev.7 — local correction candidate, not released

- Request a fresh peer map when the streaming coordinator starts without
  current policy authority. Retry incomplete initial registration instead of
  declaring a usable connection based on cached peers or keepalives. Data
  authorization remains fail-closed; hardware reconnection qualification pending.
- Display pending policy separately from connected control transport in Status
  and Tailscale cards, including EN/IT/ES/ZH wording.
- Prefer current rule source-refusal evidence over shared destination reply
  observations; do not confuse a gateway destination test with LAN delivery.
- Harden local qualification tools: explicit Windows LAN probe interface,
  exact echo validation, honest interrupted-soak analysis, private no-reset
  capture, isolated Linux sanitizer runner and hidden password prompt.

### 0.1.38-Mattboxx-1.14-dev.6 — ESP32 Tailnet Gateway, local candidate

- Rename the product to **ESP32 Tailnet Gateway — Mattboxx Edition** (formerly
  ESP32 Homelab Gateway) with a new original logo, banner, diagrams and README.
  NVS namespace, app identity (`esp32_tsr`) and updater identity are unchanged.
- Service Gateway: per-rule destination test, Service watch, evidence-aware
  diagnosis, templates, guided setup and sanitized transfer.
- Configuration profiles with preview, binding token and rollback; capability
  manifest drives UI gates; optional-module supervisor.
- Web security: cross-origin/cross-site screening for every state-changing
  handler including login and logout, DNS-rebinding Host check without a
  password, device-wide login budget shared with the remote console.
- MQTT state budget and strict command parsing; ntfy system events; SNMP
  operational subtree; optional W5500 Ethernet uplink in a separate
  `esp32-s3-eth` build (not hardware-validated).
- Recovery access point returns 60 s after the saved WiFi disappears and
  stays until it is back.
- Web UI: one design system for old and new screens (standard button size,
  44 px touch targets, 16 px inputs on phones), Service Gateway rules as a
  table on desktop and cards on phones with an editor, a goal-based start,
  simple/advanced mode, an at-a-glance strip, and English/Italian/Spanish/
  Simplified Chinese with browser detection. The embedded page is minified
  at build time (about 25 KB smaller before translations).
- Hardware campaign fixes: a stream restart no longer suspends a complete
  Tailnet policy (hosted-control deltas were rejected and tunnel data blocked);
  login/logout now refuse cross-site requests.

### 0.1.38-Mattboxx-1.14-dev.5 — bounded fragments and health, local/unqualified

- Reassemble a bounded IPv4/IPv6 tunnel-ingress subset before original-address
  policy/NAT checks. Require current key, source ownership and policy generation;
  reject overlaps, stale/oversized/over-capacity input. Not full fragment parity.
- Block traffic on control transport loss; only a complete fresh identical map
  within 30 seconds can retain prior return-flow state. Explicit disconnect,
  invalid authority and changed policy still revoke state. No offline bypass.
- Disable stale operational UI actions on refresh errors and distinguish an
  unconfirmed/possibly partial WoL send from a confirmed local send or boot.
- Add OFF-by-default gateway TCP, DNS lookup and configured Internet/Tailnet TCP
  checks sharing the recovery worker. Persist settings, bound cadence/backoff,
  expose evidence/guidance, sanitized export, HA sensors and optional ntfy alerts.
  No default public target, application-health promise or automatic reset.

### 0.1.38-Mattboxx-1.14-dev.4 — operational integration, local/unqualified

- Add bounded related ICMP error handling and IPv6 option/atomic-fragment
  decoding; retain current key/ownership/return-flow authorization. Non-atomic
  tunnel fragments and unsupported headers remain denied, not silently widened.
- Refuse cross-origin browser writes in authenticated administration handlers.
- Add MAC-bound registry profiles and an explicit, cancellable, bounded WoL /
  TCP host/service recovery worker, IPv4 DNS/cache and local/Tailnet scopes.
- Add opt-in monitoring/resource admission, socket counts and policy-authority
  diagnostics. Optional jobs remain independent of routing and MQTT/ntfy.
- Add persisted LAN→Tailnet exposure leases with monotonic/clock/restart guards,
  changed-rule denial, explicit renewal/permanent action and retained closed
  records. Automatic deletion is not implemented in this increment.
- Integrate Devices & Recovery UI, Network lease controls, MQTT/HA state and
  recovery controls, opt-in ntfy commands/results, capability and sanitized
  operational export APIs. No automatic upload or mandatory public probe.
- Prepare one log-saving offline validation runner and additional actual-C /
  synthetic-browser tests. Final consolidated/hardware validation is pending;
  this entry is not a completed-roadmap or stable-release claim.

### 0.1.38-Mattboxx-1.14-dev.3 — bounded peer convergence, local candidate only

- Fix valid replacement at the 16-peer limit: remove revoked identities in the
  private policy candidate before upserts; reconcile the owning WG task before
  installation without increasing capacity or trusting cached keys for access.
- Suppress obsolete queued adds/removes against current authority. Propagate
  coordinator allocation/queue failures into a blocked full-map refresh instead
  of silently dropping work. Visibility is never a service-port permission.
- Match reference nonempty full-peer precedence and ignore authorization/peer
  mutations in keepalives. Preserve unrelated peers when an empty/null Peers
  field accompanies a genuine delta.
- Add actual-C peer/compiler/coordinator/manager regression fixtures with
  explicitly simulated WG installation, queue and NVS boundaries.
- Preserve the complete Master Prompt as a permanent development mandate,
  goals, dependency-ordered roadmap, implementation matrix and exact handoff.
- Add an opt-in external, read-only resource/continuity sampling tool. Its
  offline tests are not a physical soak or a policy-compliance claim.
- No push, flash, release, new firmware-facing feature or stable promotion.

### 0.1.38-Mattboxx-1.14-dev.2 — bounded Tailnet authorization, local candidate only

- Confirm and address missing per-port/protocol MapResponse enforcement in the
  pinned MicroLink receive path. Separate peer cryptographic/source ownership,
  locally owned destinations and inbound service authorization before NAT/4via6.
- Compile legacy and incremental named filters atomically with bounded PSRAM
  storage. Empty filters deny new inbound traffic; malformed, unsupported or
  oversized policy updates fail closed, including allocation failure.
- Invalidate authority and bounded return-flow state on new streams/reconnects;
  process peer revocations/AllowedIPs independently of the asynchronous WG queue.
- Add actual-C policy and receive-path regressions (mock crypto/netif), resource
  bounds, and a separate two-real-client validation procedure. This is not a
  claim of full Tailscale policy compliance or hardware qualification.
- No new user-facing feature, automatic policy bypass, push, flash or release.

### 0.1.38-Mattboxx-1.14-dev.1 — operational clarity, no new public release

- Rename product-facing documentation/UI to ESP32 Homelab Gateway — Mattboxx
  Edition, preserving repository URL, app identity, NVS layout and user names.
- Add passive LAN → Tailnet rule diagnostics, saved exposure path/source
  explanations and next steps. Do not equate installed mappings or counters
  with service reachability. No new task, probe, socket or automatic poller.
- New UI rules start disabled. Failed/malformed reads report unavailable,
  preserve draft fields and prevent an unknown-state save. Drafts do not retain
  misleading live-state labels. Add authenticated, no-store diagnostic fields.
- Save/export/restore only forwarding configuration, not read-only runtime
  diagnostics, keeping the saved request bounded independently of explanations.
- Publish WoL address-book changes only after successful NVS persistence;
  retain its original record layout, validate bounded records and malformed
  API fields, and synchronize lazy initialization/read/save paths.
- Strictly parse MAC octets/separators without signed or partial hex coercion.
- Distinguish a sent magic packet from verified power/service state.
- Correct the Ethernet support claim: no application driver/uplink integration
  exists. Document upstream ownership of SNMP/metrics and protocol features.
- Add code-backed product audit, architectural boundaries and prioritized
  roadmap. No stable promotion, OTA upload or factory flash accompanies this work.

## [0.1.38-Mattboxx-1.13] - 2026-10-20

Stable release of the 1.13 integration, with matching firmware/tag version
and eligibility for the opt-in stable update channel. Runtime source remains
the same as 1.13-dev.1; only the embedded version/build metadata changes.

- Integrate relay TLS certificate/hostname verification, WireGuard replay,
  key/handshake lifetime, nonce serialization, strict key/Noise parsing and
  monotonic timestamp corrections, retaining custom routing/reply hooks.
- Correct STUN measurement and relay reporting, preserve explicit policy,
  recover unanswered peer sessions and bound dead/stalled control sessions.
- Import v0.1.38's completion-waiting TCPIP netif lifecycle and copy-free TX,
  not the v0.1.37 teardown regression. Preserve custom startup/rollback and
  restart-based published-instance lifetime; guard local SD snapshots.
- Add authenticated WG TX profiling/diagnostic control with strict validation;
  expand relay measurement visibility to 32 entries.
- Add actual-C upstream integration regressions and keep existing feature,
  browser, routing, ntfy, SNMP and updater coverage.

See [source mapping, retained behavior and test scope](docs/upstream/UPSTREAM-0.1.38.md).
User-facing changes and download instructions: [release notes](docs/releases/RELEASE-1.13.md).

## [0.1.33-Mattboxx-1.12-dev.1] - stable promotion, 2026-10-20

- Mark the existing 1.12 beta GitHub release stable/latest at the maintainer's
  request, without rebuilding, changing the tag/assets or flashing the board.
  The retained dev.1 tag is intentionally ineligible for the current automatic
  updater; use manual OTA/download. Installed identical builds need no flash.
- A fresh authenticated Tailnet check observed 251,771 seconds of uptime;
  32 samples over a bounded 180-second check observed no reboot or integration
  disconnect. This is not a new multi-day continuous observation.
- Retain upstream v0.1.32/v0.1.33 fixes, persistent optional WiFi power save
  (OFF by default), all custom controls and original support/credit links.
- Make the NAS recovery use case and its hardware, power, network and WoL
  limitations explicit. Add a recovery checklist and community post drafts.
- Correct stale build-directory/download links, distinguish upstream board
  reports from current fork validation, and derive the flashing README's
  upstream version from the release instead of hard-coding v0.1.31.
- Remind reporters that logs still need manual redaction before publication.

See [stable release notes and verification](docs/releases/RELEASE-1.12.md).

### 0.1.33-Mattboxx-1.12-dev.1 — upstream fixes and optional WiFi policy (beta)

- Integrate all published v0.1.32/v0.1.33 runtime changes: reduce WireGuard
  logging overhead, support legacy manual exit-node DNS/NAT, guard partial
  DERP queue initialization and make the DERP connection wait interruptible.
- Add live/persistent WiFi modem-sleep control, preserving the fork's OFF
  default. Expose saved/runtime policy in UI, MQTT/HA and ntfy info, retain
  it in backups and report driver/persistence failures honestly.
- Offer a one-click, user-initiated Ko-fi payment window on desktop and
  a normal tab on mobile. No embedded payment form or third-party preloading.
- Preserve all Mattboxx features, upstream credits and the stable 1.11 release.
See [beta release notes and limits](docs/releases/RELEASE-1.12-dev.1.md).

## [0.1.31-Mattboxx-1.11] - 2026-10-13

- Add a quiet, optional Mattboxx Ko-fi tip button in the Web UI footer, README
  and GitHub funding menu. Keep all features free and original upstream credits
  and support links clearly separate.
- Use a plain outbound link with no embedded widget, remote assets, tracking,
  popups or background calls. Keep the existing dark theme; include mobile,
  keyboard and touch-friendly styling and suppress the device-page referrer.
- Retain all upstream v0.1.30/v0.1.31 and Mattboxx features and the verified
  1.10 startup/AP, relay-reply, SNMP and login fixes. The withdrawn 1.10 tag is
  preserved; the new version lets previously installed 1.10 devices update.
See [release notes and verified scope](docs/releases/RELEASE-1.11.md).

## [0.1.31-Mattboxx-1.10] - 2026-10-13

Withdrawn on October 13 before adding the Mattboxx support link. Source tag
retained; replaced by 1.11. This section records its runtime verification.

Stable promotion of the verified dev.18 runtime, with a stable version/tag and
no functional code change. Includes upstream v0.1.30/v0.1.31, opt-in GitHub
stable/beta/manual/automatic updates, ntfy transport/streaming improvements,
forwarding packet/configuration fixes and all earlier Mattboxx additions.
See [release notes and verified scope](docs/releases/RELEASE-1.10.md).

### Startup, AP control, relay replies and logins

- Create Microlink worker stacks largest first and hold coordination/cache
  work behind an all-workers-ready barrier. Clean up partial startup before
  bounded retries; show an explicit startup error instead of endless Registering.
- Reserve one static 8KB AP-policy worker at boot. Coalesce repeated requests,
  retain grace periods and retry mode changes without allocating new stacks.
  Suppress AP recovery during intentional restart/shutdown.
- Prefer PSRAM for the previous-boot log and ordinary buffers above 1KB;
  initialize the process-wide JSON allocator once before application workers.
  Keep DMA/task stacks internal and retain their original stack sizes.
- Separate authenticated direct-path activity from DERP activity. Receiving
  relay traffic no longer preserves a stale direct endpoint indefinitely:
  nonempty relay-delivered packets select relay replies immediately. Empty
  relay keepalives retain a recently healthy direct path. No session is discarded.
- Treat an unknown zero STUN baseline port as uninitialized, not symmetric NAT.
  Label the retained log Previous-boot log: a normal software restart is not
  evidence of a panic. Log numeric WiFi disconnect reasons and memory budgets.
- Add actual-C allocation/retry/endpoint regressions, two-restart device checks
  and opt-in private tunnel-counter diagnostics. Preserve every existing custom
  feature, upstream v0.1.31 alignment and saved settings. Dev.12–17 were local
  test candidates, not published releases; see the dev.18 validation record.
- Fix session eviction with the idle timer OFF: all expiries were identical,
  so every additional login replaced slot zero, even immediately after use.
  Track activity independently; prefer empty/expired slots, then true LRU.
  Keep four sessions, token validation, optional timeout and password unchanged.

### 0.1.31-Mattboxx-1.10-dev.11 — fix SNMP/Tailnet input recursion

- Resolve the reported alternating `ts_input_hook` / `wg_input_hook` crash.
  Periodic network and SNMP installers captured each other's input callbacks,
  causing unbounded recursion, stack exhaustion and a watchdog/panic restart.
- Remove the redundant transparent WireGuard input shim. Listener policy stays
  enforced by the IPv4-core wrapper; SNMP retains tunnel RX/TX counters and
  physical STA/AP ACL, TTL and MTU hooks remain unchanged.
- Test the actual SNMP and network installers together, not just individually:
  4,000 alternating refreshes, both installation orders, reconnect/address reuse,
  exact-once counting and 20 disable/enable cycles. The same test fails against
  the published dev.10 source before invoking the recursive callback chain.
- Add an opt-in long-running SNMP hardware soak with uptime and connection checks.
  Preserve all custom controls and configuration; this remains a beta candidate.

### 0.1.31-Mattboxx-1.10-dev.10 — preserve admin access and legacy AP rules

- Reserve both the running Web UI TCP listener and its next-boot configured
  port until restart. Saving a new web port cannot expose the still-active
  listener to AP-side or LAN-to-Tailnet DNAT rules.
- Put web-port conflict checking and NVS persistence in the same configuration
  transaction as both forwarding tables. Reject the exit-mode PeerAPI listener
  as an admin port too. Preserve the old port and report failure if saving fails.
- Do not install legacy TCP forwarding records over either admin listener.
  Keep their saved records; report a Tailnet listener conflict instead of
  replacing the management service.
- Validate JSON type, whole-number range and bounds before converting a web
  port to an integer. Reject null, strings, fractions and oversized numbers
  without modifying settings.
- Compact occupied legacy AP forwarding slots on load. Validate active flags,
  protocols, ports, bounded labels and duplicate listeners; ignore inconsistent
  tables without deleting NVS. Reject nonterminated labels on save.
- Add actual-C/cJSON request and persistence regressions, plus pthread-backed
  AP/web/Tailnet save ordering tests and live-listener installation checks.
  Preserve dev.9 packet handling and all earlier custom features. This is a
  development candidate; no stable/beta release or device validation is implied.

### 0.1.31-Mattboxx-1.10-dev.9 — reliable receive-DNAT packet handling

- Normalize fragmented TCP/UDP datagrams before the pinned ESP-IDF SDK applies
  receive DNAT. Enforce the installed listener policy on the complete datagram,
  rather than treating a later fragment's payload as a transport header.
- Add a private bounded reassembly pool keyed by input interface, protocol,
  source, destination and identification. Keep local-service/native reassembly
  separate; expire incomplete datagrams and reject overlapping or invalid pieces.
- Expire the private pool with allocation-free packet-time checks and a
  best-effort callback from the existing manager. A full callback queue or memory
  shortage cannot require a new per-packet timer or assert during its allocation.
- Validate minimum transport header lengths and coalesce split headers before
  the SDK reads or rewrites them. If memory is insufficient, release the packet
  without handing an incomplete header to NAPT. Preserve legitimate small first
  fragments, out-of-order arrival and fragmented TCP/UDP payloads.
- Enable IPv4 reassembly in the canonical build configuration. Reject builds
  using old generated configurations with reassembly disabled. Fragmented IPv4
  option headers remain unsupported, consistent with the pinned native reassembler.
- Add actual pinned lwIP/NAPT/pbuf regressions using synthetic interfaces, plus
  isolation, expiry, overlap and capacity tests for the private pool. Run the
  memory-instrumented suite in CI alongside the existing fork regressions.
- Preserve AP forwarding, LAN-to-Tailnet forwarding, MQTT/Home Assistant, ntfy,
  WOL, remote updates and existing saved settings. This development candidate
  is not a hardware validation or a new stable/beta release.

### 0.1.31-Mattboxx-1.10-dev.8 — serialize forwarding configuration transactions

- Serialize AP-side and LAN-to-Tailnet conflict checks, NVS writes/commits and
  in-memory publication with one static configuration mutex. Two simultaneous
  saves can no longer commit in one order and publish in the opposite order,
  or both reserve the same protocol/listen port across the independent tables.
- Keep a Tailnet ON/OFF command's read-modify-save operation in that same
  transaction, so simultaneous commands for separate rules preserve both changes.
- Snapshot both forwarding tables together for TCP/IP installation, rather than
  combining tables from opposite sides of a configuration publication. Release
  the configuration mutex before queueing a TCP/IP callback or mutating lwIP;
  retain the separate, immutable installed packet policy introduced in dev.7.
- Add pthread-backed actual-C concurrency regressions with a deliberately
  suspended NVS completion. Reproduce persistence/publication disagreement,
  lost ON/OFF changes and AP/Tailnet double reservations before fixing them;
  also check an installation racing a pending save. Run with ASan/UBSan in CI.
- Preserve NVS record layouts, existing rules, AP-independent Tailnet forwarding
  and all previous fork features. These software checks are not a device test,
  fragment-forwarding certification or a new stable/beta release.

### 0.1.31-Mattboxx-1.10-dev.7 — enforce forwarding policy at IPv4 processing time

- Move Tailnet listener enforcement from early Wi-Fi/WireGuard input callbacks
  to the TCP/IP core's IPv4 input, before the SDK performs receive DNAT. A packet
  queued before a rule is activated is checked against the installed policy
  when processed, not against a now-obsolete receive-time decision.
- Install NAT bindings and their source/interface restrictions from the same
  immutable table snapshot. Configuration/resolution tasks cannot change live
  permissions or the NAT response classification while old bindings remain.
- Associate install completion with its configuration generation and resolved
  destination; an obsolete callback cannot mark a newly saved rule as active.
- Preserve local AP DNS/services when AP NAPT is enabled, where the SDK does
  not apply receive DNAT. Keep Tailnet listeners restricted to the STA uplink
  when receive DNAT is eligible on another interface.
- Keep early ACL/counter/TTL/MSS hooks and the original queued input chains.
  Apply Tailnet-specific authorization once, on the core, and free denied
  packets without entering the SDK's IPv4/NAT processing.
- Add an actual-C core-wrapper/queue regression, reproducing the activation
  timing failure first. Cover saved-versus-installed policy, obsolete callback
  status, denied packet ownership, accepted return values, WG restriction and
  AP DNS behavior with NAPT ON/OFF. Retain existing packet, NVS and API tests.
- Preserve dev.6 and earlier fork features; no hardware/fragment-forwarding
  certification or new stable release is implied by these software checks.

### 0.1.31-Mattboxx-1.10-dev.6 — Tailnet forwarding policy and saved-rule validation

- Apply LAN-to-Tailnet listener filtering only to packets addressed to the
  receiving interface, matching the pinned SDK's receive-side DNAT condition.
  Same-numbered services on routed LAN/AP/Tailnet hosts remain independent.
- Inspect bounded header copies across pbuf chains instead of unaligned raw
  pointers into the first segment; preserve source-CIDR and installed-state
  checks and fail closed on an invalid stored prefix before any bit shift.
- Validate stored rule flags, protocols, ports, bounded labels/destinations,
  normalized source CIDRs, Tailnet literal destinations and duplicate listeners.
  Compact occupied slots; ignore an inconsistent whole table without deleting
  its NVS record or automatically broadening its source policy.
- Use a static rule mutex, removing the old unchecked heap-allocation path.
  Log failure to create the forwarding manager instead of silently ignoring it.
- Require an explicit JSON boolean for `enabled`; reject mistyped or omitted
  values instead of treating a string such as `"false"` as ON. Reject oversized
  destinations/labels before truncation and return HTTP 500 for storage errors.
- Add actual-C packet, NVS and HTTP/cJSON regressions. Reproduce destination
  interference, missing occupied slots and implicit enablement before fixing
  them; cover 53 pbuf splits, all valid prefix widths, 50,000 malformed packets,
  corrupted saved rules, failed writes, ON/OFF and HTTP/auth error handling.
- Preserve dev.5 and earlier fork features. This software-tested candidate is
  not a new stable release or hardware/fragment-forwarding certification.

### 0.1.31-Mattboxx-1.10-dev.5 — network hook and forwarding persistence fixes

- Identify the WireGuard input interface by its pinned driver's `wg` name
  as well as its Tailnet address. Never hook a CGNAT Wi-Fi, Ethernet or AP
  interface as a raw-IP tunnel; preserve the physical input/ACL chain.
- Keep the AP-side forwarding table unchanged until its NVS write and commit
  succeed. Failed saves cannot show or later install unpersisted rules.
- Publish and snapshot the AP table with a short cross-core critical section,
  without holding it across NVS, Tailnet resolution or lwIP operations.
- Remove stale AP/Tailnet bindings and clear installed status on a refresh
  with no STA address; restore the saved mappings when the uplink returns.
- Add actual-C regressions for delayed tunnel discovery on CGNAT uplinks,
  idempotence, input/drop chaining, NVS open/write/commit failures, in-flight
  rule visibility, subsequent refresh, port conflicts and uplink loss/recovery.
  Both new regressions reproduced failures before their fixes. Run with
  ASan/UBSan in CI; this candidate has not been flashed or hardware-certified.
- Retain all dev.4 update, ntfy privacy/transport and existing fork features.

### 0.1.31-Mattboxx-1.10-dev.4 — opt-in fork updates and ntfy transport/state hardening

- Disable Install latest update after a successful check finds no newer
  compatible release; re-enable it when an update is found. Preserve one-click
  initial installs and reject incomplete/invalid update-status responses.
- Prevent ntfy redirects from replaying bearer tokens, private notification
  bodies or command requests to another origin or downgrading HTTPS. Use the
  final ntfy server URL; redirect responses fail without executing commands.
- Reject ntfy token header-control characters and stop before network access
  if the Authorization header cannot be allocated. Anonymous topics still work.
- Discard obsolete ntfy poll replies after settings changes, including a
  disable/re-enable cycle, and recheck the offline-only policy before dispatch.
- Persist ntfy settings and their endpoint-bound command cursor in one validated
  NVS record; migrate legacy settings automatically and fail closed on corruption.
- Reject missing/unsafe/oversized command IDs and defer command execution when
  its replay cursor cannot persist. Keep encrypted token backup/restore working
  with the authoritative configuration; report storage failures as HTTP 500.
- Add actual-C settings-change, cursor-write failure, state reload and migration
  regressions. Commands already accepted may finish; this is not WOL cancellation.
- Fix ntfy command starvation when cached responses exceed 8 KiB: read complete
  JSON events progressively into a fixed heap batch and resume at its durable ID.
  Large notifications and metadata no longer require whole-frame allocation.
- Validate JSON nonrecursively with bounded nesting, UTF-8/Unicode escapes,
  duplicate-field and embedded-NUL rejection. Preserve command edge trimming;
  reject oversized commands while still advancing past their notification IDs.
- Add 200-command multi-poll replay, fragmented/large-frame/HTTP failure tests
  and 100,000 parser mutations compared with cJSON; run the parser with sanitizers.
- Remove local log reads/uploads from ntfy outage alerts, independently of the
  private-info setting. Alerts now contain a connectivity warning only. Keep
  local diagnostics and explicitly requested info/WOL responses available.
- Make the alert builder allocation-free and test that a synthetic private log
  marker is never read or published; correct the UI hint to match this policy.
- Default-OFF periodic GitHub checks, automatic install, stable/beta channels
  and optional device-local-time hourly window, with graphical System switches.
- Manual Check now and Install latest update perform asynchronous GitHub
  checks/downloads even when periodic checks are OFF. Local upload remains.
- Select only newer compatible Mattboxx releases, excluding drafts, upstream
  builds, unsupported assets, missing SHA-256 and excessive image sizes.
- Validate HTTPS certificates and redirect hosts, image chip/project/version,
  exact download length, SHA-256 and OTA image before committing the boot slot.
- Share exclusive flash-writer ownership between local and remote OTA. Abort
  failed writes; preserve settings and the running image; reboot only on success.
- Require a password-backed session for update policy/actions; expose diagnostic
  status in MQTT/Home Assistant and ntfy info without remote install commands.
- Keep old poller keys inert. Save new policy atomically under a separate NVS
  key; backup snapshots cannot silently activate unattended updates on restore.
- Add actual-C downloader failure/selection tests, sanitizer CI and UI scenarios.
  No board has been flashed or declared stable as part of this implementation.

### 0.1.31-Mattboxx-1.9-dev — upstream alignment

- Integrate published upstream v0.1.30 and v0.1.31, without importing later
  unreleased main-branch commits or removing Mattboxx features.
- Preserve known tailnet peer /32 priority on CGNAT uplinks while keeping
  non-peer local destinations, DNS resolvers and DHCP servers on the uplink.
- Serialize route supervision with the VPN lifecycle and execute netif/default
  and accepted-route publication in the TCP/IP task; retain cross-core snapshots.
- Port microlink's bounded netcheck shutdown, complete-stop cleanup and
  PSRAM-backed received IPv4 tunnel packet queue.
- Add separate exit-node DNS PeerAPI with GET/POST DNS wire messages, UDP-first
  resolver forwarding, TCP fallback and advertised Hostinfo services.
- Require a known peer and the local tunnel address for DNS; no public resolver
  fallback. Check registration failures and advertise only a running listener.
- Preserve custom Web UI ports; DNS uses 41181 when administration uses 41180.
  Reject new TCP forwarding rules conflicting with the active DNS port.
- Add exit-server/DNS runtime status to Tailscale settings, MQTT/HA and ntfy info.
  Keep saved exit policy separate from the running boot's NAT policy.
- Correct CGNAT NAT handling: only actual tunnel TCP egress skips translation;
  local CGNAT LAN egress honors subnet SNAT and exit-server masquerading.
- Increase the socket budget from 26 to 31; preserve the 1.8 ntfy stack fix.
- Add actual-C CGNAT/NAT and DNS authorization/parser tests, 50,000 decoder
  mutations, UI status tests and fixed-baseline feature-preservation guards.
- Build/test details and hardware limitations: [integration record](docs/upstream/UPSTREAM-0.1.31.md).

## [0.1.29-Mattboxx-1.8] — 2026-10-04

### Fixed

- ntfy HTTPS command reception reboot loop (`vApplicationStackOverflowHook`):
  separate no-inline worker/report/poll frames, heap-backed alert log buffer,
  12 KiB worker stack, checked task creation and minimum-stack diagnostics.
- Failed `info` publications now increment command errors instead of success.
  Oversized ntfy responses are rejected rather than partially assembled.
- Mutex-protected ntfy status and independent alert-result accounting.
- Panic popup points to the pre-crash log card in Diagnostics.

### Tests

- Exact-ELF frame budgets detect the old 1.7 regression; actual-C callback,
  command accounting, alert allocation/failure tests run with sanitizers in CI.
- Opt-in HTTPS/info hardware soak without logging private payloads.
- Coverage, limitations and downloads: [release record](docs/releases/RELEASE-1.8.md).

## [0.1.19-Mattboxx-1.4] — 2026-09-05

### Added

- Optional **exit-node advertising** publishes the standard IPv4 and IPv6
  default routes, automatically masquerades IPv4 Internet egress, requires
  normal Tailscale admin approval, and is exposed in the web UI, MQTT/Home
  Assistant and `ntfy info`.
- Exit-node server and client modes are mutually exclusive in the UI, API,
  MQTT control path and boot-time configuration recovery, preventing a
  tunnel routing loop.

### Fixed

- CPU load no longer remains at 0% on dual-core ESP32-S3 boards. Runtime
  statistics now compare both idle tasks with the aggregate capacity of both
  cores and tolerate tasks appearing while a sample is collected.

## [0.1.19-Mattboxx-1.3] — 2026-09-05

### Security

- Rate-limit old-password verification on the password-change endpoint even
  when the ordinary web login gate is disabled, closing an online guessing
  path for operators who intentionally expose the rest of the UI.
- Wipe plaintext password request buffers after first-time setup, password
  changes and remote-console authentication.
- Reject credentials and control characters embedded in MQTT/ntfy URLs so a
  password or token cannot be exposed later through URI diagnostics or logs.
- Scan every tracked file in the sensitive-data workflow, closing the
  multi-commit-push blind spot of checking only `HEAD~1`.

### Documentation

- Reworked the project landing page around its three gateway modes, complete
  Mattboxx feature matrix, privacy improvements and toolchain-free download.
- Renamed and retagged the GitHub project for clearer ESP32/Tailscale gateway
  discovery while retaining prominent upstream credit.

## [0.1.19-Mattboxx-1.2] — 2026-09-04

### Added

- A dedicated **LAN → Tailnet Port Forwarding** table exposes individual TCP
  or UDP services from a Tailnet peer on the ESP32 uplink address. It is
  independent of the ESP access point, supports Tailscale IPv4 and MagicDNS
  peer names, requires an allowed-source CIDR, and reports rule state/counters
  through the web UI, MQTT/Home Assistant and `ntfy info`.
- The web UI TCP port is configurable under System. Saves reject collisions
  with either forwarding table before changing any settings.
- `ntfy info` always lists saved WOL device names; MAC addresses remain behind
  the optional private-details switch.

### Fixed

- LAN → Tailnet rules no longer fail with `incomplete rule` when browser
  number inputs arrive as JSON strings. The browser now emits integer ports
  and the API also accepts strictly numeric strings for compatibility.
- Disabling the web password gate no longer dims the entire Web session card;
  the session-timeout controls remain readable and usable.
- The LAN → Tailnet regression test now uses the public API field name.
- Port-map startup logs now report the number of mappings actually installed
  instead of subtracting configured/disabled entries.

### Changed

- Normal browser login now uses a one-time PBKDF2/HMAC challenge. The costly
  password derivation runs in the browser and the ESP verifies the proof in
  about a network round trip. Plaintext login is accepted only for migrating
  legacy verifier records; modern records require the non-blocking proof path.
- Plain-HTTP login uses a specialised allocation-light PBKDF2-HMAC-SHA256
  fallback instead of SJCL's generic bit arrays. It keeps all 60,000 rounds
  while reducing the measured browser-side derivation from seconds to tens of
  milliseconds on a typical desktop.
- The web server now reserves socket capacity for DERP, ntfy, MQTT and DNS
  instead of allowing idle browser connections to exhaust the global lwIP
  descriptor table.
- The dashboard retries its first status read after login, avoiding a false
  `Unreachable` badge when the browser races a just-closed login connection.
- WiFi modem sleep is disabled and the socket pool is raised from 10 to 16
  for lower forwarding latency and reliable concurrent UI/MQTT/ntfy traffic.

## [0.1.19-Mattboxx-1.1] — 2026-09-04

### Fixed

- **Repeated web-UI unlocks no longer rerun the full password KDF.** The first
  successful login after boot still verifies the NVS record with 60,000-round
  PBKDF2-HMAC-SHA256. It then seeds a salted, RAM-only exact-match cache so
  later correct unlocks after an idle timeout return promptly. Cache misses
  still take the PBKDF2 path, and changing or clearing the password invalidates
  the cache.

## [0.1.19] — 2026-08-15

Stable release. Promotes the 0.1.19-beta1 DERP-liveness work to a stable
build after an eight-day beta bake; **no functional changes versus
0.1.19-beta1** (the only delta is the version string).

Bake evidence: the reference device ran 168 hours without a single reboot
or crash, during which the new control-plane map-stream watchdog caught and
self-healed **eight** silently dead map sessions — roughly one per day, each
one an outage that earlier firmware would have ridden out as a wedged
control plane until someone power-cycled the board. A second device on a
different continent ran the same build with no faults reported.

## [0.1.19-beta1] — 2026-08-07

**Beta pre-release** — DERP relay liveness. Ports the esphome-tailscale
v0.5.5 fix bundle and the HTTP/2 reassembly series into the microlink
submodule (reported and analyzed by timmills in esphome-tailscale#31/#32/#33,
bench-verified there), plus two earlier fixes those trees had and ours
didn't.

### Fixed

- **A dead DERP relay connection now recovers on its own.** Previously 3
  failed connect attempts parked the relay task forever with nothing left to
  re-arm it — the device stayed "connected" while relay-only peers could
  never reach it again. Now: endless exponential backoff (5 s → 60 s cap),
  a 90 s RX-liveness watchdog on a "connected" relay, and every connect
  failure path tears the TLS context down completely (each leaked ~17 KB
  before, eventually killing all later handshakes). (microlink submodule.)
- **ACL revocation reaches the device.** A full `Peers` list in a
  MapResponse is now authoritative — table entries omitted from it are
  swept, and peer removal also drops the NVS boot-cache entry, so revoked
  peers stay gone across reboots instead of resurrecting.
- **Large MapResponses no longer corrupt the long-poll stream.** HTTP/2
  frames that span a read boundary are reassembled instead of dropped
  (a big netmap deterministically desynced the stream parser).
- **Control-plane map-stream watchdog** (silent mapSession death behind a
  live HTTP/2 front end → automatic re-register within ~5 min) and the
  register-after-stream-read ordering fix — catch-up ports of
  esphome-tailscale v0.5.4/v0.5.2 fixes that predate this repo's submodule
  pin.
- `DISCO decrypt failed` now names the claimed sender and arrival path.

### Added

- **Per-cause reconnect counters in telemetry** (`rcs`/`rct`/`rcd`/`rcr`):
  map-stream watchdog fires, coord transport deaths, DERP RX-watchdog
  fires, and failed DERP connect attempts — so the fleet can distinguish
  watchdog saves from ordinary transport flaps (a single combined connect
  count overcounts).

### Known limitation

- The opt-in netcheck home-DERP override (`tailscale_netcheck_override`,
  default OFF) still announces the *configured* region in
  `NetInfo.PreferredDERP` while connecting to the measured one — peers
  would dial the announced region. Leave the override OFF (the default)
  until the announce-before-move rework (esphome-tailscale#36) lands
  upstream and gets ported.

## [0.1.18] — 2026-08-06

Stable release. Promotes the 0.1.18-beta1 changes (end-to-end Headscale
support, netmap via the streaming long-poll, discoverable first-boot AP) to a
stable build after a five-week beta bake with no regressions reported; no
functional changes versus 0.1.18-beta1. Also folds in the GCC 14 build fix
(#10): the false-positive `-Wmaybe-uninitialized` in ESP-IDF's
`esp_driver_i2c` is downgraded to non-fatal for that one component, so fresh
builds succeed on hosts whose toolchain trips it.

## [0.1.18-beta1] — 2026-07-03

### Added

- **Headscale support works end-to-end.** (#7) The login-server field now
  accepts `host`, `host:port`, `http://host[:port]` and `https://host[:port]`
  (TLS via the ESP-IDF public-CA bundle — Let's Encrypt works, self-signed
  does not), and the device fetches the control plane's Noise public key from
  `/key?v=88` instead of assuming the hosted-Tailscale key, so the ts2021
  machine-key handshake succeeds against Headscale. Validated live against
  Headscale v0.28.0 over both plain HTTP (`http://host:8080`) and HTTPS
  behind a Let's Encrypt proxy; the hosted-Tailscale path re-validated over
  both plain TCP and `https://controlplane.tailscale.com`. (microlink
  submodule; ports esphome-tailscale `5ecc5ee` + `9be7d81`.)

### Fixed

- **Netmap arrives via the streaming long-poll (Headscale ≥ 0.26).**
  Headscale only delivers the full netmap on a streaming map request — the
  old one-shot fetch got an empty response and reconnect-looped ("Empty
  MapResponse"). The initial netmap is now consumed from the long-poll
  stream; the hosted-Tailscale flow is unchanged.
- **First-boot AP is discoverable.** (#9) Default SSID renamed `myssid` →
  `ESP32-TSR-Setup`, the README now documents the default credentials and
  `http://192.168.4.1`, and boot prints the AP name + web-UI URL on serial
  at the default log level.

## [0.1.17] — 2026-06-11

Stable release. Promotes the 0.1.16 fixes (exit-node TAI64N handshake timestamps,
DNS-relay task-stack hardening, OTA beta-channel JSON buffer) to a stable build;
no functional changes versus 0.1.16.

## [0.1.16] — 2026-06-11

This release folds in the fixes that had only been serial-flashed since 0.1.12
(0.1.13–0.1.15 were test builds, never published).

### Fixed

- **Exit node now establishes itself reliably (WireGuard handshake timestamps).**
  The handshake's TAI64N timestamp is now sampled from the SNTP wall clock on every
  emit, instead of a per-boot counter that could fall behind the value a peer had
  already stored and get every initiation silently dropped as a replay. The ESP now
  brings up an exit-node tunnel on its own and self-heals across reboots, so AP
  clients keep their internet through the exit node. (microlink submodule.)
- **DNS relay no longer crash-loops at boot under verbose logging.** The relay
  listener/worker task stacks were enlarged (to 8 KB) so enabling INFO-level SD
  recording at boot can no longer overflow them into a panic loop.
- **Firmware-update check on the beta channel no longer fails to parse.** The
  `/releases` JSON the beta channel scans had grown past the 32 KB download buffer
  and was being truncated, so "Check now" reported `parse failed (no firmware.bin
  asset?)` even though every release ships the asset. The buffer is now 128 KB.

## [0.1.9] — 2026-06-04

### Added

- **Source-NAT advertised routes** — an opt-in toggle (Tailscale settings, off by
  default) that masquerades tunnel→LAN forwarded traffic to this device's uplink
  IP, the way Tailscale's `--snat-subnet-routes` does. With it on, advertising the
  uplink subnet makes that LAN reachable from the tailnet out of the box (the
  upstream router no longer needs a route back to the tailnet). Enabling it offers
  to add the live uplink subnet to the advertised routes.
- **Subnet prefix in the Status cards** — the Uplink and Access Point cards now
  show the address with its CIDR prefix (e.g. `192.168.4.1/24`, `192.168.32.1/24`).
- **Factory-reset dialog recommends a backup** — the confirmation now highlights
  that you should download an encrypted config backup first, with a one-click
  "Back up first" link into the backup flow.
- **Project logo in the header** — the web UI nav brand icon now uses an inline
  chip + WiFi mark (crisp vector, stays sharp at small sizes) instead of the
  generic placeholder icon.
- **Mascot in the Support card** — a small hand-drawn mascot next to the
  "Buy me a coffee" button, centred with it.

### Changed

- **OTA version compare is pre-release-aware** — the updater now follows SemVer
  pre-release precedence (`0.1.9-beta1 < 0.1.9-beta2 < … < 0.1.9`), so a device on
  one beta is offered the next beta and the final stable release supersedes every
  beta of that version. Beta builds carry the pre-release tag in their version
  string. Previously the suffix was ignored, so successive betas of the same
  `x.y.z` were never offered.

## [0.1.8] — 2026-06-03

### Added

- **OTA beta channel** — an opt-in toggle (System → Firmware update) that makes
  the updater also offer GitHub **pre-releases** (highest semver wins), so test
  devices can pull beta builds before they go stable. Off by default, so
  production devices keep tracking only stable releases (`/releases/latest`).
  Promote a beta by publishing it as a full (non-pre-release) release.

## [0.1.7] — 2026-06-03

Reliability-focused early-access update: over-the-air updates are now
dependable, crash reports are actionable, and the Tailscale client (microlink)
is consolidated. No breaking changes — settings and tailnet identity are
preserved across the update.

### Fixed

- **OTA updates are now durable** — the running image marks itself valid after a
  healthy boot, so the bootloader rollback no longer reverts a fresh update on
  the next reboot.
- **OTA downloads from GitHub Releases succeed** — the updater's HTTP buffer was
  too small to hold the release-asset redirect header (it failed with
  `ESP_FAIL`).
- **A failed OTA no longer crashes the device** — the install path used to panic
  and reboot on any download error (risking a loop with auto-install enabled); it
  now surfaces the error and keeps running.
- **Crash signatures are debuggable** — panic reports captured only the generic
  `abort()` frames; they now record the backtrace through to the real fault
  (Diagnostics → Reset history, and telemetry).

### Changed

- **AP channel is read-only**, auto-following the uplink channel (single radio).
  Removed the non-functional manual channel control and the dead "Disable web
  interface" placeholder.
- **microlink** consolidated onto a single maintained line.
- **Telemetry hardened** — the anonymous device hash now carries an integrity
  check so the collector can drop spoofed/garbage events; the collector keeps
  only coarse country/region and never stores a raw IP.

### Known limitations

- **Headscale does not currently work** — the ts2021 control-plane Noise
  handshake fails (tracked in
  [#7](https://github.com/Csontikka/esp32-tailscale-subnet-router/issues/7));
  supersedes the "untested" note in 0.1.0. Hosted Tailscale is unaffected.
- Carried over from 0.1.0: single 2.4 GHz radio (channel realign after a roam),
  MCU-class throughput, tailnet lock unsupported.

## [0.1.0] — 2026-05-31

First public early-access release. The firmware turns one ESP32-S3 into
a WiFi NAT router and a Tailscale subnet router, configured entirely
from a built-in web UI.

### Added

- **Dual role**: simultaneous WiFi STA uplink + AP (NAPT, DHCP, DNS
  forwarder) + Tailscale subnet router.
- **Tailscale stack** via [microlink](https://github.com/Csontikka/microlink):
  DISCO discovery, direct paths with DERP relay fallback, NAT traversal,
  exit-node client and gateway, DERP-aware automatic MTU.
- **Exit-node aware routing** with fail-closed behaviour, and DERP
  re-handshake on the WireGuard data plane so an exit-node session
  survives a direct↔DERP transition.
- **ACL firewall**: four hook points (Internet↔ESP, Clients↔ESP),
  first-match-wins rules by protocol / CIDR / port / action, per-rule
  hit counters.
- **DNS forwarder** for AP clients with a PSRAM-backed response cache,
  worker pool, and cache stats.
- **Diagnostics**: on-device ping, traceroute, route-explain, a 1 MB
  download/upload speed test (cancellable), live WiFi scan, and a
  microSD "flight recorder" for control-plane stalls.
- **DHCP**: reservations, live lease table with per-client signal, MAC
  denylist; **port forwarding**.
- **Web UI**: responsive single-page admin served from the device —
  first-run password setup, WiFi join, tailnet enrolment, firewall,
  diagnostics, system.
- **Operations**: encrypted config backup/restore, OTA updates, per-sink
  (console + SD) log levels with an INFO ceiling, pre-crash log capture,
  auto AP-channel realign on STA roam.
- **Anonymous telemetry** (on by default, one-toggle opt-out): daily
  salted one-way device hash + boot/flash counters + reboot/crash cause +
  firmware/chip/uptime; no SSIDs/IPs/MACs/tailnet/peers. Fully inspectable
  in `main/telemetry.c`.
- **Project hardening**: SECURITY policy, CodeQL (C/C++ + Python),
  Dependabot, secret scanning, and a custom Sensitive Data Check.

### Known limitations

- Single 2.4 GHz radio shared by STA and AP (channel realign needed
  after an upstream roam).
- MCU-class throughput (a few Mbit/s through the tunnel).
- **Headscale is untested**; only hosted Tailscale has been validated.
- Tailnet lock is unsupported.

[Unreleased]: https://github.com/Csontikka/esp32-tailscale-subnet-router/compare/v0.1.9...HEAD
[0.1.9]: https://github.com/Csontikka/esp32-tailscale-subnet-router/releases/tag/v0.1.9
[0.1.8]: https://github.com/Csontikka/esp32-tailscale-subnet-router/releases/tag/v0.1.8
[0.1.7]: https://github.com/Csontikka/esp32-tailscale-subnet-router/releases/tag/v0.1.7
[0.1.0]: https://github.com/Csontikka/esp32-tailscale-subnet-router/releases/tag/v0.1.0
