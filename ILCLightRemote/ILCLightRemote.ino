/*
  ELEGOO ESP-WROOM-32 (ESP32 Dev Module) + DORHEA 38 kHz IR kit
  HX-M121 receiver: 3V3 -> VCC, GND -> GND, GPIO27 <- DAT.
  HX-53 transmitter: GPIO26 -> DAT, GND -> GND, leave VCC open.
  Use one stock, resistor-limited HX-53 on GPIO26. Keep both GPIOs at 3.3 V.
  Uses the ESP32 Arduino core's RMT peripheral, Bluetooth Classic and flash.

  USB Serial Monitor, 115200 baud, Newline:
    RED          Try one color. A learned button overrides the built-in preset.
    WHITE 10     Send ten full frames back-to-back. Count defaults to one.
    RAINBOW 3    Send three frames per color, ending on white.
    CANCEL       Stop a running test or cancel USB learning.
    TEST IR      Face the clear transmitter LED toward the black receiver.
    LEARN RED    Then tap the original remote's red button once.
    LIST         Show presets and learned names. Learned buttons survive power loss.
  Android: pair with ILC-Lights and send RED over Bluetooth Classic SPP.
*/

#include <Arduino.h>
#include <BluetoothSerial.h>
#include <Preferences.h>
#include <esp32-hal-rmt.h>
#include <nvs.h>

#if !defined(CONFIG_IDF_TARGET_ESP32) || !defined(CONFIG_BT_SPP_ENABLED)
#error "Select ESP32 Dev Module for the original ESP-WROOM-32 with Bluetooth Classic."
#endif

constexpr int RX_PIN = 27;
constexpr int TX_PIN = 26;
constexpr uint32_t TICK_HZ = 1000000;  // One RMT tick per microsecond.
constexpr uint32_t CARRIER_HZ = 38000;
constexpr uint16_t FRAME_GAP_US = 15000;
// Only the silence between copies is shortened. Keep the original receive
// threshold and the final quiet time so the receiver can finish its echo.
constexpr uint16_t REPEAT_GAP_US = 1000;
constexpr uint32_t COLOR_HOLD_MS = 750;
static_assert(REPEAT_GAP_US > 0 && REPEAT_GAP_US <= 32767, "RMT gaps must fit a 15-bit duration.");
constexpr uint32_t LEARN_MS = 15000;
constexpr size_t CAPACITY = 128;  // Two 64-symbol RMT blocks per channel.
constexpr size_t MIN_MARKS = 8;   // Ignore brief interference and short repeat frames.
constexpr char CODE_STORE[] = "ilc_ir_v1";
constexpr char DEVICE_NAME[] = "ILC-Lights";

// iLC Practical Series II captures, in the order the bits go over the air.
// https://github.com/irplus-remote/irplus-codes.github.io/issues/528
// These are trial presets for the E26 bulbs. LEARN overrides them individually.
constexpr struct {
  const char *name;
  uint32_t bits;
} COLORS[] = {
  {"RED",    0x00FF6897},
  {"ORANGE", 0x00FF38C7},
  {"YELLOW", 0x00FF4AB5},
  {"GREEN",  0x00FF9867},
  {"BLUE",   0x00FFB04F},
  {"INDIGO", 0x00FF7A85},
  {"VIOLET", 0x00FF10EF},
  {"WHITE",  0x00FF52AD}
};
constexpr size_t COLOR_COUNT = sizeof(COLORS) / sizeof(COLORS[0]);

BluetoothSerial phone;
Preferences codes;
rmt_data_t incoming[CAPACITY];
rmt_data_t outgoing[CAPACITY];
size_t received;
String learning;
uint32_t learnStarted;
bool bluetoothReady;
bool receiverReady;
bool controllerReady;

bool listenForFrame() {
  received = CAPACITY;
  return rmtReadAsync(RX_PIN, incoming, &received);
}

