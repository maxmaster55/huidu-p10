# Huidu HD-W2 hardware / firmware notes

Status: static analysis of HD2018 v1.0.35 (`~/re/hd2018/x`) and LedArt 3.18.18.1 (jadx `~/re/ledart/jadx`). No firmware was executed. The user’s card is **HD-W2, silkscreen `W2 V7 1.0 0`** (hardware V7, rev 1.0.0), P10 32×16, 2×HUB12 + 1×HUB08, Wi-Fi only. Chip markings on the store photo are unreadable.

Legend: **VERIFIED** = in the packages or official spec / public RE with a cited source. **INFERRED** = consistent but not proven on this PCB.

---

## 1. This card (HD-W2 V7)

| Item | Value | Status |
|---|---|---|
| Model | HD-W2 / W2, TypeName `HD-W2-0`, CardList **id=145** | VERIFIED (HD2018 `CardList.xml`; LedArt `simple_color_models.json`) |
| Silkscreen | `W2 V7 1.0 0` | VERIFIED (user board) |
| Marketplace alias | “HD-W2 / W2 ($V7.1.0-0$)” | VERIFIED (Amazon listing) |
| Load | 512×32 single-colour (16384 px), max width 1024, height 32 | VERIFIED (id=145 Pixel/Widest/Highest; official W02/W2 tables) |
| Ports | 2× HUB12 + 1× HUB08; Wi-Fi only (no U-disk) | VERIFIED (LedArt hub list; `Communications=8` = Wi-Fi bit; photo) |
| Flash | 1 MB class (CardList `FlashType` id 16 = 1 MB; SOIC-8 on PCB) | VERIFIED size class / INFERRED the SOIC-8 is that flash |
| Software | LedArt / HD2018 / HD2020 over the card AP | VERIFIED (W02 V7.0.2 spec; CardList) |
| Protocol rev in LedArt | `scVersion: V5.01.1300`, `suggestUpgrade: false`, `XR809: false` | VERIFIED |
| PlatformID | **3 = 泰正 (TaiZheng)** in CardList comment (`0 unknown, 1 AD210, 2 XR809, 3 泰正, 4 XR808`) | VERIFIED mapping; chip identity on V7 still unknown |
| FPGA | none (`SmartSetting=0`; FPGA `.hds` are scan/module maps, not this MCU) | VERIFIED |

**Do not treat HD-W2 V7 as the same silicon as older W00/W02.** Same pixel load as W02, but later CardList rows:

| id | name | TypeName | PlatformID | Firmware in HD2018 1.0.35 |
|---|---|---|---|---|
| 102 | W02 | (none) | 1 AD210 | `HD_W0X_0-22.bfu` (JieLi `JL_UDFIR` / `AD200`) |
| 109 / 123 | W02 | HD-W02-1 / HD-W02-2 | 2 XR809 / 4 XR808 | **no** matching `.img` in this tree; LedArt HTTP `xr809Firmware.img` |
| 134 | W02 | HD-W02-3 | (unset in XML) | `HD_W0X_3.bin` listed, **file missing** |
| **145** | **W2** | **HD-W2-0** | **3 泰正** | **no Item id=145 in `FirmwareUpdate.xml`** |

V7 findings below apply to **id=145 / TypeName HD-W2-0** only.

---

## 2. What is actually on the PCB (photo + spec)

Store photo (not the user’s board, markings unreadable) plus W02 V7.0.2 drawing:

- 2-screw **GND / 5V** terminal (4.2–5.5 V).
- **CR coin-cell** for RTC; spec says keep it seated.
- **PCB 2.4 GHz antenna** (left edge), not a canned module.
- **QFN** by the `W2 V1.x` / V7 silk — Wi-Fi SoC or MCU+radio. **INFERRED** one-chip Wi-Fi MCU (no second RF can).
- **TSSOP** nearby — likely 74xx buffer / RTC / analog. Unread.
- **SOIC-8** — SPI NOR, 1 MB class. **INFERRED**.
- Crystal next to the QFN.
- Tactile **TEST** button (S1) top-right; cycles panel test patterns (official).
- Yellow dual-row **HUB12** (12X1 / 12X2) and black **HUB08**.
- Sensor headers **P5** (temp/humidity) and **P7** (brightness) on the W02 drawing.
- **Row of ~4–5 unpopulated round pads** on the right edge by the crystal — prime UART or SWD/boot header. **INFERRED** (no silk in the photo).

HUB12 pinout from the official W02 V7.0.2 spec (**VERIFIED**):

```
1 OE    A   2
3 GND   B   4
5 GND   C   6
7 GND   CLK 8
9 GND   LA  10
11 GND  R   12
13 GND  G   14
15 GND  D   16
```

---

## 3. SoC families seen in Huidu software (not all are this board)

