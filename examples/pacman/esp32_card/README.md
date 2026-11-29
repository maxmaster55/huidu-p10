# pacman_card: ESP32 streams auto-playing Pac-Man to a Huidu HD-W2

The ESP32 joins the card's Wi-Fi AP, discovers it over UDP 6101 and uploads one complete
program file (pixels) per game frame with `hd_client`. The game plays itself (BFS auto-play).
Frame rate is limited by the card (3 round trips per frame; see below), capped at `PM_MAX_FPS`.

## Build / flash
```sh
. ~/.espressif/v6.1/esp-idf/export.sh
cd examples/pacman/esp32_card
idf.py set-target esp32 && idf.py build
idf.py -p /dev/ttyUSB0 flash      # if the stub fails: esptool --no-stub, or -b 115200
```
Self-contained: the huidu C sources and `pacman.c` are compiled from the repo tree.

## Wi-Fi setup (no credentials in the firmware)
Credentials live in NVS. On boot the ESP tries the saved network 3 times; with none saved, or after
3 failures, it runs the prompt on the serial console (115200):
```
Choose network [1] (number or name):     Enter = first HD-* network
Password [Enter = default]:              Enter = card default (never printed)
```
Interactive helper from a PC: `python3 tools/esp_setup.py /dev/ttyUSB0` (password via getpass).

Hold BOOT (GPIO0) for 3 s after the app has started (boot or while running) to clear NVS and re-run
setup. Do not hold it during reset: that puts the ESP32 into download mode.

### Machine commands (one per line, 115200 8N1, end with CR)
| Command | Reply |
|---|---|
| `scan` | `NET <idx> <rssi> <ssid>` per network (HD-* first), then `SCAN DONE <n>` |
| `wifi set <ssid> <password>` (quotes for spaces: `wifi set "my net" "pw"`) | `WIFI JOINING <ssid>`, then `WIFI OK <ip>` or `WIFI FAIL <reason>` (`no_ap`, `auth`, `timeout`, `reasonN`); saved to NVS on OK |
| `wifi clear` | `WIFI CLEARED` |
| `wifi` | clear NVS and run the interactive prompts |
| `status` | `STATUS wifi=<ok\|down> ssid=<..> card=<ip\|none> fps=<..>` |

The password is never printed; typed characters after `wifi set ` are echoed as `*`.

## Log lines to look for
`scan[n] <rssi> dBm '<ssid>'`, `joined '<ssid>' ip ..`, `CARD <ip> model-id .. size WxH firmware '..'`,
`STREAM frames=.. fps=.. tx=.. B/frame rx=.. B/frame` (every 5 s).