// HX-M121 DAT goes low during a burst. Store the opposite polarity for
// playback on the HX-53, where a HIGH mark drives the LED through DAT.
size_t prepareFrame() {
  if (received >= CAPACITY) return 0;  // A full buffer may be truncated.

  size_t marks = 0;
  for (size_t i = 0; i < received * 2; ++i) {
    const rmt_data_t &symbol = incoming[i / 2];
    bool high = (i % 2 == 0) ? symbol.level0 : symbol.level1;
    uint16_t us = (i % 2 == 0) ? symbol.duration0 : symbol.duration1;
    if (us == 0) break;  // RMT end marker
    if (high && marks == 0) continue;  // Discard any initial idle time.
    if (us < 80) return 0;
    if (high) {
      outgoing[marks - 1].duration1 = us;
    } else {
      if (us >= FRAME_GAP_US || marks >= CAPACITY) return 0;
      rmt_data_t &pulse = outgoing[marks++];
      pulse.level0 = HIGH;
      pulse.duration0 = us;
      pulse.level1 = LOW;
      pulse.duration1 = 0;
    }
  }
  if (marks < MIN_MARKS) return 0;
  outgoing[marks - 1].duration1 = FRAME_GAP_US;
  return marks;
}

void pollReceiver() {
  if (!learning.isEmpty() && millis() - learnStarted >= LEARN_MS) {
    Serial.println("TIMEOUT - no usable frame. Try LEARN again.");
    learning = "";
  }
  if (!receiverReady || !rmtReceiveCompleted(RX_PIN)) return;

  if (!learning.isEmpty()) {
    size_t marks = prepareFrame();
    if (marks > 0) {
      size_t bytes = marks * sizeof(rmt_data_t);
      if (codes.putBytes(learning.c_str(), outgoing, bytes) == bytes) {
        Serial.printf("SAVED %s (%u bursts)\r\n", learning.c_str(), unsigned(marks));
      } else {
        Serial.println("ERROR - could not save to flash.");
      }
      learning = "";
    }
  }
  // Keep the receiver armed, discarding traffic outside a learning window.
  receiverReady = listenForFrame();
  if (!receiverReady) {
    learning = "";
    Serial.println("ERROR - IR receiver stopped. Reset the board.");
  }
}

// Check the optical path with a distinctive pattern, independent of learned
// codes. Only run while idle so the receiver cannot save the test as a button.
void testIR(Stream &port) {
  pollReceiver();
  if (!receiverReady) {
    port.println("ERROR - IR receiver unavailable. Reset the board.");
    return;
  }

  constexpr uint16_t gaps[] = {700, 1700, 1700, 700, 1700, 700, 700, 1700, FRAME_GAP_US};
  constexpr size_t count = sizeof(gaps) / sizeof(gaps[0]);
  for (size_t i = 0; i < count; ++i) {
    outgoing[i].level0 = HIGH;
    outgoing[i].duration0 = 700;
    outgoing[i].level1 = LOW;
    outgoing[i].duration1 = gaps[i];
  }
  if (!rmtWrite(TX_PIN, outgoing, count, RMT_WAIT_FOR_EVER)) {
    port.println("ERROR - IR transmission failed.");
    return;
  }

  // Allow time for demodulation and the RX interrupt after the last burst.
  uint32_t started = millis();
  while (!rmtReceiveCompleted(RX_PIN)) {
    if (millis() - started >= 80) {
      port.println("IR FAIL - no signal. Face the boards toward each other and check wiring.");
      return;
    }
    delay(1);
  }

  bool matched = prepareFrame() == count;
  for (size_t i = 0; matched && i < count; ++i) {
    // The demodulator can lengthen a burst and shorten the following gap.
    matched = abs(int(outgoing[i].duration0) - 700) <= 300 &&
              abs(int(outgoing[i].duration1) - gaps[i]) <= 300;
  }
  pollReceiver();  // Re-arm after consuming the test frame.
  if (!receiverReady) {
    port.println("ERROR - IR receiver could not restart. Reset the board.");
    return;
  }
  port.println(matched ? "IR PASS - test pattern received."
                       : "IR FAIL - unexpected pattern. Adjust alignment and retry.");
}