### 3.1 JieLi AD200 / “AD210” (PlatformID 1) — older W0X, **not V7 W2**

`HD_W0X_0-22.bfu` (326144 B, entropy 7.82) and other `.bfu`:

- Header **`JL_UDFIR`**, inner name **`JL_ISD.BIN`**, strings **`AD200 UBOOT2.00`**, **`AD200CODE.BIN`**, `uboot.boot`, `user.app`, `flash_update`.
- No Cortex-M vector table (STM32/GD32-style SP @ 0x2000xxxx / Reset @ 0x080xxxxx).
- **VERIFIED**: JieLi (杰理) ISD / U-disk firmware wrapper. CardList calls this platform **AD210**.
- Shared by W00/W02/W03/W04 **id 101–104** and also by some U6A/W60 `.bfu`.

Programming (generic JieLi, **INFERRED** for those old cards): UART ISP with vendor `isd_download` / `JL_ISD`; do not use an ST-Link image.

### 3.2 Allwinner Xradio XR809 / XR808 (PlatformID 2 / 4)

- CardList `XR809Card="1"` on W00/W02 **id 108/109/122/123**.
- HD2018: `CloseFirewallWhenUpdateXr809.exe`, file filter `XR809 firmware files (*.img)`.
- LedArt `XR809UpgradeService`: backup flash → HTTP `http://<phone-ip>:8080/xr809Firmware.img` → notify → reboot → restore. **VERIFIED** in jadx.
- **HD-W2 id=145 has `XR809: false`.** Do not send an XR809 `.img` at V7 W2.

### 3.3 ESP8266 companion image (HD2018 tree, **not** proven on V7 W2)

`Wi_Fi(V0.31.03).bin` (249828 B): strings **`Firmware ONLY supports ESP8266!!!`**, `ESP_%02X%02X%02X`, `eagle_lwip_if.c`, `AT+SETBAUD=`, `192.168.4.1`. **VERIFIED** ESP8266 AT/SDK blob. Used as a Wi-Fi module firmware on some older cards. V7 W2 has a single QFN + PCB antenna, so this file is only relevant if the QFN **reads ESP8266EX**.

### 3.4 PlatformID 3 “泰正” — **this is HD-W2 V7**

Same PlatformID bucket as later **HD-WF1/WF2/WF4** rows. Public teardowns of **WF V7** (not W2):

- HD-WF1 V7.x: **ESP32-S2**; USB-A DFU, GPIO0 pads, 4-pin serial `GND-RX-TX-5V`.
- HD-WF2 / WF4 V7.x: **ESP32-S3**; Arduino-esp32 board defs; UART on P1 (GPIO43/44), GPIO0 on P2.

That does **not** prove W2 V7 is ESP32. W2 is HUB12 single-colour, much smaller flash (1 MB vs 8 MB on WF2). Plausible V7 QFNs: ESP8266EX, ESP32-C3/ESP8685, XR808-class, JieLi AD21x, or a 泰正 Wi-Fi MCU. **INFERRED until the marking is read.**

If the QFN **is** Espressif: UART0 boot (IO0/GPIO0 low at reset) + `esptool.py` can dump and reflash; custom firmware can drive HUB12 directly. If it is JieLi/Xradio/other: different ROM protocol — do not send esptool images.

### 3.5 STM32 / GD32

Many HD2018 `.bin` (e.g. `HD_W60_0-14.bin`) are wrapped (`HDV4.14…` ASCII header), not raw Cortex-M. No STM32/GD32 ID string in the W0X `.bfu`. **No evidence** the W2 V7 MCU is STM32.

### 3.6 FPGA

HD2018 `FPGAFile/*.hds` (98 files) and LedArt `assets/fpga/*.hds` (fpga / nofpga pairs, plus P10 named maps). Header `HD$` + UTF-16 description (e.g. `3.75 HUB08 DOUBLE`). These are **scan/module bitstreams or config**, not the W2 CPU image. W2 `smart_setting=false`.

---

## 4. Firmware inventory (packages)

### HD2018 v1.0.35 `x/firmware/`

| Kind | Count | Role |
|---|---|---|
| `.bin` | 172 | Per-model MCU images, names `HD_<MODEL>_<hw>-<ver>.bin` (e.g. `HD_W60_0-14.bin`) |
| `.bfu` | 25 | JieLi `JL_UDFIR` wrappers (`HD_W0X_0-22.bfu`, `HD_U6A_*.bfu`, `HD_W60_1-22.bfu`, …) |
| `U6A.cod` | 1 | U6A HDV4.04 |
| `FirmwareUpdate.xml` | 1 | model id → `UPFileName` + HDV version → filename |

