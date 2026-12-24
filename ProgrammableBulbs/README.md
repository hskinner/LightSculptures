# Programmable Bulbs

One ESP32 plays LED Room Simulator version 1 projects on LIFX and AiDot RGB Wi-Fi bulbs together or separately. The board hosts the controller, saves JSON files in LittleFS and drives the lights over the LAN. The same page runs on Android and iPad. You can close the browser and shut down the computer during playback.

**Updating a working board** — For AiDot, [generate the private header](#aidot-setup) **before** uploading, even if the board was previously configured over USB. Keep the same partition scheme and leave full flash erase disabled to preserve projects and assignments. A build without `AiDotConfig.h` is LIFX-only and requires no Python or AiDot account. The firmware ignores any old USB credential record in Preferences. It still loads assignments by device ID.

The AiDot driver follows the local Wi-Fi protocol used by [python-aidot 0.3.59](https://github.com/AiDot-Development-Team/python-AiDot). Tests use simulated bulbs. The [offline test](#offline-test) checks how your actual bulbs handle an offline restart and clock synchronization from your phone or tablet.

## First run with two lamps

1. Connect the bulbs to your home Wi-Fi using their brand’s app. Give them distinct names and leave both lamp switches on. For AiDot bulbs, complete [AiDot setup](#aidot-setup) before compiling. The ESP32 uses 2.4 GHz Wi-Fi. The browser, controller and bulbs must be able to reach one another on the same LAN. No GPIO wiring is needed.
2. Open [ProgrammableBulbs.ino](ProgrammableBulbs.ino) in Arduino IDE. The sketch uses a private `WifiConfig.h` in this directory if present, then tries `../LIFXTest/WifiConfig.h`. In this workspace the second file already exists. If neither is available, follow **Wi-Fi settings** below.
3. Choose **ESP32 Dev Module** from **esp32 by Espressif Systems**. The tested core is 4.0.0. Use **4 MB** and the **Default 4MB with spiffs** partition scheme. All libraries are bundled with this core. Select the board's USB port, then upload the sketch. Uploading replaces the program on that board. No separate filesystem upload is needed.
4. Open Serial Monitor at **115200 baud**. Visit [lights.local](http://lights.local/) or the numeric address printed after connection. Serial Monitor shows the number of configured AiDot lamps. Discovery takes a few seconds and leaves the lights untouched.
5. Click **Upload** and choose [two-lamps.json](examples/two-lamps.json). The first upload becomes the selected project. Under **Bulbs**, assign your first lamp to **1 · Evening** and your second to **2 · Evening**. Press **Play**. Both should light up, with one three seconds ahead in a slow color cycle at 65% master brightness. This test has no flashes.
6. Check **Pause**, **Resume**, **Restart**, the brightness slider and **Stop**. Stop resets the playhead and sends power off to the lamps participating in playback. Pause holds their current colors. A reset starts the controller stopped and leaves the lamps alone.

For a home screen shortcut open the page in Safari on iPad or Chrome on Android and use **Add to Home Screen**. If local name resolution is unreliable, reserve the controller's IP in the router and bookmark that address.

## AiDot setup

The computer needs internet access for the initial sign-in. The ESP32 does not need to be plugged in while generating the header.

1. Pair the bulbs in the AiDot app using an owner account with a username and password. Choose Wi-Fi color lights on the same subnet as the ESP32.
2. From the `ProgrammableBulbs` sketch directory on Ubuntu or macOS, use Python 3.11 or newer. Create the virtual environment and install dependencies once, then run the generator.

   ```sh
   python3 -m venv .venv
   .venv/bin/python -m pip install -r tools/requirements.txt
   .venv/bin/python tools/setup_aidot.py
   ```

3. Enter your AiDot username and password at the prompts. The default account country is US. For another country, add its code to the last command, for example `--country CA`. Select the **complete set** of up to four bulbs, for example `1 2 3 4`. The utility generates `AiDotConfig.h` beside [ProgrammableBulbs.ino](ProgrammableBulbs.ino), regardless of the directory from which it runs.
4. Compile and upload [ProgrammableBulbs.ino](ProgrammableBulbs.ino) as usual. Open [lights.local](http://lights.local/) and press **Scan**. Configured AiDot lamps appear in the bulb list and become **Online** after local login succeeds. Scan also finds LIFX bulbs.

To change bulbs or names, or refresh device credentials after re-pairing, rerun the generator and upload the rebuilt sketch. To switch to LIFX only, move the private header out of the sketch folder and rebuild and upload. An already flashed controller keeps its embedded configuration until you replace the firmware.

**Keep credentials private.** The generated header includes the account ID and selected bulbs’ local keys, device passwords, names and connection details. The utility excludes your account password and cloud tokens. Git ignores the header. Keep the header, firmware binaries, build directories and flash backups private. The local credentials are readable in the firmware on a stock board. The SDK may save a terminal identifier in `~/.aidot_terminal_id`.

## Local clock synchronization

Open [lights.local](http://lights.local/) on your phone, iPad or computer. The web app automatically sends the device’s current time to the ESP32 over your LAN when the page opens or returns to the foreground. A page left open also detects a controller reboot and synchronizes again. Use a device with the correct date and time. If several devices open the page, the most recent successful sync sets the clock.

The clock icon in the header shows the controller’s status.

- **Using approximate time** — Since the last reboot, the ESP32 has not received a valid browser time. AiDot timestamps use the creation time of `AiDotConfig.h` plus uptime.
- **Clock synchronized** — The ESP32 has set its system clock successfully. The clock keeps running after you close the browser. Power cycling the board restores the approximate fallback until the next sync.
- **Clock unavailable** — The web app cannot currently confirm the controller’s status. It keeps checking while the page is visible.

After synchronization the controller immediately retries offline AiDot connections, including rejected logins. If a login with an older timestamp is still pending and fails, it gets one immediate retry with the corrected time. Healthy sessions remain connected. Playback, fades, rate limits and network timeouts use the independent monotonic clock. The ESP32 uses no internet time service or AiDot cloud login.

## Offline test

1. After setup, upload [one-lamp.json](examples/one-lamp.json) in the web panel. Map an AiDot and a LIFX bulb to virtual bulb **1**, select **5 Hz** and press **Play**. Check that both follow the slow cycle. Press **Stop**.
2. Disconnect the router’s internet uplink while keeping its Wi-Fi, DHCP and local networking active. For a strictly offline test, turn off cellular data on the controlling phone or tablet too.
3. Power cycle the ESP32 and bulbs with the internet still disconnected. Keep the computer off. Open [lights.local](http://lights.local/) or the controller’s numeric IP. Look for **Clock synchronized** and check that both lamps return to **Online** automatically. Press **Play** again after reboot. Test brightness, pause, resume and stop.
4. While a project plays, switch to another app and return to the controller. Check that the clock synchronizes and the playhead continues. Try [two-lamps.json](examples/two-lamps.json) with the lamps assigned to different tracks.

## Wi-Fi settings

To use different credentials or build independently of LIFXTest, create an ignored file named `WifiConfig.h` beside the sketch.

```cpp
#pragma once
constexpr char WIFI_SSID[] = "your network name";
constexpr char WIFI_PASSWORD[] = "your password";
```

Keep the header and compiled firmware private. The password is embedded in the firmware. Only use the controller on a trusted LAN. The local HTTP interface has no login or encryption. Anyone with access to that LAN can control the lights and replace or remove projects. Do not expose the HTTP or bulb control ports to the internet.

The hostname and white temperature (4000 K) are in [Settings.h](Settings.h). Rebuild to change them.

## Playing simulator projects

Upload the original JSON file, with no conversion step. Each physical lamp maps to a **one-based number** in the project's ordered bulbs array. The group references inside the JSON stay zero-based. Mapping is by LIFX serial or AiDot device ID, so discovery order and DHCP changes do not change assignments. Assign several lamps to the same number to mirror them. The board retains the mapping across projects and reboots. A number missing from a smaller project is marked unavailable and ignored. Choose **Unassigned** to exclude a lamp.

Stop before changing mappings, selecting a different scene, deleting a project or replacing the active file. Uploading a different file while playing saves it for later. The download button retrieves the original bytes, including the simulator layout. Selection and assignments persist. Brightness, speed, update interval and playhead are session controls. To run a scene after a reset, press **Play** again.

The simulator's [all-effects.json](../../LEDRoomSimulator/examples/all-effects.json) includes flashing lights. Try these pairs after the non-flashing test.

| Virtual bulbs | Expected behavior |
| --- | --- |
| 1 and 2 | Identical pulse and smooth cycle with 450 ms faded flashes |
| 6 and 7 | Linear color changes staggered by 500 ms |
| 11 and 12 | Seeded delays and 180 ms instant flashes |
| 16 and 18 | Bulb 18 starts immediately and 16 starts 1.6 seconds later |
| 1 and 11 | Two independent groups |

All virtual bulbs contribute to group ordering and pre-roll, including unmapped ones. [Room.cpp](Room.cpp) evaluates the RGB cycle, pulse, flash and master brightness at elapsed time. It reproduces the simulator's Python integer seeding and random selections. Live dimming scales the saved brightness. Preview dots show recent color targets sampled by the browser, not light sensor readings. The board sends changes independently of UI refreshes.

### Practical limits

- Up to 32 projects, 32 KiB each, subject to available flash. Each project supports 64 virtual bulbs, 16 groups and 32 entries per palette. The board can track up to 20 LIFX bulbs and four enrolled AiDot Wi-Fi bulbs. Each AiDot connection uses a TCP socket. The HTTP server allows four client sockets, including open WebSockets. These are firmware capacities, not a tested Wi-Fi throughput guarantee.
- Upload names are limited to 40 ASCII letters, digits, underscores or hyphens. The page converts other filename characters to hyphens. Project content is unchanged. An existing name requires confirmation. The firmware checks syntax, defaults, field ranges, group references, blank names and duplicate names. Name comparison trims ASCII whitespace and uses ASCII case folding. Python handles more Unicode case variants.
- **Rate limit per bulb** offers 2, 5, 10 (default), 15 and 20 Hz. Each physical bulb has its own minimum interval of 500, 200, 100, 67 or 50 ms. These are upper limits on color commands. Speed controls the animation clock independently. Discovery, keepalives and Stop are separate. The existing LIFX traffic budget can reduce the actual color rate.
- LIFX uses short hardware fades. AiDot samples the current color, sends RGBW and dimming in one attribute command and uses power off for black. The same scene can look different across brands. The ESP32 skips missed samples and resumes at the current playhead. Very short flashes or gaps can be skipped, especially at accelerated speeds. A 10 ms flash cannot be reliably played at 50 ms command spacing. Network jitter and RGB to HSBK conversion affect real light output. See [LIFX color commands](https://lan.developer.lifx.com/docs/changing-a-device) and [rate guidance](https://github.com/LIFX/lifx-protocol-docs#limits).
- The controller keeps the playhead moving when Wi-Fi drops and rediscovers bulbs after reconnecting. A lamp that loses connectivity may hold its previous color or miss a stop command. Use the manufacturer’s app to turn it off if necessary. Stop playback before controlling the same lamps elsewhere.

## Local HTTP API

From this directory, the following requests upload and inspect the test project. Substitute the numeric address if needed. POST requests need the `X-LED-Room: 1` header. File uploads use the raw JSON body. The header limits accidental cross-site browser requests and is not authentication.

```sh
base=http://lights.local
curl --fail-with-body -H 'X-LED-Room: 1' -H 'Content-Type: application/json' \
  --data-binary @examples/two-lamps.json "$base/api/project?name=two-lamps"
curl --fail-with-body "$base/api/state"
```

Use the ID from the lamps list for each assignment. An ID below is an example.

```sh
curl -X POST -H 'X-LED-Room: 1' "$base/api/control?action=map&id=d073d5010203&value=1"
curl -X POST -H 'X-LED-Room: 1' "$base/api/control?action=play"
curl -X POST -H 'X-LED-Room: 1' "$base/api/control?action=stop"
```

| Endpoint | Purpose |
| --- | --- |
| GET `/api/state` | Projects, group names, virtual tracks, mapping, online state, playhead, controls and `clockSynced` since boot |
| GET `/api/project?name=NAME` | Download the saved JSON |
| POST `/api/project?name=NAME` | Validate and save. Add `&replace=1` to replace an existing file |
| POST `/api/control?action=select&name=NAME` | Select a saved project. Use `delete` to remove it |
| POST `/api/control?action=map&id=ID&value=N` | Map the LIFX serial or AiDot ID from the lamps list to track N. Zero unassigns |
| POST `/api/control?action=clock&value=UNIX_MS` | Set the wall clock from a 13-digit Unix timestamp in milliseconds (2020 through 2099). Sent automatically by the page |
| POST `/api/control?action=ACTION` | `scan`, `play`, `pause`, `restart` or `stop` |
| POST `/api/control?action=ACTION&value=N` | `dim` 0–100, `speed` 1–40 in quarter-speed units, or `interval` 50, 67, 100, 200 or 500 ms |
| WebSocket `/events` | A `change` notification tells other clients to fetch state again |

## Troubleshooting and verification

- **No IP address**. Check the private header and 2.4 GHz availability. The sketch retries every 20 seconds. If the header is missing or empty, Serial Monitor explains what to configure.
- **No LIFX bulbs**. Check power and the LAN's guest or client isolation settings. Discovery broadcasts LIFX GetService, then queries responding lights directly over UDP port 56700. Press **Scan** to repeat. The board refreshes discovery every 15 seconds and marks a lamp offline after 35 seconds without a reply.
- **AiDot offline** — Verify the phone’s time and look for **Clock synchronized**. Check the owner account, Wi-Fi isolation and any local firewall. Enrolled lamps use UDP broadcast port 6666 for discovery and TCP port 10000 for control. A same-subnet IP from setup also works as a fallback. Press **Scan** to retry. **Login failed** indicates a rejected local login. Regenerate the header and rebuild after re-pairing. If Serial Monitor reports zero lamps, check that AiDotConfig.h is beside the sketch before compiling.
- **AiDot command failed** — The lamp returned an error. Try one lamp at 2 or 5 Hz with the non-flashing example. Some firmware may handle combined RGBW and brightness differently. If the problem persists, note the model and firmware version from the app. Keep credentials and raw network messages private.
- **Storage unavailable**. The sketch initializes an erased data partition. It refuses to format an unrecognized nonempty partition. Verify the partition scheme. Back up any data before intentionally erasing or repurposing a board. The first blank-partition mount attempt may print a LittleFS error before initialization succeeds.
- **No power reply**. The ESP32 retries a power request twice. Check the bulb and network, then stop and replay. The error counter also includes UDP send failures, dropped AiDot sessions and rejected commands. Color playback does not wait for confirmation.

Compile with Arduino CLI and compare the portable engine with the sibling simulator checkout using a C++17 compiler and Python 3.9 or later. No Qt installation is needed for the comparison.

```sh
arduino-cli compile --fqbn esp32:esp32:esp32 --warnings all .
python3 -B tests/compare.py
```

You can pass the simulator directory to the Python script as its first argument. The script checks simulator RGB samples, start offsets, long playheads, invalid inputs, and the real LAN loop using in-memory Wi-Fi, UDP and preferences substitutes. It does not send commands to physical bulbs. The first-run steps above cover the on-device checks.

### AiDot compatibility tests

On Ubuntu, use the setup virtual environment, a C++17 compiler, the cJSON runtime library and headers (either the installed ESP32 core 4.0.0 or the distribution's libcjson-dev package).

```sh
.venv/bin/python -B tests/test_aidot.py
```

This compares firmware discovery, login and action messages with AiDot's Python models using synthetic credentials. It generates a private test header in a temporary directory and compiles the driver both with and without that header. Tests cover the approximate fallback, clock validation and corrections, retrying rejected logins, uninterrupted playback, fragmented TCP frames, authentication failure, a stalled lamp, reconnects, simultaneous LIFX and AiDot playback, persistence and all five rate limits. The tests use no real credentials or devices.
