# Xteink X4C alternative firmware — solar thermal monitoring demo

Alternative open firmware (ESP-IDF, C) for the **Xteink X4 v2 Classic**
e-paper reader (ESP32-S3), turning it into a wall-mounted **solar
thermal monitoring display**: five full-screen pages with giant
centered numbers, fed live over MQTT.

## Features

- **5 monitoring pages** (navigate with the buttons): tank top
  temperature, tank bottom temperature, heat exchanger temperature,
  roof temperature, pump speed (%) — values rendered huge and centered
  on the 800x480 e-ink panel
- **Live data over MQTT** — subscribes to the solar panel state topic,
  parses JSON, keeps a **15-sample sliding average** per metric
- **NTP clock** (public servers, Europe/Paris timezone, DST-aware),
  automatically written to the **BM8563 hardware RTC** on first sync
- **Battery gauge** (CW2017): state of charge, voltage, charging status
- **microSD** support (SDMMC 1-bit)
- **Deep sleep / real power off** with the board's power latch,
  wake-up by power button

## Hardware support

The X4C ships with one of three e-paper controllers depending on the
production batch: the driver **auto-detects at boot** (3-byte probe)
and supports **UC8279** (validated on hardware), **UC8179** and
**SSD1677**. Display, buttons, power, I2C, SD and WiFi pinouts are
documented in [`Claude.md`](Claude.md).

## Getting started

Full build, flash and configuration instructions are in
[`Readme_fr.md`](Readme_fr.md) (French):

```sh
source ~/.espressif/tools/activate_idf_v5.5.6.sh
idf.py build
idf.py -p /dev/ttyACM0 flash monitor
```

Secrets (WiFi credentials, MQTT broker) live in `main/secrets.h`,
**not committed to git** — copy the template:

```sh
cp main/secrets.example.h main/secrets.h   # then fill in your values
```

Non-sensitive settings (NTP servers, timezone) are in
`idf.py menuconfig` → “Xteink X4C”.

## Repository layout

```
main/
  epd*.c/.h      E-ink drivers: auto-probe + UC8279/UC8179/SSD1677
  gfx.c/.h       1bpp framebuffer, rectangles, 5x7 font renderer
  buttons.c/.h   7 GPIO buttons (active-low) with debounce
  power.c/.h     Power latch, deep sleep, shutdown
  net.c/.h       WiFi + MQTT + JSON parsing + sliding average + SNTP
  battery.c/.h   CW2017 fuel gauge
  rtc.c/.h       BM8563 RTC (PCF8563 compatible)
  storage.c/.h   microSD (SDMMC 1-bit)
  main.c         Demo: pages, UI, clock setting, sleep logic
```

## Documentation

- [`Claude.md`](Claude.md) — complete hardware documentation (pinouts,
  panel controllers, power/sleep constraints, hardware pitfalls) and
  project roadmap
- [`Readme_fr.md`](Readme_fr.md) — build / flash / troubleshoot guide
  (French)

## License

Personal project — no license granted for now. Hardware findings in
this repository are derived from community documentation
([papyrix](https://github.com/bigbag/papyrix-reader),
[GxEPD2](https://github.com/ZinggJM/GxEPD2)); their code keeps its
original licenses (see `Claude.md`, sources section).