`FirmwareUpdate.xml` **fileVersion `V1052_`**. Delivery in HD2018.exe (**VERIFIED** UTF-16 strings):

- Dialog `CHDFirmwareUpdateDlg`; filters `*.bin;*.bfu` and XR809 `*.img`.
- Path `\\firmware\\` + `FirmwareUpdate.xml`.
- Commands / UI: `mUpdateFirmware`, `GetFirmwareVersion`, `UdiskUpgrade`, `UpdateFirmwareFinished`.
- Extra: `Wi_Fi(V0.31.03).bin` at install root; `CloseFirewallWhenUpdateXr809.exe`.

**U-disk:** W60/U6x export programs to FAT32 U-disk (`ExportToUDisk`). **HD-W2 has no USB host** — content and firmware go over **Wi-Fi**. Do not expect a USB-stick filename on this card.

**Network / app:** LedArt `ledart/tool/download/c.java` fetches `firmware/FirmwareUpdateAll.xml` and `firmware/FirmwareVersions.xml`; Retrofit `@f("/v1/device/firmware/list")`. **No MCU `.bin` in the APK** (only FPGA `.hds`). V7 W2 firmware, if offered, comes from that cloud list — **not** present in these extracts. `suggestUpgrade: false` for id=145.

### LedArt assets

- `simple_color_models.json`: W2 **id 145** as above.
- `assets/fpga/*.hds`: module/FPGA maps (incl. P10 named files).
- `assets/hdset/device.xml`, `HwConf.ini`: player/HDSet, not W2 MCU.

---

## 5. How to program *this* HD-W2 V7

### 5.1 Intended path (non-invasive)

1. 5 V on the screw terminal (not USB — there isn’t one).
2. Join the card’s Wi-Fi AP (W0X family: typically a `HD-…` SSID; older docs used password `88888888` — **INFERRED** for W2, confirm on the phone).
3. LedArt or HD2020/HD2018: auto-search, send **programs**. Firmware update only if the app offers it for this id (`suggestUpgrade` is false in 3.18.18.1).
4. TEST button: panel wiring check, not a bootloader.

### 5.2 Physical header — identify the 4–5 pads (read-only)

Power the card from the 5 V terminal. **Do not short pads.** Use a DMM, then a USB-UART adapter that is **3.3 V logic only**.

1. **GND** — continuity (beep, card **unpowered**) from each pad to the black screw / HUB12 GND pins (odd pins 3,5,7,…). One pad should be 0 Ω. Mark it.
2. **3.3 V vs 5 V** — card powered, DMM DC vs GND. A pad at **~3.3 V** is VCC or a pulled-up IO. **~5 V** is VIN — do **not** feed that into a 3.3 V UART VCC pin. A pad at 0 V may be GND, BOOT strapped down, or an output at idle-low.
3. **TX (idle-high)** — powered, no UART attached: a pad that sits **3.3 V** and **wiggles at boot** (scope / cheap logic analyser) is likely UART TX. RX sits high if pulled up, quiet at boot.
4. **BOOT / IO0 / RST** — a pad that is high at run and only used if you ground it at reset is the usual Espressif **GPIO0**. A pad that briefly drops at power-on may be RESET.
5. **SWD** (only if the QFN is Cortex-M): two pads that are **not** UART (no idle-high 115200) and sit next to each other often SWDIO/SWCLK. Confirm with an SWD probe **read IDCODE only**. If the IDCODE is 0 or the probe faults, stop — RDP/SPC may be on; unlocking **erases flash**.

USB-UART: GND–GND, adapter RX ← board TX, adapter TX → board RX. Try **115200**, then **230400** (CardList `HighSpeedIndex=6` = 230400 on other cards), **921600**, **74880** (ESP8266 boot), **1 Mbit** (some JieLi). Log the banner; do not type flash commands yet.

### 5.3 Safe read-only-first (any SoC)

1. Photograph **both sides**, macro of the QFN and SOIC-8 **markings**, silk (`W2 V7 1.0 0`), and the pad row.
2. Identify the SoC from the marking **before** any write.
3. **Backup first, never erase-as-first-step.**
   - Espressif: hold BOOT, `esptool.py -b 115200 read_flash 0x0 0x100000 w2_backup.bin` (adjust size after `flash_id`). Keep two copies.
   - JieLi: vendor read / dump ISD; do not `isd_download` a random `.bfu`.
   - XR809: LedArt’s own path already **backups flash** before write — use that, or UART/Xradio ROM read.
   - Cortex-M: OpenOCD/ST-Link **dump** only. If RDP1/SPC1, a mass-erase is required to unlock — **that destroys the stock image**. Leave it locked until a dump exists.
