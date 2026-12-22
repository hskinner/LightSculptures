/*
  LIFX Sound Sculpture — ESP32 + INMP441 + LIFX Wi-Fi color bulb

  Requirements:
    - Classic ESP32-WROOM-32 development board
    - Arduino-ESP32 board package 3.x (provides ESP_I2S.h)
    - INMP441 microphone: VDD=3V3, GND=GND, SCK=GPIO26,
                         WS=GPIO25, SD=GPIO33, L/R=GND
    - One LIFX LAN-compatible color bulb on the same 2.4GHz LAN

  The bulb has its own mains-powered E26 socket. The ESP32 is powered
  separately from a 5V USB supply. NO mains wiring connects to the ESP32.

  Behavior:
    Quiet:  slow organic motion between orange and yellow.
    Loud:   faster organic motion between blue and purple.
    Between: mixes the two palettes without crossing through green.
    Brightness increases gently as sound becomes louder.

  LIFX LAN protocol: UDP port 56700, GetService 2, StateService 3,
  SetPower 21, LightSetColor 102. No cloud API token required.
*/

#include <Arduino.h>
#include <WiFi.h>
#include <WiFiUdp.h>
#include <ESP_I2S.h>
#include <math.h>
#include <string.h>

// ==========================================================================
// USER SETTINGS — these are the main values to experiment with
// ==========================================================================

const char *WIFI_SSID     = "Unsecured Network";
const char *WIFI_PASSWORD = "PantsDigStash550";

// Optional: set to an IP like "192.168.1.42" to pick one particular bulb.
// Leave empty to use the first LIFX bulb that answers discovery.
const char *PREFERRED_BULB_IP = "";

// Typical INMP441 speech levels vary a lot with microphone placement.
// Watch the printed "audio_dBFS" values and adjust these accordingly.
// At or below AUDIO_QUIET_DBFS => warm palette. At or above LOUD => cool.
constexpr float AUDIO_QUIET_DBFS = -60.0f;
constexpr float AUDIO_LOUD_DBFS  = -36.0f;
constexpr float AUDIO_CURVE      = 1.0f;      // >1: less reactive to softer sounds
constexpr float AUDIO_ATTACK_S  = 0.30f;     // Rise: smaller = quicker response
constexpr float AUDIO_RELEASE_S = 3.50f;     // Fall: larger = calmer decay

// One complete color oscillation takes ~25s when quiet, ~9s when loud.
constexpr float QUIET_CYCLES_PER_SECOND = 0.040f;
constexpr float LOUD_CYCLES_PER_SECOND  = 0.110f;

// LIFX HSBK brightness, from 0.0 to 1.0. These are NOT measured lumens.
constexpr float QUIET_BRIGHTNESS = 0.63f;
constexpr float LOUD_BRIGHTNESS  = 0.93f;
constexpr float BREATHING_AMOUNT = 0.025f;   // Very subtle breathing/pulsing

// Bulb performs the fade itself. Sending 2 messages/s is gentle on Wi-Fi.
constexpr uint32_t LIGHT_UPDATE_MS = 500;
constexpr uint32_t LIGHT_FADE_MS   = 1300;
constexpr uint32_t DEBUG_PRINT_MS  = 2000;

// Edit the RGB values to adjust the hue and saturation of each endpoint.
// These are *palette* RGB values; actual brightness is set separately above.

struct Rgb {
  float r, g, b;
};

struct Hsv {
  float hueDegrees, saturation;
};

const Rgb WARM_ORANGE = {255,  96,  12};
const Rgb WARM_YELLOW = {255, 204,  30};
const Rgb COOL_BLUE   = { 36,  78, 244};
const Rgb COOL_PURPLE = {160,  47, 223};

// ==========================================================================
// HARDWARE / NETWORK CONFIGURATION (usually no changes needed)
// ==========================================================================

constexpr int MIC_BCLK_PIN = 26;
constexpr int MIC_WS_PIN   = 25;
constexpr int MIC_SD_PIN   = 33;
constexpr int MIC_SAMPLE_RATE = 16000;
constexpr int MIC_SAMPLES_PER_BLOCK = 256;  // ~16ms at 16kHz