void listCodes(Stream &port) {
  String presets = "PRESETS";
  for (const auto &color : COLORS) {
    presets += " ";
    presets += color.name;
  }
  port.println(presets);
  nvs_iterator_t it = nullptr;
  esp_err_t status = nvs_entry_find("nvs", CODE_STORE, NVS_TYPE_BLOB, &it);
  String names = "LEARNED";
  while (status == ESP_OK) {
    nvs_entry_info_t info;
    status = nvs_entry_info(it, &info);
    if (status != ESP_OK) break;
    names += " ";
    names += info.key;
    status = nvs_entry_next(&it);
  }
  nvs_release_iterator(it);
  if (status != ESP_ERR_NVS_NOT_FOUND) {
    port.println("ERROR - could not read the code list.");
    return;
  }
  if (names == "LEARNED") names += " (none)";
  port.println(names);
}

size_t buildNecFrame(uint32_t bits) {
  outgoing[0] = {9000, HIGH, 4500, LOW};
  for (int i = 0; i < 32; ++i) {
    const bool one = bits & (0x80000000UL >> i);
    outgoing[i + 1] = {560, HIGH, one ? 1690U : 560U, LOW};
  }
  outgoing[33] = {560, HIGH, FRAME_GAP_US, LOW};
  return 34;
}

// One job owns outgoing at a time. Service the terminals between hardware
// writes so even a long transmission can be canceled from either terminal.
struct Transmission {
  Stream *port = nullptr;
  String name;
  uint16_t requested;
  uint16_t sent;
  size_t marks;
  size_t colorIndex;
  bool holding;
  uint32_t started;
  uint32_t holdStarted;

  void report(const String &message) {
    Serial.println(message);
    if (port != &Serial && phone.hasClient()) port->println(message);
  }

  size_t loadFrame(String &source) {
    if (codes.isKey(name.c_str())) {
      size_t bytes = codes.getBytesLength(name.c_str());
      if (bytes < MIN_MARKS * sizeof(rmt_data_t) || bytes > sizeof(outgoing) ||
          bytes % sizeof(rmt_data_t) != 0 ||
          codes.getBytes(name.c_str(), outgoing, bytes) != bytes) {
        report("ERROR - unreadable code " + name + ". Learn it again.");
        return 0;
      }
      source = "learned";
      return bytes / sizeof(rmt_data_t);
    }
    for (const auto &color : COLORS) {
      if (name == color.name) {
        char description[32];
        snprintf(description, sizeof(description), "preset NEC 0x%08lX", (unsigned long)color.bits);
        source = description;
        return buildNecFrame(color.bits);
      }
    }
    report("UNKNOWN " + name + " - use LIST or learn it over USB.");
    return 0;
  }

  void prepare(const String &button) {
    name = button;
    sent = 0;
    holding = false;
    String source;
    marks = loadFrame(source);
    if (!marks) {
      port = nullptr;
      return;
    }
    // Original ESP32 lacks finite RMT hardware loops. Pack complete frames
    // into one buffer, then reuse it without flash reads or per-copy logging.
    const size_t copies = min(size_t(requested), CAPACITY / marks);
    outgoing[marks - 1].duration1 = REPEAT_GAP_US;
    for (size_t i = 1; i < copies; ++i) {
      memcpy(outgoing + i * marks, outgoing, marks * sizeof(rmt_data_t));
    }
    String message = "TX " + name + " x" + String(requested) + " | " + source +
                     " | " + String(CARRIER_HZ / 1000) + " kHz | " + String(marks) + " bursts/frame";
    if (requested > 1) message += " | gap " + String(REPEAT_GAP_US) + " us";
    report(message);
    started = millis();
  }

