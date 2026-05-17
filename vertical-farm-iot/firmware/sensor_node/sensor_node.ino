/**********************************************************************************
 *  Automated Vertical Farming System with IoT Monitoring
 *
 *  Hardware:
 *  - ESP32
 *  - BME280 air temperature / humidity / pressure sensor
 *  - LM393 light sensor
 *  - Analogue soil moisture sensor
 *  - Relay-driven water pump
 *
 *  Setup dashboard:
 *  1. Hold BOOT for 3 seconds while waking the board.
 *  2. Connect to Wi-Fi network: VerticalFarm-Dashboard
 *  3. Open: http://192.168.4.1
 **********************************************************************************/

#include <Arduino.h>
#include <Wire.h>
#include <WiFi.h>
#include <WebServer.h>
#include <Preferences.h>
#include <PubSubClient.h>
#include <Adafruit_BME280.h>

/* ===================== GPIO CONFIG ===================== */
constexpr uint8_t SOIL_PIN = 34;
constexpr uint8_t LIGHT_PIN = 32;
constexpr uint8_t RELAY_PIN = 26;
constexpr uint8_t I2C_SDA = 21;
constexpr uint8_t I2C_SCL = 22;
constexpr uint8_t BOOT_BUTTON_PIN = 0;
constexpr uint8_t LED_PIN = 2;

constexpr bool RELAY_ACTIVE_LOW = true;

/* ===================== NETWORK CONFIG ===================== */
// WiFi credentials are kept in config.h (excluded from git for security).
// Copy config.example.h to config.h and fill in your own SSID and password.
#include "config.h"
const char* MQTT_HOST = "broker.hivemq.com";
constexpr int MQTT_PORT = 1883;

const char* SETUP_AP_NAME = "VerticalFarm-Dashboard";

/* ===================== TIMINGS ===================== */
constexpr unsigned long LONG_PRESS_TIME_MS = 3000;
constexpr unsigned long SETUP_TIMEOUT_MS = 300000UL;
constexpr unsigned long WIFI_TIMEOUT_MS = 20000;
constexpr unsigned long WIFI_RETRY_DELAY_MS = 1500;
constexpr uint8_t WIFI_CONNECT_ATTEMPTS = 3;

/* ===================== CALIBRATION ===================== */
constexpr int DRY_ADC =3223;
constexpr int WET_ADC = 986;

/* ===================== OBJECTS ===================== */
WebServer server(80);
Preferences pref;
WiFiClient espClient;
PubSubClient mqtt(espClient);
Adafruit_BME280 bme;

struct FarmSettings {
  int moistureThreshold = 30;
  int pumpRuntime =2;
  int sleepTime = 1;
  bool sleepInMinutes = true;
};

struct SensorReadings {
  float airTemp = 0;
  float humidity = 0;
  float pressure = 0;
  int moisture = 0;
  int brightness = 0;
};

FarmSettings settings;
SensorReadings readings;

bool bmeOK = false;
bool pumpRunning = false;

/* ===================== HARDWARE HELPERS ===================== */
void setPump(bool on) {
  pumpRunning = on;
  digitalWrite(RELAY_PIN, RELAY_ACTIVE_LOW ? !on : on);
  Serial.print("Pump -> ");
  Serial.println(on ? "ON" : "OFF");
}

int readMoisturePercent() {
  int raw = analogRead(SOIL_PIN);
  int pct = map(raw, DRY_ADC, WET_ADC, 0, 100);
  return constrain(pct, 0, 100);
}

int readBrightnessPercent() {
  // LM393 output is inverted: high raw value means darker light level.
  int raw = analogRead(LIGHT_PIN);
  int pct = map(raw, 4095, 0, 0, 100);
  return constrain(pct, 0, 100);
}

void readAllSensors() {
  if (bmeOK) {
    readings.airTemp = bme.readTemperature();
    readings.humidity = bme.readHumidity();
    readings.pressure = bme.readPressure() / 100.0F;
  } else {
    readings.airTemp = 0;
    readings.humidity = 0;
    readings.pressure = 0;
  }

  readings.moisture = readMoisturePercent();
  readings.brightness = readBrightnessPercent();
}