constexpr uint16_t LIFX_PORT = 56700;
constexpr uint16_t LOCAL_UDP_PORT = 56701;
constexpr uint32_t DISCOVERY_INTERVAL_MS = 5000;
constexpr uint32_t REDISCOVERY_INTERVAL_MS = 60000;
constexpr uint32_t WIFI_RECONNECT_INTERVAL_MS = 5000;
constexpr uint16_t LIFX_KELVIN = 3500; // Most relevant when color saturation is 0
constexpr float PI2 = 6.28318530718f;

I2SClass microphone;
WiFiUDP udp;

// LIFX state. 8-byte target is [6-byte bulb serial, 0x00, 0x00].
IPAddress bulbIP;
uint8_t bulbTarget[8] = {0};
bool bulbFound = false;
IPAddress preferredIP;
bool usePreferredIP = false;
uint8_t lifxSequence = 0;

const uint32_t LIFX_SOURCE = 0x51415337UL; // Arbitrary, nonzero, non-one

uint32_t lastDiscoveryMs = 0;
uint32_t lastWifiTryMs = 0;
uint32_t lastLightMs = 0;
uint32_t lastAudioMs = 0;
uint32_t lastDebugMs = 0;

float audioDbfs = -120.0f;
float audioTarget = 0.0f;
float audioSmooth = 0.0f;   // Current activity level, 0..1
float phaseRadians = 0.0f;

// ==========================================================================
// SMALL MATH HELPERS
// ==========================================================================

float clamp01(float v) {
  return fmaxf(0.0f, fminf(1.0f, v));
}

float lerpFloat(float a, float b, float t) {
  return a + (b - a) * t;
}

Rgb lerpRgb(Rgb a, Rgb b, float t) {
  return {
    lerpFloat(a.r, b.r, t),
    lerpFloat(a.g, b.g, t),
    lerpFloat(a.b, b.b, t)
  };
}

// Convert the interpolated RGB palette into the H/S values required by LIFX.
// V is intentionally ignored: brightness comes from the audio level.

Hsv paletteRgbToHs(Rgb color) {
  const float r = color.r / 255.0f;
  const float g = color.g / 255.0f;
  const float b = color.b / 255.0f;

  const float maxC = fmaxf(r, fmaxf(g, b));
  const float minC = fminf(r, fminf(g, b));
  const float delta = maxC - minC;

  const float sat = (maxC > 0.0f) ? delta / maxC : 0.0f;

  float hue = 0.0f;

  if (delta > 0.00001f) {
    if (maxC == r) {
      hue = 60.0f * fmodf((g - b) / delta, 6.0f);
    } else if (maxC == g) {
      hue = 60.0f * ((b - r) / delta + 2.0f);
    } else {
      hue = 60.0f * ((r - g) / delta + 4.0f);
    }
  }

  if (hue < 0.0f) {
    hue += 360.0f;
  }

  return {hue, sat};
}

// ==========================================================================
// LIFX LAN PACKET ENCODING — intentionally no external LIFX library needed
// ==========================================================================

void putU16(uint8_t *p, uint16_t value) {
  p[0] = uint8_t(value);
  p[1] = uint8_t(value >> 8);
}

void putU32(uint8_t *p, uint32_t value) {
  p[0] = uint8_t(value);
  p[1] = uint8_t(value >> 8);
  p[2] = uint8_t(value >> 16);
  p[3] = uint8_t(value >> 24);
}

uint16_t getU16(const uint8_t *p) {
  return uint16_t(p[0]) | (uint16_t(p[1]) << 8);
}

uint32_t getU32(const uint8_t *p) {
  return uint32_t(p[0]) |
         (uint32_t(p[1]) << 8) |
         (uint32_t(p[2]) << 16) |
         (uint32_t(p[3]) << 24);
}

