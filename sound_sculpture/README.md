# LIFX Sound Sculpture — minimal ESP32 prototype

Sound-reactive warm/cool animation for one LIFX color bulb, using an ESP32-WROOM-32 and INMP441 digital microphone. Everything runs locally. The bulb draws AC power from its normal E26 lamp socket; the ESP32 draws power from USB. The devices communicate wirelessly through your 2.4 GHz home Wi-Fi network.

## Hardware

- LIFX Wi-Fi **color** bulb supporting the LIFX LAN protocol, paired in the LIFX app
- Prewired, safety-listed E26 socket + mains plug, **not a dimmer**
- ESP32-WROOM-32 development board (USB-powered)
- INMP441 I2S microphone breakout
- Jumper wires / breadboard

| INMP441 | ESP32 DevKit |
|---|---|
| VDD | 3V3 (NOT 5V) |
| GND | GND |
| SCK | GPIO26 |
| WS | GPIO25 |
| SD | GPIO33 |
| L/R | GND (select left channel) |

Only the microphone is wired to the ESP32. **Do not connect the ESP32 to mains wiring.** Use a listed lamp socket and keep the LIFX bulb ventilated per its manufacturer's fixture instructions.

## Software setup

1. Install Arduino IDE and **Espressif ESP32 Boards v3.x** in Boards Manager.
2. Open `lifx_sound_sculpture.ino` (in its same-named folder) and select **ESP32 Dev Module** for a classic ESP32-WROOM-32 board.
3. Edit `WIFI_SSID` and `WIFI_PASSWORD` near the top. Optionally set `PREFERRED_BULB_IP`, especially if you have multiple LIFX devices (a DHCP reservation is useful).
4. Connect the bulb to power and pair it with the LIFX mobile app. Both the bulb and ESP32 must be on the same local Wi-Fi LAN; don't use a guest network with client isolation.
5. Flash the sketch over USB and open the Serial Monitor at **115200 baud**.
6. Wait for `Found LIFX at ...`. When quiet, it should drift between orange and yellow. Speak/clap near the INMP441 to introduce blue/purple, brighten, and speed up.

No third-party Arduino library is needed: WiFi, WiFiUDP, and ESP_I2S are part of the ESP32 Arduino core.

## Tune the effect

The primary tuning constants are at the top of the sketch:

| Constant | Meaning | What to try |
|---|---|---|
| `AUDIO_QUIET_DBFS` | Sound level where transition starts | Raise (e.g. -55) if too sensitive; lower (e.g. -65) if not sensitive enough |
| `AUDIO_LOUD_DBFS` | Level of maximum cool/bright/fast effect | Lower (e.g. -45) if speech never gets fully blue/purple; raise if it maxes too easily |
| `AUDIO_ATTACK_S` | Time to respond to rising sound | 0.20–0.60s |
| `AUDIO_RELEASE_S` | Time to settle back to warm colors | 2.0–6.0s |
| `QUIET_CYCLES_PER_SECOND` | Warm oscillation frequency | 0.03–0.06Hz |
| `LOUD_CYCLES_PER_SECOND` | Cool oscillation frequency | 0.08–0.15Hz |
| `QUIET_BRIGHTNESS` | Quiet brightness (0–1) | 0.5–0.8 |
| `LOUD_BRIGHTNESS` | Maximum target brightness (0–1) | 0.8–1.0 |
| `BREATHING_AMOUNT` | Subtle brightness oscillation | 0–0.035 |
| `LIGHT_UPDATE_MS` | New target frequency | 400–800ms |
| `LIGHT_FADE_MS` | Hardware fade duration | 900–1800ms |
| `WARM_ORANGE`, `WARM_YELLOW`, `COOL_BLUE`, `COOL_PURPLE` | Color palette endpoints | Edit RGB values |

The sound values shown in the Serial Monitor are **dBFS**, not calibrated room dB SPL. With the microphone in its intended location, observe values for a quiet room and for normal conversation before choosing thresholds. A LIFX color bulb has one color zone: it mixes from a warm palette toward a cool palette rather than displaying both at once. Color mode generally produces less room illumination than the advertised white-light lumen output.

## Troubleshooting

- **No bulbs found:** Power-cycle the bulb. Check that it works in the LIFX app and both devices are on the same LAN, and multicast/broadcast or client-to-client traffic isn't blocked. Set a DHCP reservation for the bulb if selecting by IP.
- **No audio changes:** Check the I2S wiring and L/R-to-GND. Read `audio_dBFS` in the Serial Monitor while tapping the microphone. Adjust `AUDIO_QUIET_DBFS` and `AUDIO_LOUD_DBFS` based on readings.
- **Always blue/purple:** The room noise already exceeds `AUDIO_LOUD_DBFS`; raise both thresholds.
- **Always orange/yellow:** Lower `AUDIO_LOUD_DBFS` and/or `AUDIO_QUIET_DBFS`.
- **Bulb turns off from its app:** This sketch turns it on after first discovery, but won't intentionally turn it back on after a later manual app off; restart the ESP32 to resume the scene.
- **Wi-Fi frequently drops:** Make sure your 2.4GHz network is stable. The sketch attempts reconnects, but a reboot is the simplest recovery if network settings change.

## Protocol references

- LIFX LAN packet header: https://lan.developer.lifx.com/docs/packet-contents
- LIFX LAN discovery: https://lan.developer.lifx.com/docs/communicating-with-device
- LIFX LightSetColor: https://lan.developer.lifx.com/docs/changing-a-device
- Arduino-ESP32 I2S: https://docs.espressif.com/projects/arduino-esp32/en/latest/api/i2s.html