  void start(const String &button, uint16_t count, Stream &terminal) {
    port = &terminal;
    requested = count;
    // Preserve a previously learned RAINBOW button. TEST COLORS always sweeps.
    bool sweep = button == "TEST COLORS" || (button == "RAINBOW" && !codes.isKey("RAINBOW"));
    colorIndex = sweep ? 0 : COLOR_COUNT;
    if (sweep) prepare(COLORS[0].name);
    else prepare(button);
  }

  void reportCount(const char *status) {
    report(String(status) + " " + name + " " + String(sent) + "/" + String(requested) +
           " frames in " + String(millis() - started) + " ms");
  }

  void cancel() {
    if (holding) report("CANCELED after " + name);
    else reportCount("CANCELED");
    port = nullptr;
  }

  void poll() {
    if (!port) return;
    if (holding) {
      if (millis() - holdStarted < COLOR_HOLD_MS) return;
      prepare(COLORS[++colorIndex].name);
      if (!port) return;
    }
    const size_t remaining = requested - sent;
    const size_t copies = min(remaining, CAPACITY / marks);
    const size_t length = copies * marks;
    if (copies == remaining) outgoing[length - 1].duration1 = FRAME_GAP_US;
    if (!rmtWrite(TX_PIN, outgoing, length, RMT_WAIT_FOR_EVER)) {
      reportCount("ERROR - IR transmission failed after");
      port = nullptr;
      return;
    }
    sent += copies;
    if (sent < requested) return;

    reportCount("SENT");
    if (colorIndex + 1 < COLOR_COUNT) {
      holding = true;
      holdStarted = millis();
    } else {
      if (colorIndex < COLOR_COUNT) report("DONE - seven colors and white.");
      port = nullptr;
    }
  }
};

Transmission tx;

bool parseCount(const String &argument, uint16_t &count) {
  uint32_t value = 0;
  for (char c : argument) {
    if (c < '0' || c > '9') return false;
    value = value * 10 + (c - '0');
    if (value > UINT16_MAX) return false;
  }
  if (value == 0) return false;
  count = value;
  return true;
}

bool validName(const String &name) {
  if (name.isEmpty() || name.length() > 15) return false;
  if (name == "HELP" || name == "LIST" || name == "LEARN" || name == "CANCEL") return false;
  for (char c : name) {
    if (!(c >= 'A' && c <= 'Z') && !(c >= '0' && c <= '9') && c != '_') return false;
  }
  return true;
}

void startTest(const String &line, Stream &port) {
  const bool sweep = line == "TEST COLORS" || line.startsWith("TEST COLORS ");
  const int split = line.indexOf(' ', sweep ? strlen("TEST COLORS") : 0);
  String name = split < 0 ? line : line.substring(0, split);
  if (!sweep && !validName(name)) {
    port.println("Invalid command. Send HELP.");
    return;
  }
  uint16_t count = 1;
  if (split >= 0) {
    String argument = line.substring(split + 1);
    argument.trim();
    if (!parseCount(argument, count)) {
      port.println("ERROR - use one whole count from 1 to 65535, e.g. RED 5.");
      return;
    }
  }
  tx.start(name, count, port);
}