void makeLifxHeader(
    uint8_t *packet,
    uint16_t packetSize,
    uint16_t type,
    bool broadcast
) {
  memset(packet, 0, packetSize);

  putU16(packet + 0, packetSize);

  // Protocol=1024, addressable=1, tagged=1 only for broadcast discovery.
  putU16(packet + 2, broadcast ? 0x3400 : 0x1400);

  putU32(packet + 4, LIFX_SOURCE);

  if (!broadcast) {
    memcpy(packet + 8, bulbTarget, sizeof(bulbTarget));
  }

  packet[23] = lifxSequence++;

  putU16(packet + 32, type);

  // No ACK or response for frequent lighting updates.
}

bool transmitLifx(
    IPAddress ip,
    const uint8_t *packet,
    size_t size
) {
  if (!udp.beginPacket(ip, LIFX_PORT)) {
    return false;
  }

  udp.write(packet, size);

  return udp.endPacket() == 1;
}

IPAddress subnetBroadcast() {
  IPAddress addr = WiFi.localIP();
  IPAddress mask = WiFi.subnetMask();
  IPAddress result;

  for (int i = 0; i < 4; ++i) {
    result[i] = addr[i] | uint8_t(~mask[i]);
  }

  return result;
}

void discoverBulb() {
  uint8_t packet[36];

  makeLifxHeader(
    packet,
    sizeof(packet),
    2 /* GetService */,
    true
  );

  IPAddress broadcast = subnetBroadcast();

  transmitLifx(broadcast, packet, sizeof(packet));

  Serial.printf(
    "Searching for LIFX bulb via %s\n",
    broadcast.toString().c_str()
  );
}

void sendPowerOn() {
  if (!bulbFound) {
    return;
  }

  uint8_t packet[38];

  makeLifxHeader(
    packet,
    sizeof(packet),
    21 /* SetPower */,
    false
  );

  putU16(packet + 36, 65535);

  transmitLifx(bulbIP, packet, sizeof(packet));
}

void sendColor(
    float hueDegrees,
    float saturation,
    float brightness
) {
  if (!bulbFound) {
    return;
  }

  uint8_t packet[49];

  makeLifxHeader(
    packet,
    sizeof(packet),
    102 /* LightSetColor */,
    false
  );

  packet[36] = 0; // Reserved byte

  const uint16_t hue16 =
      uint16_t((hueDegrees / 360.0f) * 65536.0f) % 65536;

  putU16(packet + 37, hue16);

  putU16(
    packet + 39,
    uint16_t(clamp01(saturation) * 65535.0f)
  );

  putU16(
    packet + 41,
    uint16_t(clamp01(brightness) * 65535.0f)
  );

  putU16(packet + 43, LIFX_KELVIN);
  putU32(packet + 45, LIGHT_FADE_MS);

  transmitLifx(bulbIP, packet, sizeof(packet));
}

void pollDiscoveryReplies() {
  int packetSize;
  uint8_t packet[128];

  while ((packetSize = udp.parsePacket()) > 0) {
    const IPAddress sender = udp.remoteIP();

    if (packetSize > int(sizeof(packet))) {
      while (udp.available()) {
        udp.read();
      }
      continue;
    }

    int count = udp.read(packet, sizeof(packet));

    if (count < 41 || getU16(packet + 0) > count) {
      continue;
    }

    if (getU16(packet + 32) != 3 /* StateService */) {
      continue;
    }

    if (packet[36] != 1 /* UDP service */) {
      continue;
    }

    if (getU32(packet + 37) != LIFX_PORT) {
      continue;
    }

    if (usePreferredIP && sender != preferredIP) {
      continue;
    }

    // If a bulb has already been selected, ignore other bulbs.
    if (bulbFound &&
        memcmp(packet + 8, bulbTarget, 6) != 0) {
      continue;
    }

    const bool newlyFound = !bulbFound;

    bulbIP = sender;
    memcpy(bulbTarget, packet + 8, 8);

    bulbFound = true;

    if (newlyFound) {
      Serial.printf(
        "Found LIFX at %s (serial %02X:%02X:%02X:%02X:%02X:%02X)\n",
        bulbIP.toString().c_str(),
        bulbTarget[0],
        bulbTarget[1],
        bulbTarget[2],
        bulbTarget[3],
        bulbTarget[4],
        bulbTarget[5]
      );

      sendPowerOn();

      // Show color immediately.
      lastLightMs = millis() - LIGHT_UPDATE_MS;
    }
  }
}

