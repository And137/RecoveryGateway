# Meshtastic over the Tailnet with two gateways: step-by-step web UI setup

> And137 fork of RecoveryGateway (Mattboxx Edition), from `3.1.0-mr4`. The multicast relay and the routing
> fix used here are not in upstream. Background: [MULTICAST-RELAY.md](MULTICAST-RELAY.md).
> Polish version below / [wersja polska poniżej](#wersja-polska).

This guide explains how to connect Meshtastic nodes on Wi-Fi at two sites into one UDP mesh. The Meshtastic app can also
reach every node over TCP from either site.

- **Gateway A: its own access point.** The nodes join the gateway's Wi-Fi.
- **Gateway B: a client in an existing network.** The gateway and the nodes join the site's Wi-Fi router.


> **This is one example.** The gateways work in other combinations too, for example two gateways with their
> own access points, or two gateways that are both clients of existing Wi-Fi networks, and with up to eleven
> gateways. See [Other combinations](#other-combinations) at the end.

Example addresses; replace them with your own.

```
 Site B: home Wi-Fi router 192.168.1.1, LAN 192.168.1.0/24          Site A: any Internet uplink
 ┌──────────────────────────────────────────┐                      ┌───────────────────────────────────┐
 │ Meshtastic nodes on the home Wi-Fi       │                      │ Meshtastic nodes on A's own Wi-Fi │
 │ Gateway B  192.168.1.109 (STA, uplink)   │◄──── Tailnet ──────► │ Gateway A  AP 192.168.5.1/24      │
 │            tailnet 100.64.0.2            │   relay UDP 4430     │            tailnet 100.64.0.3     │
 └──────────────────────────────────────────┘                      └───────────────────────────────────┘
```

Rules:

- The subnets must not overlap. Site B's LAN, gateway A's AP and site A's uplink LAN must all be different
  (here 192.168.1.0/24, 192.168.5.0/24 and, for example, 192.168.0.0/24).
- Each gateway advertises only its own side's subnet: B the home LAN, A its AP subnet.

## 0. Before you start

1. **Flash both gateways** with the fork firmware: [Releases](../../releases), `factory-8MB.bin` for 8 MB
   boards. Flashing steps are in [MULTICAST-RELAY.md → Flashing](MULTICAST-RELAY.md#flashing).
2. **Create a Tailscale auth key**: admin console → Settings → Keys → *Generate auth key*. Use one key per
   gateway, or a reusable one. To avoid surprise disconnects, turn off *Key expiry* for the gateways'
   machines later.
3. **First boot of each gateway:**
   - join `RecoveryGateway-Setup-XXXX` and open <http://192.168.4.1/>;
   - enter the setup code printed on the USB console;
   - follow the setup: choose the uplink Wi-Fi, set the admin password, and add the auth key when asked.

## 1. Gateway B (client in the home network)

Open B's web UI at its LAN address, here <http://192.168.1.109/>.

1. **Fix B's address.** In the home router, add a DHCP reservation for B's MAC address. The router's
   static routes in step 4 point at this address.
2. **Network → Internet → Uplink networks:** B is connected to the home Wi-Fi (*Currently connected*).
3. **Network → Gateway Wi-Fi → Client WiFi / Tailnet gateway:** B does not need its own AP.
   - Either turn **Enable client access point** off;
   - or give it a subnet used nowhere else (**AP IP address** `192.168.6.1`, **Subnet mask**
     `255.255.255.0`) and leave it unadvertised.
   - **Save.**
4. **Tailscale → Connection:**
   - **Hostname:** for example `gateway-b`.
   - **Auth Key:** if setup did not ask for it.
5. **Tailscale → Connection** (same page, routing switches):
   - **Advertise the AP subnet:** off.
   - **Additional advertised subnet routes:** `192.168.1.0/24`.
   - **Accept peer subnet routes:** on.
   - **Source-NAT advertised routes:** **off**. With it on, the replies to connections opened from the home
     LAN come back from the gateway's address and are dropped, so the Meshtastic app cannot connect.
   - **Advertise this ESP32 as an exit node** and **Enable 4via6 subnet routing:** off.
   - **Save**, then restart B when the page asks.

## 2. Gateway A (own access point)

Open A's web UI on its AP (<http://192.168.5.1/> after step 1), or at its uplink LAN address.

1. **Network → Gateway Wi-Fi → Client WiFi / Tailnet gateway:**
   - **Enable client access point:** on.
   - **AP SSID** and **AP Password:** your own; the nodes will join this network.
   - **AP IP address:** `192.168.5.1`. **Subnet mask:** `255.255.255.0`.
   - **Save.** The clients reconnect and get addresses from the new range.
2. **Tailscale → Connection:** **Hostname**, for example `gateway-a`.
3. **Tailscale → Connection** (same page, routing switches):
   - **Advertise the AP subnet:** **on**.
   - **Additional advertised subnet routes:** empty. Do not advertise the home LAN from A too: two routers
     for the same prefix leave only one of them primary.
   - **Accept peer subnet routes:** **on**.
   - **Source-NAT advertised routes:** off. It does nothing for an AP subnet.
   - **Save**, then restart A.

## 3. Tailscale admin console

1. **Machines:** for each gateway, open *⋯ → Edit route settings* and **approve** its subnet route
   (B: `192.168.1.0/24`, A: `192.168.5.0/24`).
2. Note each gateway's tailnet IPv4 (`100.x.y.z`). The relay needs these addresses.
3. **Access controls:** with the default policy (allow all) there is nothing to do. With your own ACLs,
   allow between the gateways and both subnets at least UDP 4430 (the relay) and the TCP ports you need, for
   example 4403 for the Meshtastic app.

## 4. Home router (site B)

Add static routes to the AP subnets through gateway B:

| Destination | Mask | Gateway |
| --- | --- | --- |
| `192.168.5.0` | `255.255.255.0` | `192.168.1.109` |

Optional: add `100.64.0.0 / 255.192.0.0 → 192.168.1.109` if Tailscale clients (phone, laptop with a 100.x
address) should reach the home LAN.

Use this instead of Source-NAT, not together with it.

A PC with a second connection (wired Ethernet with another default gateway) needs its own route, for example
`route -p add 192.168.5.0 mask 255.255.255.0 192.168.1.1` in an administrator prompt.

## 5. Multicast relay (both gateways)

**Meshtastic → Multicast relay** (Network → Internet until mr13), then **Save**. No restart is needed. A new
gateway can start from the *Meshtastic gateway* choice in its first-boot setup, which fills in the same
settings.

| Field | Gateway B | Gateway A |
| --- | --- | --- |
| Relay multicast between gateways | ☑ | ☑ |
| Local interface | **Uplink (the network this gateway joins)** | **Gateway Wi-Fi (AP)** |
| Peer gateways (first field) | `100.64.0.3` (A) ☑ Meshtastic app (TCP 4403) | `100.64.0.2` (B) ☑ Meshtastic app (TCP 4403) |
| Groups | `224.0.0.69:4403, 239.0.0.69:4403` | `224.0.0.69:4403, 239.0.0.69:4403` |
| Tunnel port | `4430` | `4430` |
| Bridge groups on the same port | ☑ | ☑ |

Notes:

- With more gateways, list **all the others** on every gateway, one per field, up to 10. A datagram from a
  peer is not passed on to other peers.
- The tick *Meshtastic app (TCP 4403)* lets that gateway's side use the app with this gateway's nodes
  through the tunnel. Leave it off for a gateway that should only share the mesh traffic (UDP). Other
  Tailnet devices, such as a phone with the Tailscale app, follow the *Other Tailnet devices* switch (from
  mr13; see [MULTICAST-RELAY.md](MULTICAST-RELAY.md)).
- Both groups are needed because stock Meshtastic and FW+ before Hydra build 38 use `224.0.0.69`, and
  current FW+ uses `239.0.0.69`.

## 6. Meshtastic nodes

In the Meshtastic app, for every node that should take part:

- **Network:** Wi-Fi on.
  - At site B: the home Wi-Fi SSID and password.
  - At site A: gateway A's **AP SSID** and **AP Password**.
- **Network → UDP broadcast** (enabled protocols): **on**.
- **Channels:** the same channel name and key (PSK) on both sides; otherwise the nodes hear each other's
  packets but cannot read them.
- **LoRa:** unchanged.

Notes:

- Over UDP a node passes on only what it transmits or rebroadcasts.
- Packets that arrived over UDP show SNR 0 dB.

## 7. Check that it works

- **Relay:** on both cards the badge shows *Relaying*.
  - The status reads `Relaying on 192.168.1.109` on B and `Relaying on 192.168.5.1` on A.
  - *Sent to peers* and *Received from peers* grow when nodes talk.
- **UDP only, no LoRa:** put two test nodes on different LoRa frequency slots. A traceroute or message
  between them that arrives with SNR 0 dB went through the gateways.
- **App over TCP:** from a phone on the home Wi-Fi, connect the Meshtastic app to a node at site A by its
  address (for example `192.168.5.3`). From a phone on A's AP, connect to a node at site B
  (`192.168.1.x`).
- **Ping:** from the home LAN, ping `192.168.5.1` and a node at `192.168.5.x`.

| Symptom | Likely cause |
| --- | --- |
| Counters stay at 0 on one side | No node there has UDP broadcast on, or the nodes use a group you did not list (224 vs 239), or the wrong *Local interface* |
| *Dropped: unknown peer* grows | That gateway does not list the sender in *Peer gateways*, or uses a LAN address instead of the tailnet one |
| *Sent to peers* grows on one gateway, *Received from peers* stays 0 on the other | The receiver does not list the sender as a peer, or an ACL blocks UDP 4430 |
| Ping works, the app (TCP) does not | Source-NAT on gateway B is on, or a gateway runs firmware older than mr4 |
| Nothing at all reaches site A's subnet | Route not approved in the admin console, *Accept peer subnet routes* off, or the router's static route is missing |
| Only the PC cannot reach the far side | The PC sends that traffic over another connection (see the route in section 4) |

The gateways' own web pages (192.168.5.1 and so on) do not open over TCP from the far side's LAN. Use the
gateway's tailnet address (`http://100.x.y.z/`) from a device running Tailscale, or its local address.


## Other combinations

The steps above are one example: one gateway with its own AP, one as a client of an existing network. The
same pieces work in any mix. Per gateway, decide only **where its nodes are**:

- **Nodes on the gateway's own Wi-Fi.** Set *Local interface* to `Gateway Wi-Fi (AP)` and turn on
  *Advertise the AP subnet*.
- **Nodes on the network the gateway joins.** Set *Local interface* to `Uplink` and add that LAN in
  *Additional advertised subnet routes*. That network's router needs static routes to the other sides
  through this gateway.

Then, on every gateway:

- *Accept peer subnet routes* on;
- *Source-NAT advertised routes* off;
- the same groups and tunnel port;
- all the other gateways in *Peer gateways*;
- the routes approved in the admin console.

| Combination | Relay *Local interface* | Advertise | Router static routes needed |
| --- | --- | --- | --- |
| AP + client (this guide) | A: AP, B: Uplink | A: AP subnet, B: home LAN | at B's site: A's AP subnet → B |
| **AP + AP** | both: AP | each: its AP subnet | none; the uplink networks are only used for Internet access and are not advertised |
| **client + client** | both: Uplink | each: its LAN | at each site: the other site's LAN → the local gateway |
| three to eleven gateways, any mix | per gateway, as above | per gateway, as above | at each client site: every other advertised subnet → the local gateway |

Constraints in every combination:

- **Advertised subnets must not overlap** (two sites both on 192.168.1.0/24 cannot route to each other).
  - Uplink networks that are not advertised may overlap. AP + AP works even when both sites' routers use
    192.168.1.0/24.
  - Two gateways must not advertise the same subnet.
- **One relay interface per gateway.** If a gateway has nodes both on its AP and on its uplink network,
  only the chosen side is relayed. Move those nodes to one side, or use one more gateway.
- **Up to 10 peers per gateway**, so up to eleven gateways in a full mesh (5 and six before mr14). Each
  gateway keeps WireGuard sessions with at most 20 Tailnet devices at once, the other gateways included.
- The Meshtastic app reaches the far side's nodes over TCP when the routes above are in place. A gateway's
  own web page is reachable from the far side only through its tailnet address.

---

## Wersja polska

Przewodnik ten opisuje jak połączy węzły Meshtastic po Wi-Fi w dwóch lokalizacjach w jedną sieć UDP. Aplikacja Meshtastic może
też łączyć się przez TCP z każdym węzłem z obu stron.

- **Bramka A: ma własny AP.** Węzły łączą się z jej Wi-Fi.
- **Bramka B: działa jako klient w istniejącej sieci.** Bramka i węzły łączą się z routerem Wi-Fi w danej
  lokalizacji.


> **To tylko przykład.** Bramki działają też w innych układach, np. dwie bramki z własnymi AP albo dwie
> bramki będące klientami istniejących sieci Wi-Fi, i do jedenastu bramek naraz. Opisuje je sekcja
> [Inne układy](#inne-układy) na końcu.

Adresy jak na schemacie wyżej; zastąp je własnymi.

Zasady:

- Podsieci nie mogą się pokrywać. LAN lokalizacji B, AP bramki A i sieć uplinku w lokalizacji A muszą się
  różnić (tu 192.168.1.0/24, 192.168.5.0/24 i np. 192.168.0.0/24).
- Każda bramka rozgłasza tylko podsieć ze swojej strony: B sieć domową, A podsieć swojego AP.

### 0. Przygotowanie

1. **Wgraj na obie bramki** firmware z forka: `factory-8MB.bin` z [Releases](../../releases). Sposób wgrania
   opisuje [MULTICAST-RELAY.md → Flashing](MULTICAST-RELAY.md#flashing).
2. **Utwórz klucz Tailscale:** panel administracyjny → Settings → Keys → *Generate auth key*. Użyj osobnego
   klucza dla każdej bramki albo jednego wielokrotnego. Później wyłącz bramkom *Key expiry*, żeby nie
   rozłączały się niespodziewanie.
3. **Pierwsze uruchomienie każdej bramki:**
   - połącz się z siecią `RecoveryGateway-Setup-XXXX` i otwórz <http://192.168.4.1/>;
   - wpisz kod z konsoli USB;
   - w kreatorze wybierz Wi-Fi uplinku, ustaw hasło administratora i podaj klucz Tailscale.

### 1. Bramka B (klient w sieci domowej)

Panel otwierasz pod jej adresem w LAN-ie, tu <http://192.168.1.109/>.

1. **Stały adres bramki:** w routerze dodaj rezerwację DHCP dla adresu MAC bramki B. Trasy statyczne z kroku 4
   wskazują na ten adres.
2. **Network → Internet → Uplink networks:** bramka jest połączona z domowym Wi-Fi (*Currently connected*).
3. **Network → Gateway Wi-Fi → Client WiFi / Tailnet gateway:** bramka B nie potrzebuje własnego AP.
   - Wyłącz **Enable client access point**;
   - albo ustaw podsieć nieużywaną nigdzie indziej (**AP IP address** `192.168.6.1`, **Subnet mask**
     `255.255.255.0`) i jej nie rozgłaszaj.
   - **Save.**
4. **Tailscale → Connection:**
   - **Hostname:** np. `gateway-b`.
   - **Auth Key:** jeśli kreator o niego nie zapytał.
5. **Tailscale → Connection** (ta sama strona, przełączniki routingu):
   - **Advertise the AP subnet:** wyłączone.
   - **Additional advertised subnet routes:** `192.168.1.0/24`.
   - **Accept peer subnet routes:** włączone.
   - **Source-NAT advertised routes:** **wyłączone**. Gdy jest włączone, odpowiedzi na połączenia z sieci
     domowej wracają z adresu bramki i są odrzucane, więc aplikacja Meshtastic nie może się połączyć.
   - **Advertise this ESP32 as an exit node** i **Enable 4via6 subnet routing:** wyłączone.
   - **Save**, a potem restart bramki, gdy panel o to poprosi.

### 2. Bramka A (własny AP)

Panel otwierasz z jej AP (<http://192.168.5.1/> po kroku 1) albo pod jej adresem w sieci uplinku.

1. **Network → Gateway Wi-Fi → Client WiFi / Tailnet gateway:**
   - **Enable client access point:** włączone.
   - **AP SSID** i **AP Password:** własne; z tą siecią połączą się węzły.
   - **AP IP address:** `192.168.5.1`. **Subnet mask:** `255.255.255.0`.
   - **Save.** Klienci połączą się ponownie i dostaną adresy z nowej puli.
2. **Tailscale → Connection:** **Hostname**, np. `gateway-a`.
3. **Tailscale → Connection** (ta sama strona, przełączniki routingu):
   - **Advertise the AP subnet:** **włączone**.
   - **Additional advertised subnet routes:** puste. Nie rozgłaszaj sieci domowej także z bramki A: przy
     dwóch routerach dla tej samej podsieci tylko jeden z nich jest główny.
   - **Accept peer subnet routes:** **włączone**.
   - **Source-NAT advertised routes:** wyłączone. Dla podsieci AP nic nie zmienia.
   - **Save**, a potem restart bramki.

### 3. Panel administracyjny Tailscale

1. **Machines:** dla każdej bramki wybierz *⋯ → Edit route settings* i **zatwierdź** jej trasę (B:
   `192.168.1.0/24`, A: `192.168.5.0/24`).
2. Zanotuj adresy tailnet (`100.x.y.z`) obu bramek. Przekaźnik potrzebuje tych adresów.
3. **Access controls:** przy domyślnej polityce (wszystko dozwolone) nic nie trzeba robić. Przy własnych
   regułach ACL dopuść między bramkami i obiema podsieciami co najmniej UDP 4430 (przekaźnik) oraz potrzebne
   porty TCP, np. 4403 dla aplikacji Meshtastic.

### 4. Router domowy (lokalizacja B)

Dodaj trasę statyczną do podsieci AP przez bramkę B:

| Adres docelowy | Maska | Brama |
| --- | --- | --- |
| `192.168.5.0` | `255.255.255.0` | `192.168.1.109` |

Opcjonalnie dodaj `100.64.0.0 / 255.192.0.0 → 192.168.1.109`, jeśli klienci Tailscale (telefon, laptop z
adresem 100.x) mają wchodzić do sieci domowej.

To zamiennik Source-NAT, nie dodatek do niego.

PC z drugim połączeniem (kabel Ethernet z inną bramą domyślną) potrzebuje własnej trasy, np.
`route -p add 192.168.5.0 mask 255.255.255.0 192.168.1.1` w wierszu poleceń administratora.

### 5. Przekaźnik multicast (obie bramki)

**Meshtastic → Multicast relay** (do mr13: Network → Internet), potem **Save**. Restart nie jest potrzebny.
Nowa bramka może zacząć od wyboru *Meshtastic gateway* w pierwszej konfiguracji, który ustawia to samo.

| Pole | Bramka B | Bramka A |
| --- | --- | --- |
| Relay multicast between gateways | ☑ | ☑ |
| Local interface | **Uplink (the network this gateway joins)** | **Gateway Wi-Fi (AP)** |
| Peer gateways (first field) | `100.64.0.3` (A) ☑ Meshtastic app (TCP 4403) | `100.64.0.2` (B) ☑ Meshtastic app (TCP 4403) |
| Groups | `224.0.0.69:4403, 239.0.0.69:4403` | `224.0.0.69:4403, 239.0.0.69:4403` |
| Tunnel port | `4430` | `4430` |
| Bridge groups on the same port | ☑ | ☑ |

Uwagi:

- Przy większej liczbie bramek każda musi mieć na liście **wszystkie pozostałe**, po jednej w polu,
  maksymalnie 10. Pakiet od innej bramki nie jest przekazywany dalej do kolejnych.
- Zaznaczenie *Meshtastic app (TCP 4403)* pozwala stronie tej bramki łączyć się aplikacją przez tunel z
  węzłami tej bramki. Zostaw je puste dla bramki, która ma tylko wymieniać ruch sieci mesh (UDP).
  Pozostałe urządzenia tailnet, np. telefon z aplikacją Tailscale, zależą od przełącznika *Other Tailnet
  devices* (od mr13; zob. [MULTICAST-RELAY.md](MULTICAST-RELAY.md)).
- Obie grupy są potrzebne, bo stockowy Meshtastic i FW+ sprzed Hydra build 38 używają `224.0.0.69`, a
  aktualne FW+ `239.0.0.69`.

### 6. Węzły Meshtastic

W aplikacji Meshtastic, dla każdego węzła, który ma uczestniczyć:

- **Network:** Wi-Fi włączone.
  - W lokalizacji B: SSID i hasło domowego Wi-Fi.
  - W lokalizacji A: **AP SSID** i **AP Password** bramki A.
- **Network → UDP broadcast** (enabled protocols): **włączone**.
- **Kanały:** ta sama nazwa kanału i klucz (PSK) po obu stronach; inaczej węzły odbiorą pakiety, ale ich
  nie odczytają.
- **LoRa:** bez zmian.

Uwagi:

- Przez UDP węzeł przekazuje tylko to, co sam nadaje albo retransmituje.
- Pakiety przyjęte przez UDP mają SNR 0 dB.

### 7. Sprawdzenie

- **Przekaźnik:** na obu kartach plakietka pokazuje *Relaying*.
  - Status to `Relaying on 192.168.1.109` na B i `Relaying on 192.168.5.1` na A.
  - Liczniki *Sent to peers* i *Received from peers* rosną, gdy węzły nadają.
- **Tylko UDP, bez LoRa:** ustaw dwóm węzłom testowym różne sloty częstotliwości LoRa. Traceroute albo
  wiadomość z SNR 0 dB przeszła przez bramki.
- **Aplikacja przez TCP:** z telefonu w domowym Wi-Fi połącz się z węzłem w lokalizacji A po adresie (np.
  `192.168.5.3`). Z telefonu w AP bramki A połącz się z węzłem w lokalizacji B (`192.168.1.x`).
- **Ping:** z sieci domowej pingnij `192.168.5.1` i węzeł `192.168.5.x`.

| Objaw | Prawdopodobna przyczyna |
| --- | --- |
| Liczniki stoją na 0 po jednej stronie | Żaden węzeł nie ma tam UDP broadcast, węzły używają niewpisanej grupy (224 albo 239) albo wybrano zły *Local interface* |
| Rośnie *Dropped: unknown peer* | Bramka nie ma nadawcy w *Peer gateways* albo wpisano adres LAN zamiast tailnet |
| Na jednej bramce rośnie *Sent to peers*, na drugiej *Received from peers* stoi na 0 | Odbiorca nie ma nadawcy na liście albo ACL blokuje UDP 4430 |
| Ping działa, aplikacja (TCP) nie | Włączony Source-NAT na bramce B albo bramka ma firmware starszy niż mr4 |
| Do podsieci lokalizacji A nic nie dociera | Trasa niezatwierdzona w panelu, wyłączone *Accept peer subnet routes* albo brak trasy statycznej w routerze |
| Tylko PC nie ma dostępu na drugą stronę | PC wysyła ten ruch innym połączeniem (trasa z punktu 4) |

Same panele bramek (192.168.5.1 itd.) nie otwierają się przez TCP z sieci po drugiej stronie. Wchodź na nie przez
adres tailnet (`http://100.x.y.z/`) z urządzenia z Tailscale albo z ich sieci lokalnej.


### Inne układy

Kroki powyżej to jeden przykład: jedna bramka z własnym AP, druga jako klient istniejącej sieci. Te same
elementy działają w dowolnym połączeniu. Dla każdej bramki trzeba tylko ustalić, **gdzie są jej węzły**:

- **Węzły w Wi-Fi samej bramki.** *Local interface* ustaw na `Gateway Wi-Fi (AP)` i włącz *Advertise the
  AP subnet*.
- **Węzły w sieci, do której bramka się podłącza.** *Local interface* ustaw na `Uplink`, a ten LAN wpisz w
  *Additional advertised subnet routes*. Router tej sieci potrzebuje tras statycznych do pozostałych stron
  przez tę bramkę.

Dalej na każdej bramce:

- *Accept peer subnet routes* włączone;
- *Source-NAT advertised routes* wyłączone;
- te same grupy i port tunelu;
- wszystkie pozostałe bramki w *Peer gateways*;
- trasy zatwierdzone w panelu administracyjnym.

| Układ | *Local interface* przekaźnika | Rozgłaszane | Trasy statyczne w routerach |
| --- | --- | --- | --- |
| AP + klient (ten przewodnik) | A: AP, B: Uplink | A: podsieć AP, B: sieć domowa | w lokalizacji B: podsieć AP bramki A → B |
| **AP + AP** | obie: AP | każda: swoja podsieć AP | niepotrzebne; sieci uplinku służą tylko do dostępu do internetu i nie są rozgłaszane |
| **klient + klient** | obie: Uplink | każda: swój LAN | w każdej lokalizacji: LAN drugiej strony → lokalna bramka |
| od trzech do jedenastu bramek, dowolnie | dla każdej bramki jak wyżej | dla każdej bramki jak wyżej | w każdej lokalizacji z bramką-klientem: każda inna rozgłaszana podsieć → lokalna bramka |

Ograniczenia w każdym układzie:

- **Rozgłaszane podsieci nie mogą się pokrywać** (dwie lokalizacje z siecią 192.168.1.0/24 nie połączą się
  routingiem).
  - Sieci uplinku, które nie są rozgłaszane, mogą się pokrywać. Układ AP + AP działa nawet wtedy, gdy oba
    routery mają 192.168.1.0/24.
  - Dwie bramki nie mogą rozgłaszać tej samej podsieci.
- **Jeden interfejs przekaźnika na bramkę.** Jeśli bramka ma węzły i w swoim AP, i w sieci uplinku,
  przekazywana jest tylko wybrana strona. Przenieś te węzły na jedną stronę albo dodaj kolejną bramkę.
- **Do 10 innych bramek na liście**, czyli maksymalnie jedenaście bramek połączonych każda z każdą (przed
  mr14: 5 i sześć). Każda bramka utrzymuje sesje WireGuard z najwyżej 20 urządzeniami Tailnet naraz,
  wliczając pozostałe bramki.
- Aplikacja Meshtastic łączy się przez TCP z węzłami po drugiej stronie, gdy są ustawione powyższe trasy.
  Panel bramki jest dostępny z drugiej strony tylko przez jej adres tailnet.
