# Experimental: ESP32-P4 (Waveshare ESP32-P4-Nano)

> **And137 fork. Not tested on hardware yet.** The image builds and its
> settings match the board's published pinout, but nobody has run it on an
> ESP32-P4 so far. Reports are welcome: does it boot, does Wi-Fi come up, and
> does the tunnel connect.

Polish summary: [Po polsku](#po-polsku).

## The board

The Waveshare ESP32-P4-Nano:

| Part | Detail | Used by the gateway as |
| --- | --- | --- |
| ESP32-P4NRW32 | dual-core RISC-V, up to 400 MHz, 32 MB PSRAM in the package | main processor |
| 16 MB flash | | standard 8 MB layout (two 3.5 MB app slots) |
| ESP32-C6-MINI-1 on SDIO | Wi-Fi 6, 2.4 GHz | Wi-Fi uplink and access point |
| IP101GRI PHY, RJ45, optional PoE | 100 Mbit/s | wired uplink |
| USB-C (UART) | | flashing and console |
| USB-A / USB OTG | | optional USB Ethernet / cellular uplink (as on the S3) |

The ESP32-P4 has no radio of its own. All Wi-Fi traffic runs over SDIO to
the ESP32-C6, which runs Espressif's ESP-Hosted slave firmware. On the
P4 side the gateway uses `esp_wifi_remote` with ESP-Hosted 2.13, so the rest
of the code sees the usual ESP-IDF Wi-Fi API.

## Two images, one per chip revision

ESP32-P4 chips exist in revision **v1.x** (older boards) and **v3.x**
(newer boards). An image for one line does not start on the other. Check
the chip first:

```sh
esptool --chip esp32p4 -p <PORT> chip-id
```

Look for `Chip is ESP32-P4 (revision v1.0)` or `(revision v3.1)`.

| Chip revision | Files |
| --- | --- |
| v3.x | `firmware-p4.bin`, `bootloader-p4.bin`, `partitions-p4.bin`, `factory-16MB-p4.bin` |
| v1.x | `firmware-p4v1.bin`, `bootloader-p4v1.bin`, `partitions-p4v1.bin`, `factory-16MB-p4v1.bin` |

Both use the shared `ota_data_initial.bin`. Never put ESP32-S3 files on a P4
or P4 files on an S3; esptool and the bootloader refuse them anyway.

## Flashing

Connect the USB-C port marked UART. If no port appears, hold BOOT while
pressing RESET.

```sh
# new board; erases everything
esptool --chip esp32p4 -p <PORT> erase-flash
esptool --chip esp32p4 -p <PORT> --baud 460800 write-flash 0x0 factory-16MB-p4.bin     # v1.x: factory-16MB-p4v1.bin

# update keeping settings (v3.x shown; the bootloader is at 0x2000 on the P4, not 0x0)
esptool --chip esp32p4 -p <PORT> --baud 460800 write-flash \
  0x2000 bootloader-p4.bin 0x8000 partitions-p4.bin 0x19000 ota_data_initial.bin 0x20000 firmware-p4.bin
```

Then set it up as any other gateway: join `RecoveryGateway-Setup-XXXX`, open
http://192.168.4.1/ and enter the setup code from the console (115200 baud on
the UART port).

Online updates (System → Firmware) look only for the asset that matches the
running image (`firmware-p4.bin` or `firmware-p4v1.bin`). Before writing an
image, the updater also checks that it was built for an ESP32-P4 and for
this chip's revision.

## Wired Ethernet

The built-in port can be the uplink instead of, or in addition to, Wi-Fi:

1. Network → Ethernet: turn it on and choose the SPI (W5500) transport. On
   this board that option drives the built-in port. The SPI pin fields are
   ignored.
2. Choose DHCP or a static address, and *Wi-Fi first* or *Ethernet first*.
3. Restart.

Pins (fixed, ESP-IDF's ESP32-P4 defaults): RMII with the PHY's 50 MHz clock on
GPIO50, MDC 31, MDIO 52, TX_EN 49, TXD0/1 34/35, CRS_DV 28, RXD0/1 29/30, PHY
address 1, PHY reset GPIO51. The generic IEEE 802.3 PHY driver handles the
IP101.

With Ethernet as the uplink, the ESP32-C6 can still run the access point for
the Meshtastic nodes.

## Known risks

- **The ESP32-C6 firmware.** Waveshare ships the C6 with an ESP-Hosted slave
  firmware. If its version does not work with ESP-Hosted 2.13 on the P4,
  Wi-Fi does not start: the console shows ESP-Hosted errors, and the web UI is
  reachable only over Ethernet. The C6 then needs a newer ESP-Hosted slave
  firmware (from Espressif's `esp-hosted-mcu` project, target `esp32c6`).
  This fork cannot update the C6 yet.
- **Not available:** the microSD log. Its controller slot carries the
  ESP32-C6 link on this board, so the P4 image never mounts a card.
- **Untested features:** the USB uplinks and the power-save settings.
- **Speed:** the checksum and WireGuard crypto routines that use the S3's
  vector unit are replaced by portable C code. The P4 is faster in general,
  but the Wi-Fi path goes through SDIO.

## Building

The pinned PlatformIO platform (espressif32 7.1.3) cannot build the P4, so the
fork has a script that drives ESP-IDF 6.1 directly:

```sh
tools/build_p4.sh v3      # chip revision v3.x
tools/build_p4.sh v1      # chip revision v1.x
```

It uses an ESP-IDF 6.1 shell when `IDF_PATH` is set. Otherwise it uses the
ESP-IDF 6.1, RISC-V toolchain and Python environment that PlatformIO
installed for the ESP32-S3 build; build `esp32-s3` once first. The release
files land in `<build dir>/release`.

Files: `sdkconfig.defaults.esp32p4` (ESP-IDF applies it after
`sdkconfig.defaults` for this target), `sdkconfig.defaults.esp32p4-rev1`,
`dependencies.lock.esp32p4`, and the ESP32-P4 branches in `main/` (Ethernet in
`eth_uplink.c`, update assets in `ota_validation.h` and `ota_remote.c`).

## Po polsku

- **Płytka:** Waveshare ESP32-P4-Nano (32 MB PSRAM, 16 MB flash, Wi-Fi przez
  ESP32-C6, Ethernet 100 Mbit/s). **Wersja eksperymentalna, jeszcze
  nietestowana na sprzęcie.**
- **Dwa obrazy:** dla układu P4 w rewizji v3.x pliki `-p4`, dla v1.x pliki
  `-p4v1`. Nie są zamienne. Rewizję sprawdzisz poleceniem
  `esptool --chip esp32p4 -p <PORT> chip-id`.
- **Wgrywanie:** port USB-C oznaczony UART, `erase-flash`, potem
  `factory-16MB-p4.bin` (lub `-p4v1`) pod 0x0. Przy aktualizacji z
  zachowaniem ustawień bootloader idzie pod **0x2000**, nie 0x0.
- **Ethernet:** Network → Ethernet, włącz i wybierz SPI (W5500). Na tej
  płytce ta opcja obsługuje wbudowane gniazdo, a pola pinów są pomijane.
  Restart.
- **Największe ryzyko:** fabryczne oprogramowanie ESP32-C6. Jeśli nie
  współpracuje z ESP-Hosted 2.13, Wi-Fi nie wstanie, a panel będzie dostępny
  tylko przez Ethernet.
- **Wyniki testów** mile widziane: czy startuje, czy działa Wi-Fi i czy
  zestawia się tunel.