void runCommand(String line, Stream &port) {
  line.trim();
  line.toUpperCase();
  if (line.isEmpty()) return;
  if (line == "HELP") {
    port.println("RED ORANGE YELLOW GREEN BLUE INDIGO VIOLET WHITE | LIST shows learned overrides.");
    port.println("NAME [N] sends N full frames (1-65535, default 1). Try RED 5 or WHITE.");
    port.println("RAINBOW [N] or TEST COLORS [N] sends N frames of each color, ending on white.");
    port.println("CANCEL stops transmission | TEST IR checks the IR link | USB: LEARN name, CANCEL");
  } else if (line == "LIST") {
    listCodes(port);
  } else if (line == "CANCEL" && tx.port) {
    if (tx.port != &port && &port == &phone) port.println("Canceling USB transmission.");
    tx.cancel();
  } else if (tx.port) {
    port.println("BUSY - sending " + tx.name + ". Send CANCEL to stop.");
  } else if (line == "CANCEL" && &port == &Serial) {
    learning = "";
    port.println("Learning canceled.");
  } else if (!learning.isEmpty()) {
    port.println("BUSY - learning " + learning + ". Wait or send CANCEL over USB.");
  } else if (line == "TEST IR") {
    testIR(port);
  } else if (line == "LEARN" || line.startsWith("LEARN ")) {
    if (&port != &Serial) {
      port.println("Use USB Serial Monitor to learn buttons.");
      return;
    }
    String name = line.substring(5);
    name.trim();
    if (!validName(name)) {
      port.println("Use LEARN name with 1-15 letters, digits or underscores. Example: LEARN RED");
      return;
    }
    pollReceiver();  // Drain an earlier button press or our own IR echo.
    if (!receiverReady) {
      port.println("ERROR - IR receiver unavailable. Reset the board.");
      return;
    }
    learning = name;
    learnStarted = millis();
    port.println("READY " + name + " - tap that remote button once within 15 seconds.");
  } else {
    startTest(line, port);
  }
}

// Separate line buffers prevent USB and Bluetooth fragments from mixing.
struct CommandLine {
  String text;
  bool overflow = false;

  void poll(Stream &port) {
    while (port.available()) {
      int c = port.read();
      if (c < 0) return;
      if (c == '\r' || c == '\n') {
        if (overflow) port.println("ERROR - command too long or invalid.");
        else runCommand(text, port);
        text = "";
        overflow = false;
        return;
      }
      if (c == '\t') c = ' ';
      if (c < 32 || c > 126 || text.length() >= 48) overflow = true;
      else if (!overflow) text += char(c);
    }
  }
};

CommandLine usbLine, phoneLine;

void setup() {
  Serial.begin(115200);
  if (!codes.begin(CODE_STORE, false)) {
    Serial.println("ERROR - could not open flash storage.");
    return;
  }
  // Core 4.0.0 passes the third argument to ESP-IDF's polarity_active_low.
  // false modulates the HIGH bursts and leaves the LEDs off between them.
  if (!rmtInit(TX_PIN, RMT_TX_MODE, RMT_MEM_NUM_BLOCKS_2, TICK_HZ) ||
      !rmtSetEOT(TX_PIN, LOW) ||
      !rmtSetCarrier(TX_PIN, true, false, CARRIER_HZ, 0.33f) ||
      !rmtInit(RX_PIN, RMT_RX_MODE, RMT_MEM_NUM_BLOCKS_2, TICK_HZ) ||
      !rmtSetRxMaxThreshold(RX_PIN, FRAME_GAP_US) || !listenForFrame()) {
    Serial.println("ERROR - IR initialization failed. Reset the board.");
    return;
  }
  receiverReady = true;
  controllerReady = true;
  phone.enableSSP();
  if (phone.begin(DEVICE_NAME)) {
    bluetoothReady = true;
    Serial.println("Bluetooth Classic ready: ILC-Lights");
  } else {
    Serial.println("Bluetooth failed. USB commands are still available.");
  }
  Serial.println("HX-53 TX on GPIO26, HX-M121 RX on GPIO27. Use Newline at 115200 baud.");
  Serial.println("Aim the transmitter at the bulb. Try RED, WHITE 5 or RAINBOW. Send HELP for commands.");
}

void loop() {
  if (controllerReady) {
    pollReceiver();
    usbLine.poll(Serial);
    if (bluetoothReady && phone.hasClient()) phoneLine.poll(phone);
    else phoneLine = CommandLine{};
    tx.poll();
    if (tx.port && !tx.holding) return;  // Start the next batch without a sleep.
  }
  delay(2);
}
