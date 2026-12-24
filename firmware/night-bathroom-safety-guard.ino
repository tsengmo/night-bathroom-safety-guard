/*
 * 夜間如廁安全守護 Night Bathroom Safety Guard
 * ESP32 Arduino firmware
 *
 * Sensors:
 *   - Bed-exit pressure mat / FSR (analog or digital pressure switch)
 *   - HC-SR501 PIR motion sensor in hallway
 *   - Reed switch on bathroom door
 * Outputs:
 *   - Hallway night light (relay / MOSFET)
 *   - Optional buzzer
 *
 * Privacy: no camera, no microphone. Only state events are published.
 * Safety: assistive reminder only, not a medical device.
 *
 * Libraries: PubSubClient (Arduino Library Manager)
 * Board: ESP32 Dev Module
 */

#include <WiFi.h>
#include <PubSubClient.h>

// ===== User configuration (placeholders only — fill in before deployment) =====
const char* WIFI_SSID     = "YOUR_WIFI_SSID";
const char* WIFI_PASSWORD = "YOUR_WIFI_PASSWORD";
const char* MQTT_HOST     = "YOUR_MQTT_BROKER";  // e.g. broker host name or IP
const uint16_t MQTT_PORT  = 1883;
const char* MQTT_USER     = "";                  // leave empty if not required
const char* MQTT_PASS     = "";                  // leave empty if not required
const char* DEVICE_ID     = "night-bathroom-guard-01";

const char* TOPIC_STATE   = "home/night-bathroom/state";
const char* TOPIC_ALERT   = "home/night-bathroom/alert";
const char* TOPIC_CMD     = "home/night-bathroom/cmd";
const char* TOPIC_LWT     = "home/night-bathroom/availability";

// ===== Pins =====
const int PIN_PRESSURE_ADC = 34;  // pressure mat via voltage divider / FSR
const int PIN_PIR          = 27;  // HC-SR501 OUT
const int PIN_REED         = 26;  // reed switch to GND, INPUT_PULLUP
const int PIN_NIGHT_LIGHT  = 25;  // relay / MOSFET gate
const int PIN_BUZZER       = 33;  // optional active buzzer
const int PIN_STATUS_LED   = 2;   // onboard LED on many ESP32 boards

// ===== Tunable thresholds =====
const int PRESSURE_IN_BED_THRESHOLD = 900;   // ADC value; calibrate per mat
const unsigned long DWELL_TIMEOUT_MS    = 10UL * 60UL * 1000UL;  // 10 min
const unsigned long DWELL_WARN_MS       = 7UL  * 60UL * 1000UL;  // 7 min
const unsigned long NO_MOTION_TIMEOUT_MS = 3UL * 60UL * 1000UL;  // hallway
const unsigned long LIGHT_OFF_DELAY_MS   = 30UL * 1000UL;        // after return
const unsigned long PUBLISH_INTERVAL_MS  = 5000UL;
const unsigned long DEBOUNCE_MS          = 80UL;

WiFiClient wifiClient;
PubSubClient mqtt(wifiClient);

enum GuardState { STATE_IN_BED, STATE_EXITED, STATE_HALLWAY, STATE_IN_BATHROOM, STATE_RETURNING };
GuardState state = STATE_IN_BED;

bool inBed = true;
bool pirMotion = false;
bool doorOpen = false;
bool nightLightOn = false;
unsigned long bedExitAt = 0;
unsigned long bathroomEnterAt = 0;
unsigned long lastMotionAt = 0;
unsigned long returnToBedAt = 0;
unsigned long lastPublishAt = 0;
unsigned long lastReconnectAt = 0;
unsigned int tripsTonight = 0;
bool dwellWarnSent = false;
bool dwellAlertSent = false;
bool noMotionAlertSent = false;

