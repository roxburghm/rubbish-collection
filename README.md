# Rubbish Console

A small box on your Wi-Fi that asks the council when your bins are collected and shows the answer on e-ink labels by the door or the bins.

An ESP32-C6 fetches the schedule for your address four times a day and writes a picture to one or more Zhsunyco ET0290 e-ink labels over Bluetooth. The labels run on batteries, show what goes out next, and turn red when it is time to put the bins out. The same information is on the board's own screen and on a web page it serves.

> Works with **Ealing Council** (London) addresses only. The council endpoint is set in `src/CouncilClient.h`.

![The web page: today's collection, the next fortnight, and every bin's next date](docs/images/dashboard.png)

Addresses, network names and label codes in these pictures are placeholders.

## Contents

- [What you get](#what-you-get)
- [Hardware](#hardware)
- [Build and flash](#build-and-flash)
  - [Updating over Wi-Fi](#updating-over-wi-fi)
- [First-time setup](#first-time-setup)
- [How it behaves day to day](#how-it-behaves-day-to-day)
- [Project layout](#project-layout)
- [HTTP API](#http-api)
- [Troubleshooting](#troubleshooting)
- [Known issues and limits](#known-issues-and-limits)

## What you get

There are four places to see what the device is doing: the label, the web page, the screen on the board, and the serial console.

### 1. The e-ink label

This is the product. A 296 × 128 label in black, white and red:

![An e-ink label showing Monday 7 December, Collection today, and the bins to put out](docs/images/label.png)

- **Left block:** the date of the next collection, and underneath it the time the council was last checked.
- **Top line:** what to do.
- **Middle:** the bins in that collection.
- **Bottom line:** when the other bins are next collected.

The top line and the red change as collection day approaches:

| Days until collection | Top line | Red |
|---|---|---|
| 3 or more | `NEXT COLLECTION` | None |
| 2 | `BINS OUT TOMORROW` | The top line |
| 1 | `BINS OUT TONIGHT` | The whole date block |
| 0 | `COLLECTION TODAY` | None |

If the device loses Wi-Fi or the council does not answer, the label keeps the last schedule it knew and the top line reads `NO WIFI - LAST KNOWN` or `API ERROR - LAST KNOWN` in red.

Bins are listed in the order Rubbish, Recycling, Food waste, Garden waste. A label mounted upside down can be flipped 180° from the web page.

### 2. The web page

Open `http://rubbish.local` (or the device's IP address) on a phone or laptop on the same Wi-Fi.

<img src="docs/images/phone.jpg" alt="The web page on a phone" width="300">

From top to bottom:

- **The next collection.** The date, a headline ("Collection today", "Bins out tonight", "Bins out tomorrow" or "Next collection"), the bins that go out, what comes after, and how long ago the council was checked.
- **Next fortnight.** Fourteen days with a dot for each bin on its collection day.
- **All streams.** Every bin with its next date, and a **Check council now** button.
- **E-ink labels.** One card per label, described below.
- **Property & system.** Find your address by postcode; shows the saved address and the time of the next check.
- **Council API response.** The council's raw answer, for debugging.
- **Footer.** When the firmware was built, and links to the **Onboard screen** preview and **Update firmware** (see [Updating over Wi-Fi](#updating-over-wi-fi)).

A Light / Auto / Dark switch sits at the top right.

![The web page in dark mode](docs/images/dashboard-dark.png)

#### Label cards

![Two label cards, each with status, a picture of the label, name, orientation and send controls](docs/images/labels.png)

Each card shows:

- **Status:** Synced, Queued, Retry, Failed or Never written.
- **Last write, Last seen and Signal** (excellent, good, fair or weak).
- **Last written frame:** a drawing of what the label shows. It is redrawn in the browser from the current schedule, not read back from the label. In the picture above both labels are set to 180°, so their frames appear upside down.
- **Name:** call the label something you will recognise, such as "Kitchen".
- **Orientation:** 0° or 180°.
- **Send to label:** push a frame now. **Bin schedule** redraws the current schedule. You can also preview a real upcoming collection, preview each state (collection day, the day before, two days before, further away), or send a diagnostic (test pattern, hello screen, no-Wi-Fi screen, API-error screen).
- **Remove.**

### 3. The screen on the ESP32

The board's 320 × 170 colour touch screen has two pages. The web page's **Onboard screen** link shows a preview of both; the pictures below are that preview, not photographs.

**Schedule:** the next collection, its bins, and a status bar with the time, Wi-Fi strength and how many labels are up to date.

![Preview of the board's schedule screen](docs/images/lcd-schedule.png)

**Network:** the Wi-Fi network it joined, where to manage it, and a QR code that opens the web page.

![Preview of the board's network screen](docs/images/lcd-network.png)

Tap the screen to step through Schedule, Network and off. It switches itself off after a minute, and waking it always starts on Schedule.

In **setup mode**, before it has joined your Wi-Fi, the screen instead shows `SETUP MODE`, the name and password of the device's own Wi-Fi network, and a QR code that joins it.

### 4. The serial console

Connect over USB and run `pio device monitor` to watch the device work. A normal boot followed by a label update looks like this (trimmed, with your own addresses and values):

```
=============================================
   RUBBISH COLLECTION SERVER
   BUILD TIMESTAMP: Sep  3 2026 22:08:14
=============================================
WiFi connected
192.168.1.50
mDNS responder started: http://rubbish.local
Syncing Time...
Time Synced: Mon Dec  7 08:10:21 2026
BLE: TX power 20 dBm
Touch: TCA9554 config -> OK
Touch: CST816 FOUND
Web Server Started
System Ready.
Boot-up Update Triggered
Fetching Collection Data...
Data changed for 3D:00:00:E5:00:01. Queueing update.
Queueing update for 3D:00:00:E5:00:01 (Retry 0)
Generating Image for 3D:00:00:E5:00:01...
nextDate: [07/12/2026]
Updating 3D:00:00:E5:00:01 ... BLE: Waiting for 3d:00:00:e5:00:01 to wake up (up to 65s)...
BLE: Target 3d:00:00:e5:00:01 seen at -80 dBm, connecting immediately
BLE: Connected to 3d:00:00:e5:00:01
OK
```

Other lines you will see:

| Line | Meaning |
|---|---|
| `Skipping <label>: frame unchanged` | The label already shows this picture, so nothing was sent. |
| `FAIL` then `Retry queued in N mins` | The label did not answer. It will be tried again. |
| `BLE: visibility sweep` | A short scan to refresh each label's "Last seen" and signal. |
| `Entering AP Mode` | No Wi-Fi saved. The device has started its own setup network. |

## Hardware

| Part | Notes |
|---|---|
| Waveshare ESP32-C6 board with onboard LCD | 320 × 170 ST7789 colour screen with CST816 touch. Built as the `waveshare-esp32c6-lcd` environment. Pin assignments are in `src/LGFX_Setup.hpp` and `src/main.cpp`. |
| Zhsunyco ET0290 e-ink label, one or more | 296 × 128, black / white / red, written over Bluetooth LE. |
| USB-C cable | For flashing and power. |

## Build and flash

You need [PlatformIO Core](https://docs.platformio.org/en/latest/core/installation/index.html) (or the PlatformIO extension for VS Code) and Git.

```bash
git clone https://github.com/roxburghm/rubbish-collection.git
cd rubbish-collection
```

**1. Build.** The first run downloads the toolchain and libraries, so it takes a few minutes.

```bash
pio run
```

**2. Flash the firmware.** Plug the board in over USB-C first.

```bash
pio run -t upload
```

**3. Upload the web page.** The page lives in `data/` and is stored separately on the board. Do this once, and again whenever you change anything in `data/`. Without it the device runs but serves no web page.

```bash
pio run -t uploadfs
```

**4. Watch it boot** (optional). Press `Ctrl+C` to exit.

```bash
pio device monitor
```

Everything the page needs, including its font, is in `data/`; there is no separate build step for it.

### Updating over Wi-Fi

Once the device is running you can replace its firmware without the USB cable:

1. Run `pio run`. The new firmware is at `.pio/build/waveshare-esp32c6-lcd/firmware.bin`.
2. Open the web page, follow **Update firmware** in the footer, choose that file and press **Update Firmware**.
3. The upload takes about a minute. The device then restarts by itself.

If the upload fails or is interrupted, the device keeps running the firmware it had. This updates the firmware only: changes to the web page in `data/` still need `pio run -t uploadfs` over USB.

## First-time setup

1. **Power the board.** With no Wi-Fi saved, it starts its own network called `Rubbish` followed by a number, for example `Rubbish48213`. The password is the same as the network name. Both are on the board's screen, with a QR code.
2. **Join that network** from your phone. A setup page opens (or go to `http://192.168.4.1`). Choose your home Wi-Fi and enter its password.
3. **The board joins your Wi-Fi.** Tap its screen until the Network page appears; it shows the board's address and a QR code.
4. **Open the web page** by scanning that QR code, or go to `http://rubbish.local`. The web page is only available once the board is on your Wi-Fi, not on the setup network.
5. **Find your address.** Open **Property & system**, enter your postcode, press **Find**, choose your property and press **Save**. The device fetches your collection days.
6. **Pair a label.** Press **Pair a label** and type the label's code with colons, in the form `3D:00:00:E5:00:01`. It is printed on the label with a barcode. The label updates the next time it wakes.
7. **Name it and set its orientation** on its card.

## How it behaves day to day

- **Council checks** happen at 00:05, 06:05, 12:05 and 18:05 UK time, shortly after boot, and when you press **Check council now**.
- **Labels are redrawn** when the schedule changes, when the date changes, when Wi-Fi or the council fails or recovers, and when you change a label's orientation.
- **Unchanged pictures are skipped,** so a label that already shows the right thing is left alone and its battery spared.
- **Labels sleep to save battery.** To write to one, the device listens for up to 65 seconds for it to wake. If it misses, it tries again after 1, 2, 3, 5 and 10 minutes, then every 30 minutes until it succeeds.
- **Label writes run in the background,** so the web page and the board's screen stay responsive while a label is being written.
- **Signal and "Last seen"** come from a short scan every three minutes while nothing else is happening.

## Project layout

```
├── platformio.ini            Build configuration
├── src/
│   ├── main.cpp              Start-up and the touch screen
│   ├── NetworkManager.*      Wi-Fi setup, clock, setup-mode screen
│   ├── CouncilClient.*       Address and schedule lookups (Ealing Council)
│   ├── SchedulingManager.*   When to check, and drawing the label and the screen
│   ├── ZhsunycoMaster.*      Bluetooth protocol for the e-ink labels
│   ├── WebServerHandler.*    Serves the web page and its API
│   ├── ConfigManager.*       Saved address, labels, names and orientation
│   └── LGFX_Setup.hpp        Screen wiring
├── data/                     Uploaded to the board with `uploadfs`
│   ├── index.html, app.js, style.css   The web page
│   ├── console.html          Onboard screen preview
│   ├── update.html           Firmware update page
│   ├── archivo.woff2         The page's font
│   └── html5-qrcode.min.js.gz  Barcode scanner library
└── docs/images/              Pictures used in this README
```

Libraries are fetched by PlatformIO: LovyanGFX (drawing), ESPAsyncWebServer and AsyncTCP (web server), ArduinoJson, NimBLE-Arduino (Bluetooth) and WiFiManager (Wi-Fi setup).

## HTTP API

The web page uses these; they are handy for scripting or debugging. There is no sign-in.

| Method and path | Purpose |
|---|---|
| `GET /api/status` | Last and next council check, Wi-Fi name and signal, free memory |
| `GET /api/schedule` | The council's response as last fetched |
| `POST /api/refresh` | Check the council now |
| `GET /api/config` | Saved address |
| `POST /api/config` | Save an address (form fields `uprn`, `propertyName`) |
| `GET /api/lookup/postcode?postcode=` | Addresses for a postcode |
| `GET /api/devices` | Labels with name, orientation, status and signal |
| `POST /api/devices` | Pair a label (form field `mac`) |
| `DELETE /api/devices?mac=` | Remove a label |
| `POST /api/device/config` | Rename or rotate a label (JSON `mac`, `name`, `rotate`) |
| `POST /api/test` | Send a frame to a label (form fields `mac`, `type`). Types: `schedule`, `pattern`, `hello`, `wifi`, `api`, `day0`, `day1`, `day2`, `day5`, `date:dd/mm/yyyy` |
| `POST /api/update` | Upload new firmware (multipart file field `update`). The device restarts when it succeeds |
| `GET /api/version` | When the firmware was built |

## Troubleshooting

| Symptom | Try |
|---|---|
| "This board doesn't support arduino framework" | `platformio.ini` must use the pioarduino platform URL it ships with. The stock `espressif32` platform does not support Arduino on the ESP32-C6. |
| Board not found when flashing | Hold **BOOT**, press **RESET**, release both, then run the upload again. |
| Web page is missing | Run `pio run -t uploadfs`. The page is uploaded separately from the firmware. |
| `rubbish.local` does not open | Use the address on the board's Network screen. Some networks and Android versions do not support `.local` names. |
| Garbled serial output | The monitor speed must be 115200, as set in `platformio.ini`. |
| Label stuck on Retry or Failed | Move it closer to the board and check its battery. The device keeps trying. |
| No addresses found | Check the postcode. Only Ealing Council addresses are covered. |
| Nothing appears on a new label | Labels are only written once an address is saved and the council has answered. |

## Known issues and limits

- **Barcode scanning needs HTTPS,** and the device serves plain HTTP, so the **Scan barcode** button is normally unavailable. Type the code instead.
- **One council.** Ealing only, for now.
- **No sign-in.** Anyone on your Wi-Fi can open the web page, change settings and upload firmware.
- **Plain HTTP,** and the device does not verify the council's certificate. Keep it on a network you trust.
- **UK time zone** is fixed in the firmware.
