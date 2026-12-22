# LIFX two-bulb USB test

Use one ELEGOO ESP-WROOM-32 to control two LIFX Color A19 bulbs. The ESP32 runs the controller. The computer supplies USB power and sends one line of text at a time.

```text
Computer ── USB-C data cable ── ESP32
                                  │ 2.4 GHz Wi-Fi
                               Home router
                                  ├── Wi-Fi ── Bulb 1 in its lamp
                                  └── Wi-Fi ── Bulb 2 in its lamp
```

**Leave the ESP32 pins unconnected.** Each bulb gets power from its own ordinary E26 socket. Switch power off before fitting a bulb. Use an open fixture with a normal on/off switch and leave the switch on during use. Keep mains wiring away from the board. See [LIFX installation and Wi-Fi setup](https://www.lifx.com/products/lifx-color-1pk).

## First run

1. If you can already control both bulbs in the LIFX app over your home Wi-Fi, keep that setup. Otherwise add each bulb in the app with **+ → New Product → New Light** and follow its prompts. Use Wi-Fi and give the lights distinct names. The app may ask for the QR codes. Keep those private. The ESP32 uses the [local LIFX protocol](https://lan.developer.lifx.com/docs/communicating-with-device) and needs no QR codes, phone connection, hub or cloud token.
2. Plug the ESP32 into your computer with a USB **data** cable. Open [LIFXTest.ino](LIFXTest.ino) in Arduino IDE. Keep [LifxLan.h](LifxLan.h) in the same folder. Under **Tools → Board**, select **ESP32 Dev Module**. Select the port that appears when you plug it in. Click **Upload**. This replaces the sketch on that board. The sketch builds with Espressif's ESP32 core 4.0.0 and needs no extra libraries. If the board is missing from the menu, follow [Espressif's Boards Manager instructions](https://docs.espressif.com/projects/arduino-esp32/en/latest/installing.html).
3. Open **Tools → Serial Monitor** and choose **115200 baud** and **Newline**. At every startup the ESP32 automatically joins the [2.4 GHz home network](https://support.lifx.com/hc/en-us/articles/36906235732247-Wi-Fi-Requirements) configured in [WifiConfig.h](WifiConfig.h) and looks for the bulbs.
4. Wait about three seconds after Wi-Fi connects. Look for both bulb names and **Ready**. Discovery leaves the lights as they are. Type `status` if you missed the startup messages.

## Home Wi-Fi settings

The network name and password are already set in the **WifiConfig.h** tab. If either changes, edit `WIFI_SSID` and `WIFI_PASSWORD` there and upload again. Both are compiled into the firmware. Keep this header and compiled firmware private. The sketch does not print the credentials.

Git ignores `WifiConfig.h`. To build a fresh checkout, create that file beside `LIFXTest.ino` and fill in the two values.

```cpp
#pragma once
constexpr char WIFI_SSID[] = "your network name";
constexpr char WIFI_PASSWORD[] = "your password";
```

## Try it

Send one line at a time. Pause a few seconds after `pulse on` to watch the effect.

```text
red
1 blue
2 yellow
pulse on
violet
pulse off
white
```

Both lights start red. Then one turns blue and the other yellow. They pulse together in those colors, turn violet while still pulsing, settle on steady violet and finally turn white.

| Command | Action |
| --- | --- |
| `red`, `orange`, `yellow`, `green`, `blue`, `indigo`, `violet` | Turn on the selected bulbs in that color at 80% brightness. |
| `hue 180` | Choose any whole number from 0 to 359. For example, 180 is cyan. |
| `white` | Set neutral white at 4000 K and 80% brightness. |
| `pulse on` | Repeatedly fade down to one eighth of the selected brightness and back up over three seconds. Each bulb keeps its own color. |
| `pulse off` | Stop fading and restore steady brightness. |
| `off` / `on` | Turn off and stop pulsing, or restore the selected color. Leave the lamp switches on. |
| `1 green`, `2 pulse on` | Prefix a light command with a number to address just that light. Without a number the command goes to the selected pair. |
| `status` / `help` | Show discovered names, IP addresses and pulse settings, or list commands. |
| `scan` | Stop pulsing, find lights again and read their current colors. Use this after changing colors in the phone app or moving bulbs to new IP addresses. |
| `use 1 3` | Select lights 1 and 3 as a pair until the next scan or restart. |

Commands ignore capitalization. The ESP32 times the fades, so keep it powered while pulsing. Send `pulse off` before unplugging it to leave the bulbs at steady brightness.

## From a Linux terminal

Close Arduino Serial Monitor first. Use [pySerial miniterm](https://pyserial.readthedocs.io/en/latest/tools.html#serial-tools-miniterm) with the port shown by the first command. Here `/dev/ttyUSB0` is an example.

```sh
python3 -m serial.tools.list_ports -v
python3 -m serial.tools.miniterm /dev/ttyUSB0 115200 --eol LF --echo
```

Type `status` and press Enter. Exit with **Ctrl+]**.

## If a light doesn't respond

- **No serial output** — Send `help` at 115200 baud with a newline. Check the cable, close other programs using the port and press the board's EN/reset button once.
- **Waiting for Wi-Fi** — Check the network name and password in `WifiConfig.h` and confirm the router has 2.4 GHz enabled. The board retries every 20 seconds. After a connection drops, it stops pulsing and scans again when Wi-Fi returns.
- **Only one bulb found** — Try `1 red` to check it. Confirm that both lamp switches are on and both bulbs are on the same Wi-Fi as the ESP32. Type `scan`. A pair command requires two lights.
- **More than two lights** — The sketch lists up to 12 LIFX lights and waits for you to choose a pair with `use`. Numbers follow the sorted bulb serial numbers and can change if the set of lights changes. Check the names in `status`. Asterisks mark the selected pair.
- **No bulbs or missing acknowledgements** — Verify that the router allows Wi-Fi clients to reach each other on the same subnet. [Guest networks and client isolation](https://support.lifx.com/hc/en-us/articles/44344212527895-Troubleshooting-Matter-Setup-and-Discovery-in-the-LIFX-App) can block local discovery even if the phone app works through the cloud. The sketch sends local UDP traffic to port 56700. No internet port forwarding is needed. It retries an unacknowledged command twice. Check power, run `scan` and send the command again.