4. Only then consider a write, and only an image **matched to this id/platform**. **Do not** flash `HD_W0X_0-22.bfu` (JieLi AD200) or `Wi_Fi(V0.31.03).bin` (ESP8266 AT) onto V7 W2 unless the chip ID confirms that part.
5. SPI-flash clip on the SOIC-8 is a last resort (3.3 V, **power down** or hold MCU in reset so it does not drive CLK). Read whole chip, save, then stop.

### 5.4 Debug features in firmware (generic, not confirmed on V7 W2)

| Feature | Evidence | On V7 W2 |
|---|---|---|
| UART console / AT baud | ESP8266 image `AT+SETBAUD`; CardList 230400 | Possible on the pad row; baud unknown until a banner |
| SWD / JTAG | no SWDIO/SWCLK strings in W0X `.bfu` | Unlikely if the QFN is Espressif (pads = UART0 + IO0); possible if Cortex-M |
| RDP | not observed in these images | Unknown — never unlock blindly |
| Bootloader | JieLi `UBOOT2.00`; ESP ROM boot; XR809 HTTP `.img` | Depends on chip |
| USB DFU | WF1 V7 uses USB-A + GPIO0 | **No USB on W2** |

---

## 6. Public research (not this PCB)

- **HD-W00 / W02 / W03 / W04** share the W0X Wi-Fi + HUB12 architecture; W02 load matches W2 (512×32 / 1024×16). Spec V7.0.2: HD2018, HD2020, LedArt; 1 MB flash; TEST, P5, P7. [W02 spec PDF](https://www.laskakit.cz/user/related_files/hd-w02_specification_v7-0-2.pdf)
- **No public HD-W2 chip teardown / FCC ID** found. Datasheets claim CE/FCC/RoHS without a module FCC ID.
- **HD-WF1/WF2/WF4 V7** (full-colour HUB75, different product): ESP32-S2/S3, documented pinouts, custom firmware in `mrcodetastic/HD-WF1-WF2-LED-MatrixPanel-DMA` and Arduino-esp32 `huidu_hd_wf2` / `huidu_hd_wf4`. Serial header and GPIO0 confirmed on WF2 V7.1.0-2.
- **HD-D16**: `captain-amygdala/huidu-hd-d16` (Allwinner-class Linux player) — unrelated to W2.
- Aliexpress “STC15 / JTAG_RST” W2 reset stories are **not credible** (wrong MCU class, SD slot W2 does not have).

---

## 7. Can an ESP32 replace the card on P10 HUB12?

**Yes, electrically.** HUB12 is a subset of HUB75 (OE, A–D, CLK, LAT, R, G, lots of GND). A spare ESP32 (or ESP32-S3) can bit-bang or I2S-shift a 32×16 1/4-scan P10. Many HUB75 DMA libraries accept a reduced pin map. 5 V panel logic is usually 3.3 V compatible on data pins; **do not** power the ESP32 from a 5 V LED supply without a regulator.

That **replaces** the Huidu card; it does not reflash it. Keep the stock W2 if you still want LedArt.

If V7 W2’s QFN **is** Espressif, the same firmware can run **on the card** after a flash backup — that is a later step, after the marking is read.

---

## 8. Photos / readings still needed

1. Macro of **QFN** (full marking: vendor logo, part number, date).
2. Macro of **SOIC-8** (Winbond 25Q80 / GigaDevice / Puya / cFeon / …).
3. Macro of **TSSOP**.
4. Both sides of **the user’s** PCB (the store photo is a different rev silk `W2 V1.x`).
5. Close-up of the **pad row** (count, square vs round, any `TX/RX/GND/3V3/IO0` silk on the back).
6. Crystal value if printed (26 / 24 / 40 MHz).
7. Wi-Fi **SSID** as broadcast (often encodes model).
8. Any FCC / 2Axxx sticker on the back.

Until (1) and (5): treat the SoC as **unknown**; UART listen-only is safe, writes are not.

---

## 9. Other families (short)

Only so the rest of the HD2018 tree is not mistaken for this board.

| Family | Typical update | SoC evidence |
|---|---|---|
| W00/W02/W03/W04 id 101–104 | Wi-Fi; `.bfu` JieLi AD200 | `JL_UDFIR` / `AD200` **VERIFIED** |
| W02 XR809 ids | Wi-Fi; LedArt `.img` HTTP | CardList + jadx **VERIFIED** |
| W60/W62/U6x | U-disk + Wi-Fi; `.bin` or `.bfu` | mixed AD200 `.bfu` and `HDV4.xx` `.bin` |
| U6A | U-disk; `U6A.cod` / `.bfu` | USB only |
| WF1/WF2/WF4 V7 | Wi-Fi + U-disk | ESP32-S2/S3 **VERIFIED** (public, not in these blobs) |
| D16 / A-series | LAN/Wi-Fi players | Linux/Allwinner class **public RE** |