// ==========================================================================
// MICROPHONE: block RMS -> dBFS -> gently smoothed activity 0..1
// ==========================================================================

void readSoundLevel() {
  int32_t samples[MIC_SAMPLES_PER_BLOCK];

  const size_t bytesRead =
      microphone.readBytes((char *)samples, sizeof(samples));

  const size_t n = bytesRead / sizeof(samples[0]);

  if (n == 0) {
    return;
  }

  // INMP441 has 24 significant bits stored MSB-first in each 32-bit sample.
  // Remove DC offset so a microphone bias doesn't register as sound.

  float sum = 0.0f;
  float sumSquares = 0.0f;

  for (size_t i = 0; i < n; ++i) {
    const float x =
        float(samples[i] >> 8) / 8388608.0f;

    sum += x;
    sumSquares += x * x;
  }

  const float mean = sum / float(n);

  const float variance = fmaxf(
    0.0f,
    sumSquares / float(n) - mean * mean
  );

  const float rms = sqrtf(variance);

  audioDbfs = 20.0f * log10f(
    fmaxf(0.00000001f, rms)
  );

  const float span =
      AUDIO_LOUD_DBFS - AUDIO_QUIET_DBFS;

  const float normalized = clamp01(
    (audioDbfs - AUDIO_QUIET_DBFS) / span
  );

  audioTarget = powf(normalized, AUDIO_CURVE);

  const uint32_t now = millis();

  const float elapsedS =
      (lastAudioMs == 0)
          ? (float(n) / MIC_SAMPLE_RATE)
          : fminf(
              0.25f,
              (now - lastAudioMs) / 1000.0f
            );

  lastAudioMs = now;

  const float tau =
      (audioTarget > audioSmooth)
          ? AUDIO_ATTACK_S
          : AUDIO_RELEASE_S;

  const float alpha =
      1.0f - expf(
        -elapsedS / fmaxf(0.01f, tau)
      );

  audioSmooth +=
      (audioTarget - audioSmooth) * alpha;
}

// ==========================================================================
// ORGANIC LIGHTING ANIMATION
// ==========================================================================

void updateLight() {
  const uint32_t now = millis();

  const float dt =
      (lastLightMs == 0)
          ? 0.0f
          : (now - lastLightMs) / 1000.0f;

  lastLightMs = now;

  // Phase accumulates rather than being tied to clock time.
  // This lets sound smoothly change the animation speed without
  // sudden jumps in color.

  const float speed = lerpFloat(
    QUIET_CYCLES_PER_SECOND,
    LOUD_CYCLES_PER_SECOND,
    audioSmooth
  );

  phaseRadians += PI2 * speed * dt;

  if (phaseRadians > PI2 * 100.0f) {
    phaseRadians = fmodf(
      phaseRadians,
      PI2 * 100.0f
    );
  }

  // Two slightly different waves give each palette a natural,
  // non-mechanical rhythm instead of a perfectly repeated fade.

  const float warmWave =
      0.5f + 0.5f * sinf(
        phaseRadians +
        0.28f * sinf(phaseRadians * 0.31f + 0.7f)
      );

  const float coolWave =
      0.5f + 0.5f * sinf(
        phaseRadians * 0.88f +
        1.1f +
        0.24f * sinf(phaseRadians * 0.43f)
      );

  const Rgb warm = lerpRgb(
    WARM_ORANGE,
    WARM_YELLOW,
    clamp01(warmWave)
  );

  const Rgb cool = lerpRgb(
    COOL_BLUE,
    COOL_PURPLE,
    clamp01(coolWave)
  );

  // Blend in RGB rather than interpolating the hue angle,
  // which could accidentally travel through green/cyan.

  const float paletteMix = audioSmooth;

  const Rgb output = lerpRgb(
    warm,
    cool,
    paletteMix
  );

  const Hsv hsv = paletteRgbToHs(output);

  float brightness = lerpFloat(
    QUIET_BRIGHTNESS,
    LOUD_BRIGHTNESS,
    audioSmooth
  );

  brightness +=
      BREATHING_AMOUNT *
      sinf(phaseRadians * 0.47f + 0.9f);

  brightness = clamp01(brightness);

  sendColor(
    hsv.hueDegrees,
    hsv.saturation,
    brightness
  );
}