const char* stateName(GuardState s) {
  switch (s) {
    case STATE_IN_BED:      return "in_bed";
    case STATE_EXITED:      return "bed_exit";
    case STATE_HALLWAY:     return "hallway";
    case STATE_IN_BATHROOM: return "in_bathroom";
    case STATE_RETURNING:   return "returning";
    default:                return "unknown";
  }
}

int computeRiskScore(unsigned long now) {
  int score = 10;
  if (!inBed) score += 18;
  if (state == STATE_HALLWAY) score += 10;
  if (tripsTonight >= 4) score += 18;
  else if (tripsTonight >= 3) score += 10;

  if (state == STATE_IN_BATHROOM && bathroomEnterAt > 0) {
    unsigned long dwell = now - bathroomEnterAt;
    if (dwell >= DWELL_TIMEOUT_MS) score += 45;
    else if (dwell >= DWELL_WARN_MS) score += 28;
    else score += (int)(dwell * 18UL / DWELL_TIMEOUT_MS);
  }
  if (!inBed && state == STATE_HALLWAY && lastMotionAt > 0 &&
      now - lastMotionAt >= NO_MOTION_TIMEOUT_MS) {
    score += 45;
  }
  if (score > 98) score = 98;
  if (score < 0) score = 0;
  return score;
}

void setNightLight(bool on) {
  if (nightLightOn == on) return;
  nightLightOn = on;
  digitalWrite(PIN_NIGHT_LIGHT, on ? HIGH : LOW);
  Serial.printf("[light] %s\n", on ? "ON" : "OFF");
}

void beep(unsigned int ms) {
  digitalWrite(PIN_BUZZER, HIGH);
  delay(ms);
  digitalWrite(PIN_BUZZER, LOW);
}

void publishJson(const char* topic, const String& payload, bool retained = false) {
  if (!mqtt.connected()) return;
  mqtt.publish(topic, payload.c_str(), retained);
  Serial.printf("[mqtt] %s %s\n", topic, payload.c_str());
}

void publishState(unsigned long now) {
  unsigned long dwellSec = (state == STATE_IN_BATHROOM && bathroomEnterAt > 0)
                             ? (now - bathroomEnterAt) / 1000UL : 0;
  int risk = computeRiskScore(now);
  String payload = "{";
  payload += "\"device\":\"" + String(DEVICE_ID) + "\",";
  payload += "\"state\":\"" + String(stateName(state)) + "\",";
  payload += "\"in_bed\":" + String(inBed ? "true" : "false") + ",";
  payload += "\"pir_motion\":" + String(pirMotion ? "true" : "false") + ",";
  payload += "\"door_open\":" + String(doorOpen ? "true" : "false") + ",";
  payload += "\"night_light\":" + String(nightLightOn ? "true" : "false") + ",";
  payload += "\"dwell_sec\":" + String(dwellSec) + ",";
  payload += "\"trips_tonight\":" + String(tripsTonight) + ",";
  payload += "\"risk_score\":" + String(risk) + ",";
  payload += "\"uptime_sec\":" + String(now / 1000UL);
  payload += "}";
  publishJson(TOPIC_STATE, payload, true);
}

void publishAlert(const char* type, const char* message, unsigned long now) {
  int risk = computeRiskScore(now);
  String payload = "{";
  payload += "\"device\":\"" + String(DEVICE_ID) + "\",";
  payload += "\"type\":\"" + String(type) + "\",";
  payload += "\"message\":\"" + String(message) + "\",";
  payload += "\"state\":\"" + String(stateName(state)) + "\",";
  payload += "\"risk_score\":" + String(risk) + ",";
  payload += "\"trips_tonight\":" + String(tripsTonight) + ",";
  payload += "\"uptime_sec\":" + String(now / 1000UL);
  payload += "}";
  publishJson(TOPIC_ALERT, payload, false);
}