void printAllReadings() {
  Serial.println("--------------------------");
  Serial.printf("Air Temp:   %.1f C\n", readings.airTemp);
  Serial.printf("Humidity:   %.1f %%\n", readings.humidity);
  Serial.printf("Pressure:   %.1f hPa\n", readings.pressure);
  Serial.printf("Brightness: %d %%\n", readings.brightness);
  Serial.printf("Moisture:   %d %%\n", readings.moisture);
}

bool wokeFromButton() {
  esp_sleep_wakeup_cause_t reason = esp_sleep_get_wakeup_cause();

  if (reason == ESP_SLEEP_WAKEUP_EXT0) {
    Serial.println("Wakeup: BOOT button");
    return true;
  }

  if (reason == ESP_SLEEP_WAKEUP_TIMER) {
    Serial.println("Wakeup: timer");
  }

  return false;
}

bool setupButtonHeld() {
  if (digitalRead(BOOT_BUTTON_PIN) != LOW) {
    return false;
  }

  Serial.println("Setup button detected - keep holding for dashboard");
  unsigned long pressStart = millis();

  while (digitalRead(BOOT_BUTTON_PIN) == LOW) {
    if (millis() - pressStart > LONG_PRESS_TIME_MS) {
      return true;
    }
    delay(10);
  }

  Serial.println("Short press ignored");
  return false;
}

/* ===================== SETTINGS ===================== */
void loadSettings() {
  pref.begin("farm", false);
  settings.moistureThreshold = pref.getInt("moisture", settings.moistureThreshold);
  settings.pumpRuntime = pref.getInt("runtime", settings.pumpRuntime);
  settings.sleepTime = pref.getInt("sleep", settings.sleepTime);
  settings.sleepInMinutes = pref.getBool("unit", settings.sleepInMinutes);
}

void saveSettings() {
  pref.putInt("moisture", settings.moistureThreshold);
  pref.putInt("runtime", settings.pumpRuntime);
  pref.putInt("sleep", settings.sleepTime);
  pref.putBool("unit", settings.sleepInMinutes);
}

/* ===================== WIFI + MQTT ===================== */
bool waitForWiFiConnection() {
  unsigned long start = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - start < WIFI_TIMEOUT_MS) {
    delay(500);
    Serial.print(".");
  }

  return WiFi.status() == WL_CONNECTED;
}

bool connectWiFi() {
  if (WiFi.status() == WL_CONNECTED) {
    return true;
  }

  Serial.print("WiFi connecting");
  WiFi.mode(WIFI_STA);
  WiFi.persistent(false);
  WiFi.setAutoReconnect(true);
  WiFi.begin(WIFI_SSID, WIFI_PASS);

  for (uint8_t attempt = 1; attempt <= WIFI_CONNECT_ATTEMPTS; attempt++) {
    if (attempt > 1) {
      Serial.printf("\nWiFi retry %u/%u", attempt, WIFI_CONNECT_ATTEMPTS);
      WiFi.disconnect(false);
      delay(WIFI_RETRY_DELAY_MS);
      WiFi.reconnect();
    }

    if (waitForWiFiConnection()) {
      Serial.print(" OK ");
      Serial.println(WiFi.localIP());
      return true;
    }
  }

  Serial.println(" failed");
  return false;
}

bool connectMQTT() {
  if (mqtt.connected()) {
    return true;
  }

  mqtt.setServer(MQTT_HOST, MQTT_PORT);
  String clientId = "farm-" + String((uint32_t)ESP.getEfuseMac(), HEX);

  if (mqtt.connect(clientId.c_str())) {
    Serial.println("MQTT connected");
    return true;
  }

  Serial.println("MQTT connect failed");
  return false;
}

void publishToMQTT() {
  if (!connectMQTT()) {
    return;
  }

  char buf[16];
  dtostrf(readings.airTemp, 4, 1, buf);
  mqtt.publish("farm/sensor/temperature", buf);

  dtostrf(readings.humidity, 4, 1, buf);
  mqtt.publish("farm/sensor/humidity", buf);

  dtostrf(readings.pressure, 6, 1, buf);
  mqtt.publish("farm/sensor/pressure", buf);

  snprintf(buf, sizeof(buf), "%d", readings.brightness);
  mqtt.publish("farm/sensor/light", buf);

  snprintf(buf, sizeof(buf), "%d", readings.moisture);
  mqtt.publish("farm/sensor/moisture", buf);

  Serial.println("Sensor data published to MQTT");
}