// ==========================================================================
// APP INITIALIZATION
// ==========================================================================

void setup() {
  Serial.begin(115200);

  delay(200);

  Serial.println(
    "\nLIFX Sound Sculpture starting..."
  );

  if (AUDIO_LOUD_DBFS <= AUDIO_QUIET_DBFS) {
    Serial.println(
      "ERROR: AUDIO_LOUD_DBFS must exceed AUDIO_QUIET_DBFS"
    );

    while (true) {
      delay(1000);
    }
  }

  if (strlen(PREFERRED_BULB_IP) != 0) {
    usePreferredIP =
        preferredIP.fromString(PREFERRED_BULB_IP);

    if (!usePreferredIP) {
      Serial.println(
        "WARNING: invalid PREFERRED_BULB_IP; using first bulb"
      );
    }
  }

  microphone.setPins(
    MIC_BCLK_PIN,
    MIC_WS_PIN,
    -1,
    MIC_SD_PIN
  );

  if (!microphone.begin(
        I2S_MODE_STD,
        MIC_SAMPLE_RATE,
        I2S_DATA_BIT_WIDTH_32BIT,
        I2S_SLOT_MODE_MONO,
        I2S_STD_SLOT_LEFT
      )) {
    Serial.println(
      "ERROR: INMP441 I2S initialization failed"
    );

    while (true) {
      delay(1000);
    }
  }

  Serial.println("Microphone initialized");

  WiFi.mode(WIFI_STA);
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);

  Serial.print("Joining Wi-Fi");

  while (WiFi.status() != WL_CONNECTED) {
    delay(400);
    Serial.print(".");
  }

  Serial.printf(
    "\nWi-Fi connected: %s\n",
    WiFi.localIP().toString().c_str()
  );

  if (!udp.begin(LOCAL_UDP_PORT)) {
    Serial.println(
      "ERROR: could not bind UDP socket"
    );

    while (true) {
      delay(1000);
    }
  }

  discoverBulb();

  lastDiscoveryMs = millis();
}

void loop() {
  // Read sound frequently (~16ms per block).
  // No audio leaves the ESP32.

  readSoundLevel();

  const uint32_t now = millis();

  if (WiFi.status() != WL_CONNECTED) {
    if (now - lastWifiTryMs >=
        WIFI_RECONNECT_INTERVAL_MS) {

      lastWifiTryMs = now;

      Serial.println(
        "Wi-Fi disconnected; reconnecting..."
      );

      WiFi.reconnect();
    }

    return;
  }

  pollDiscoveryReplies();

  const uint32_t discoveryPeriod =
      bulbFound
          ? REDISCOVERY_INTERVAL_MS
          : DISCOVERY_INTERVAL_MS;

  if (now - lastDiscoveryMs >= discoveryPeriod) {
    lastDiscoveryMs = now;

    discoverBulb();
  }

  if (bulbFound &&
      now - lastLightMs >= LIGHT_UPDATE_MS) {

    updateLight();
  }

  if (now - lastDebugMs >= DEBUG_PRINT_MS) {
    lastDebugMs = now;

    Serial.printf(
      "audio_dBFS=%6.1f  target=%.2f  smoothed=%.2f  bulb=%s\n",
      audioDbfs,
      audioTarget,
      audioSmooth,
      bulbFound
          ? bulbIP.toString().c_str()
          : "searching"
    );
  }
}