void onMqttMessage(char* topic, byte* payload, unsigned int length) {
  String msg;
  for (unsigned int i = 0; i < length; i++) msg += (char)payload[i];
  Serial.printf("[mqtt-cmd] %s %s\n", topic, msg.c_str());
  // Simple commands: {"light":"on"} / {"light":"off"} / {"reset_trips":true}
  if (msg.indexOf("\"light\":\"on\"") >= 0) setNightLight(true);
  if (msg.indexOf("\"light\":\"off\"") >= 0) setNightLight(false);
  if (msg.indexOf("reset_trips") >= 0) tripsTonight = 0;
}

void connectWiFi() {
  if (WiFi.status() == WL_CONNECTED) return;
  Serial.printf("[wifi] connecting to %s\n", WIFI_SSID);
  WiFi.mode(WIFI_STA);
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
  unsigned long start = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - start < 20000UL) {
    delay(400);
    Serial.print(".");
  }
  Serial.println();
  if (WiFi.status() == WL_CONNECTED) {
    Serial.printf("[wifi] connected, IP=%s\n", WiFi.localIP().toString().c_str());
  } else {
    Serial.println("[wifi] connection failed, will retry");
  }
}

void connectMqtt() {
  if (mqtt.connected() || WiFi.status() != WL_CONNECTED) return;
  Serial.printf("[mqtt] connecting to %s:%u\n", MQTT_HOST, MQTT_PORT);
  bool ok;
  if (strlen(MQTT_USER) > 0) {
    ok = mqtt.connect(DEVICE_ID, MQTT_USER, MQTT_PASS, TOPIC_LWT, 1, true, "offline");
  } else {
    ok = mqtt.connect(DEVICE_ID, TOPIC_LWT, 1, true, "offline");
  }
  if (ok) {
    Serial.println("[mqtt] connected");
    mqtt.publish(TOPIC_LWT, "online", true);
    mqtt.subscribe(TOPIC_CMD);
    publishState(millis());
  } else {
    Serial.printf("[mqtt] failed, rc=%d\n", mqtt.state());
  }
}

bool readInBed() {
  // Average a few ADC samples to reduce noise from the pressure mat.
  long sum = 0;
  for (int i = 0; i < 8; i++) sum += analogRead(PIN_PRESSURE_ADC);
  int avg = (int)(sum / 8);
  return avg >= PRESSURE_IN_BED_THRESHOLD;
}

void setup() {
  Serial.begin(115200);
  delay(200);
  pinMode(PIN_PIR, INPUT);
  pinMode(PIN_REED, INPUT_PULLUP);
  pinMode(PIN_NIGHT_LIGHT, OUTPUT);
  pinMode(PIN_BUZZER, OUTPUT);
  pinMode(PIN_STATUS_LED, OUTPUT);
  digitalWrite(PIN_NIGHT_LIGHT, LOW);
  digitalWrite(PIN_BUZZER, LOW);
  analogReadResolution(12);

  inBed = readInBed();
  state = inBed ? STATE_IN_BED : STATE_EXITED;
  lastMotionAt = millis();

  mqtt.setServer(MQTT_HOST, MQTT_PORT);
  mqtt.setCallback(onMqttMessage);
  mqtt.setBufferSize(512);
  connectWiFi();
  connectMqtt();
  Serial.println("[boot] night-bathroom-safety-guard ready");
}

