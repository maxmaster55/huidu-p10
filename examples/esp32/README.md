# ESP32 example

Joins Wi-Fi (the card's own AP or your LAN), discovers the first Huidu card and shows text.

```sh
. $IDF_PATH/export.sh
cd examples/esp32
idf.py set-target esp32
idf.py menuconfig        # "Huidu example": SSID, password, text
idf.py build flash monitor
```

The checkout directory must be named `huidu-p10` (the component name), see
`CMakeLists.txt`. **Not built or run yet**: no ESP-IDF toolchain was available
when this was written, and no real card was available either.