/* ===================== DASHBOARD ===================== */
String dashboardPage() {
  String page = R"rawliteral(
<!DOCTYPE html>
<html lang="en">
<head>
  <meta charset="UTF-8">
  <meta name="viewport" content="width=device-width, initial-scale=1">
  <title>Vertical Farm Dashboard</title>
  <style>
    :root {
      --bg: #08130f;
      --panel: #10231b;
      --panel-2: #173327;
      --line: rgba(255,255,255,.11);
      --text: #f4fff9;
      --muted: #9db8aa;
      --accent: #47d982;
      --accent-2: #58c7f3;
      --warn: #ffcf5a;
      --danger: #ff6b6b;
      --shadow: 0 18px 45px rgba(0,0,0,.28);
    }

    * { box-sizing: border-box; }

    body {
      margin: 0;
      min-height: 100vh;
      color: var(--text);
      font-family: Inter, ui-sans-serif, system-ui, -apple-system, BlinkMacSystemFont, "Segoe UI", sans-serif;
      background:
        radial-gradient(circle at 15% 15%, rgba(71,217,130,.20), transparent 30%),
        radial-gradient(circle at 85% 0%, rgba(88,199,243,.16), transparent 28%),
        linear-gradient(145deg, #06100c 0%, #0d1915 52%, #07110e 100%);
    }

    .shell {
      width: min(1120px, calc(100% - 28px));
      margin: 0 auto;
      padding: 24px 0 32px;
    }

    header {
      display: flex;
      align-items: flex-end;
      justify-content: space-between;
      gap: 16px;
      margin-bottom: 18px;
    }

    h1, h2, p { margin: 0; }

    h1 {
      font-size: clamp(2rem, 5vw, 4.6rem);
      line-height: .95;
      max-width: 720px;
    }

    .subtitle {
      color: var(--muted);
      margin-top: 12px;
      font-size: 1rem;
    }

    .status-pill {
      border: 1px solid var(--line);
      background: rgba(16,35,27,.72);
      border-radius: 999px;
      padding: 10px 14px;
      color: var(--muted);
      white-space: nowrap;
      box-shadow: var(--shadow);
    }

    .status-pill strong { color: var(--accent); }

    .grid {
      display: grid;
      grid-template-columns: repeat(12, 1fr);
      gap: 14px;
    }

    .metric, .panel {
      border: 1px solid var(--line);
      background: linear-gradient(180deg, rgba(23,51,39,.95), rgba(13,29,23,.96));
      box-shadow: var(--shadow);
    }

    .metric {
      grid-column: span 3;
      min-height: 158px;
      border-radius: 8px;
      padding: 18px;
      position: relative;
      overflow: hidden;
    }

    .metric::after {
      content: "";
      position: absolute;
      inset: auto 18px 18px 18px;
      height: 7px;
      border-radius: 999px;
      background: linear-gradient(90deg, var(--accent), var(--accent-2));
      opacity: .72;
      transform-origin: left;
      transform: scaleX(var(--fill, .5));
    }

    .metric small {
      display: block;
      color: var(--muted);
      font-weight: 700;
      text-transform: uppercase;
      letter-spacing: .08em;
      font-size: .72rem;
    }

    .metric strong {
      display: block;
      margin-top: 22px;
      font-size: clamp(2rem, 8vw, 3.8rem);
      line-height: .85;
    }

    .metric > span {
      color: var(--muted);
      display: block;
      margin-top: 12px;
      font-size: .95rem;
    }

    .panel {
      border-radius: 8px;
      padding: 20px;
    }

    .settings-panel { grid-column: span 7; }
    .actions-panel { grid-column: span 5; }

    .panel h2 {
      font-size: 1.15rem;
      margin-bottom: 16px;
    }

    form {
      display: grid;
      grid-template-columns: repeat(2, minmax(0, 1fr));
      gap: 14px;
    }

    label {
      display: grid;
      gap: 7px;
      color: var(--muted);
      font-size: .9rem;
      font-weight: 700;
    }

    input, select {
      width: 100%;
      min-height: 44px;
      border: 1px solid var(--line);
      border-radius: 7px;
      background: rgba(255,255,255,.08);
      color: var(--text);
      padding: 10px 12px;
      font: inherit;
      outline: none;
    }

    select option { color: #07110e; }

    input:focus, select:focus {
      border-color: rgba(71,217,130,.7);
      box-shadow: 0 0 0 3px rgba(71,217,130,.16);
    }

    button {
      min-height: 44px;
      border: 0;
      border-radius: 7px;
      background: var(--accent);
      color: #06100c;
      font: inherit;
      font-weight: 800;
      cursor: pointer;
      transition: transform .15s ease, filter .15s ease;
    }

    button:hover { filter: brightness(1.06); transform: translateY(-1px); }

    .save-btn { grid-column: 1 / -1; }

    .action-row {
      display: grid;
      grid-template-columns: 1fr auto;
      gap: 10px;
      margin-bottom: 14px;
    }

    .pump-btn {
      background: var(--accent-2);
      padding: 0 18px;
    }

    .note {
      color: var(--muted);
      line-height: 1.55;
      font-size: .95rem;
    }

    .health {
      display: grid;
      gap: 10px;
      margin-top: 18px;
    }

    .health div {
      display: flex;
      justify-content: space-between;
      gap: 12px;
      padding: 10px 0;
      border-top: 1px solid var(--line);
      color: var(--muted);
    }

    .health strong { color: var(--text); }
    .danger { color: var(--danger); }

    @media (max-width: 850px) {
      header { align-items: flex-start; flex-direction: column; }
      .metric { grid-column: span 6; }
      .settings-panel, .actions-panel { grid-column: 1 / -1; }
    }

    @media (max-width: 540px) {
      .shell { width: min(100% - 18px, 1120px); padding-top: 14px; }
      .metric { grid-column: 1 / -1; min-height: 138px; }
      form, .action-row { grid-template-columns: 1fr; }
      .pump-btn { width: 100%; }
    }
  </style>
</head>
<body>
  <main class="shell">
    <header>
      <div>
        <h1>Vertical Farm</h1>
        <p class="subtitle">Live crop environment dashboard hosted directly from the ESP32.</p>
      </div>
      <div class="status-pill">Access point <strong>online</strong></div>
    </header>

    <section class="grid">
      <article class="metric" id="moistureCard">
        <small>Soil moisture</small>
        <strong><span id="moisture">--</span>%</strong>
        <span id="moistureHint">Reading sensor</span>
      </article>
      <article class="metric" id="tempCard">
        <small>Air temperature</small>
        <strong><span id="temp">--</span>C</strong>
        <span>BME280 climate reading</span>
      </article>
      <article class="metric" id="humidityCard">
        <small>Humidity</small>
        <strong><span id="hum">--</span>%</strong>
        <span>Grow area relative humidity</span>
      </article>
      <article class="metric" id="lightCard">
        <small>Light level</small>
        <strong><span id="light">--</span>%</strong>
        <span>LM393 brightness estimate</span>
      </article>

      <section class="panel settings-panel">
        <h2>Automation settings</h2>
        <form action="/save" method="get">
          <label>Moisture threshold (%)
            <input type="number" name="moisture" min="5" max="80" value="{MOISTURE}">
          </label>
          <label>Pump runtime (seconds)
            <input type="number" name="runtime" min="1" max="60" value="{RUNTIME}">
          </label>
          <label>Sleep time
            <input type="number" name="sleep" min="1" max="240" value="{SLEEP}">
          </label>
          <label>Sleep unit
            <select name="unit">
              <option value="min" {MIN_SELECTED}>Minutes</option>
              <option value="hr" {HR_SELECTED}>Hours</option>
            </select>
          </label>
          <button class="save-btn" type="submit">Save settings and restart</button>
        </form>
      </section>

      <section class="panel actions-panel">
        <h2>Manual control</h2>
        <div class="action-row">
          <label>Test pump duration
            <input id="pumpSeconds" type="number" min="1" max="20" value="3">
          </label>
          <button class="pump-btn" type="button" onclick="runPump()">Run pump</button>
        </div>
        <p class="note">The dashboard refreshes sensor values every two seconds. Setup mode exits automatically after five minutes to protect battery life.</p>
        <div class="health">
          <div><span>Pressure</span><strong><span id="pres">--</span> hPa</strong></div>
          <div><span>BME280</span><strong id="bmeState">--</strong></div>
          <div><span>Pump</span><strong id="pumpState">--</strong></div>
          <div><span>Saved threshold</span><strong>{MOISTURE}%</strong></div>
        </div>
      </section>
    </section>
  </main>

  <script>
    const threshold = {MOISTURE};

    function setFill(id, value) {
      const el = document.getElementById(id);
      if (el) el.style.setProperty('--fill', Math.max(0, Math.min(100, value)) / 100);
    }

    function setText(id, value) {
      document.getElementById(id).textContent = value;
    }

    function updateDashboard() {
      fetch('/data')
        .then(response => response.json())
        .then(data => {
          setText('temp', Number(data.temp).toFixed(1));
          setText('hum', Number(data.hum).toFixed(1));
          setText('pres', Number(data.pres).toFixed(1));
          setText('light', data.light);
          setText('moisture', data.moisture);
          setText('bmeState', data.bme ? 'Connected' : 'Not detected');
          setText('pumpState', data.pump ? 'Running' : 'Idle');
          setText('moistureHint', data.moisture < threshold ? 'Below threshold - watering needed' : 'Healthy moisture level');

          setFill('moistureCard', data.moisture);
          setFill('tempCard', Math.min(100, data.temp * 3));
          setFill('humidityCard', data.hum);
          setFill('lightCard', data.light);

          document.getElementById('moistureHint').className = data.moisture < threshold ? 'danger' : '';
        })
        .catch(() => {
          setText('pumpState', 'Connection lost');
        });
    }

    function runPump() {
      const seconds = document.getElementById('pumpSeconds').value || 3;
      fetch('/pump?seconds=' + encodeURIComponent(seconds))
        .then(() => updateDashboard());
    }

    updateDashboard();
    setInterval(updateDashboard, 2000);
  </script>
</body>
</html>
)rawliteral";

  page.replace("{MOISTURE}", String(settings.moistureThreshold));
  page.replace("{RUNTIME}", String(settings.pumpRuntime));
  page.replace("{SLEEP}", String(settings.sleepTime));
  page.replace("{MIN_SELECTED}", settings.sleepInMinutes ? "selected" : "");
  page.replace("{HR_SELECTED}", settings.sleepInMinutes ? "" : "selected");
  return page;
}

String readingsJson() {
  readAllSensors();

  String json = "{";
  json += "\"temp\":" + String(readings.airTemp, 1) + ",";
  json += "\"hum\":" + String(readings.humidity, 1) + ",";
  json += "\"pres\":" + String(readings.pressure, 1) + ",";
  json += "\"light\":" + String(readings.brightness) + ",";
  json += "\"moisture\":" + String(readings.moisture) + ",";
  json += "\"threshold\":" + String(settings.moistureThreshold) + ",";
  json += "\"runtime\":" + String(settings.pumpRuntime) + ",";
  json += "\"sleep\":" + String(settings.sleepTime) + ",";
  json += "\"sleepUnit\":\"" + String(settings.sleepInMinutes ? "min" : "hr") + "\",";
  json += "\"pump\":" + String(pumpRunning ? "true" : "false") + ",";
  json += "\"bme\":" + String(bmeOK ? "true" : "false");
  json += "}";
  return json;
}

void handleSave() {
  settings.moistureThreshold = constrain(server.arg("moisture").toInt(), 5, 80);
  settings.pumpRuntime = constrain(server.arg("runtime").toInt(), 1, 60);
  settings.sleepTime = constrain(server.arg("sleep").toInt(), 1, 240);
  settings.sleepInMinutes = server.arg("unit") == "min";

  saveSettings();

  server.send(200, "text/html",
    "<!doctype html><meta name='viewport' content='width=device-width,initial-scale=1'>"
    "<body style='margin:0;background:#08130f;color:#f4fff9;font-family:Arial,sans-serif;display:grid;place-items:center;min-height:100vh'>"
    "<main style='text-align:center'><h1>Settings saved</h1><p>The ESP32 is restarting now.</p></main></body>");

  delay(1500);
  ESP.restart();
}

void handlePumpTest() {
  int seconds = constrain(server.arg("seconds").toInt(), 1, 20);
  server.send(200, "application/json", "{\"status\":\"running\"}");

  setPump(true);
  delay(seconds * 1000UL);
  setPump(false);
}

void configureDashboardRoutes() {
  server.on("/", []() {
    server.send(200, "text/html", dashboardPage());
  });

  server.on("/data", []() {
    server.send(200, "application/json", readingsJson());
  });

  server.on("/save", handleSave);
  server.on("/pump", handlePumpTest);

  server.onNotFound([]() {
    server.sendHeader("Location", "/", true);
    server.send(302, "text/plain", "");
  });
}

void startSetupMode(bool restartOnTimeout = true) {
  Serial.println("Entering setup dashboard...");
  digitalWrite(LED_PIN, HIGH);

  WiFi.mode(WIFI_AP_STA);
  WiFi.softAP(SETUP_AP_NAME);

  Serial.print("Connect to WiFi: ");
  Serial.println(SETUP_AP_NAME);
  Serial.print("Open dashboard: http://");
  Serial.println(WiFi.softAPIP());

  configureDashboardRoutes();
  server.begin();

  unsigned long startTime = millis();
  while (millis() - startTime <= SETUP_TIMEOUT_MS) {
    server.handleClient();
    delay(2);
  }

  Serial.println("Setup timeout");
  WiFi.softAPdisconnect(true);
  digitalWrite(LED_PIN, LOW);

  if (restartOnTimeout) {
    Serial.println("Restarting");
    ESP.restart();
  }
}

/* ===================== MAIN PROGRAM ===================== */
void waterIfNeeded() {
  if (readings.moisture >= settings.moistureThreshold) {
    Serial.println("Soil OK - no watering");
    return;
  }

  Serial.printf("Soil dry (%d%%) - watering %ds\n", readings.moisture, settings.pumpRuntime);
  setPump(true);
  delay(settings.pumpRuntime * 1000UL);
  setPump(false);

  if (mqtt.connected()) {
    mqtt.publish("farm/pump/status", "FIRED");
  }
}

void enterDeepSleep() {
  Serial.println("Sleep...");

  if (settings.sleepInMinutes) {
    esp_sleep_enable_timer_wakeup(settings.sleepTime * 60ULL * 1000000ULL);
  } else {
    esp_sleep_enable_timer_wakeup(settings.sleepTime * 3600ULL * 1000000ULL);
  }

  esp_sleep_enable_ext0_wakeup(GPIO_NUM_0, 0);
  Serial.flush();
  esp_deep_sleep_start();
}

void setup() {
  Serial.begin(115200);
  delay(300);
  Serial.println();
  Serial.println("==== Vertical Farm System ====");

  pinMode(RELAY_PIN, OUTPUT);
  pinMode(LED_PIN, OUTPUT);
  pinMode(BOOT_BUTTON_PIN, INPUT_PULLUP);
  digitalWrite(LED_PIN, LOW);
  setPump(false);

  Wire.begin(I2C_SDA, I2C_SCL);
  bmeOK = bme.begin(0x76) || bme.begin(0x77);
  Serial.println(bmeOK ? "BME280 OK" : "WARN: BME280 not found");

  loadSettings();

  bool buttonWake = wokeFromButton();
  if (buttonWake || digitalRead(BOOT_BUTTON_PIN) == LOW) {
    if (setupButtonHeld()) {
      startSetupMode();
    }
  }

  readAllSensors();
  printAllReadings();

  bool wifiConnected = connectWiFi();
  if (wifiConnected) {
    publishToMQTT();
  }

  waterIfNeeded();

  if (!wifiConnected) {
    Serial.println("Home WiFi unavailable - opening fallback access point dashboard");
    startSetupMode(false);
  }

  delay(300);
  if (mqtt.connected()) {
    mqtt.disconnect();
  }
  WiFi.disconnect(true);

  enterDeepSleep();
}

void loop() {
}