void loop() {
  unsigned long now = millis();

  if (WiFi.status() != WL_CONNECTED) connectWiFi();
  if (!mqtt.connected() && now - lastReconnectAt > 5000UL) {
    lastReconnectAt = now;
    connectMqtt();
  }
  mqtt.loop();

  // --- Read sensors with simple debounce for digital inputs ---
  static bool lastPir = false, lastDoor = false;
  static unsigned long pirChangedAt = 0, doorChangedAt = 0;
  bool pirRaw = digitalRead(PIN_PIR) == HIGH;
  bool doorRaw = digitalRead(PIN_REED) == HIGH;  // HIGH = magnet away = open
  if (pirRaw != lastPir) { lastPir = pirRaw; pirChangedAt = now; }
  if (doorRaw != lastDoor) { lastDoor = doorRaw; doorChangedAt = now; }
  if (now - pirChangedAt >= DEBOUNCE_MS) pirMotion = pirRaw;
  if (now - doorChangedAt >= DEBOUNCE_MS) doorOpen = doorRaw;
  bool nowInBed = readInBed();

  // --- Bed exit / return ---
  if (inBed && !nowInBed) {
    inBed = false;
    bedExitAt = now;
    lastMotionAt = now;
    tripsTonight++;
    dwellWarnSent = dwellAlertSent = noMotionAlertSent = false;
    state = STATE_EXITED;
    setNightLight(true);
    publishAlert("bed_exit", "Bed exit detected, night light on", now);
    publishState(now);
  } else if (!inBed && nowInBed) {
    inBed = true;
    returnToBedAt = now;
    state = STATE_RETURNING;
    publishAlert("returned_to_bed", "Returned to bed safely", now);
    publishState(now);
  }

  // --- Hallway motion ---
  if (!inBed && pirMotion) {
    lastMotionAt = now;
    if (state == STATE_EXITED) state = STATE_HALLWAY;
    setNightLight(true);
  }

  // --- Bathroom entry / exit via door reed switch ---
  static bool prevDoorOpen = false;
  if (!inBed && doorOpen && !prevDoorOpen && state != STATE_IN_BATHROOM) {
    state = STATE_IN_BATHROOM;
    bathroomEnterAt = now;
    dwellWarnSent = dwellAlertSent = false;
    publishAlert("bathroom_enter", "Entered bathroom, dwell timer started", now);
    publishState(now);
  }
  if (state == STATE_IN_BATHROOM && !doorOpen && prevDoorOpen) {
    // Door closed again: treat as leaving only after PIR sees hallway motion,
    // otherwise keep timing (door may be closed while still inside).
    Serial.println("[door] closed while in bathroom, dwell timer continues");
  }
  if (state == STATE_IN_BATHROOM && pirMotion && doorOpen &&
      now - bathroomEnterAt > 10000UL) {
    // Hallway motion after a reasonable dwell suggests the trip is ending.
    // Keep state until bed pressure returns; just refresh motion time.
    lastMotionAt = now;
  }
  prevDoorOpen = doorOpen;

  // --- Dwell timeout logic ---
  if (state == STATE_IN_BATHROOM && bathroomEnterAt > 0) {
    unsigned long dwell = now - bathroomEnterAt;
    if (dwell >= DWELL_WARN_MS && !dwellWarnSent) {
      dwellWarnSent = true;
      publishAlert("dwell_warn", "Bathroom dwell approaching timeout", now);
    }
    if (dwell >= DWELL_TIMEOUT_MS && !dwellAlertSent) {
      dwellAlertSent = true;
      publishAlert("dwell_timeout", "Bathroom dwell timeout, please check", now);
      beep(300);
    }
  }

  // --- No-motion in hallway (possible fall / stuck) ---
  if (!inBed && state == STATE_HALLWAY && !noMotionAlertSent &&
      now - lastMotionAt >= NO_MOTION_TIMEOUT_MS) {
    noMotionAlertSent = true;
    publishAlert("no_motion", "No hallway motion for too long, please check", now);
    beep(500);
  }

  // --- Light off delay after returning to bed ---
  if (state == STATE_RETURNING && now - returnToBedAt >= LIGHT_OFF_DELAY_MS) {
    state = STATE_IN_BED;
    bathroomEnterAt = 0;
    setNightLight(false);
    publishState(now);
  }

  // --- Status LED heartbeat / alert blink ---
  int risk = computeRiskScore(now);
  digitalWrite(PIN_STATUS_LED, risk >= 70 ? ((now / 250) % 2) : (mqtt.connected() ? HIGH : LOW));

  // --- Periodic state publish ---
  if (now - lastPublishAt >= PUBLISH_INTERVAL_MS) {
    lastPublishAt = now;
    publishState(now);
  }

  delay(50);
}
