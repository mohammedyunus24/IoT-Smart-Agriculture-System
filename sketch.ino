#include <WiFi.h>
#include <PubSubClient.h>
#include <DHTesp.h>
#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>

// ---------------- Pins ----------------
#define SOIL_PIN       34
#define LIGHT_PIN      35
#define DHT_PIN        15
#define RELAY_PIN      26
#define OLED_SDA       21
#define OLED_SCL       22

// ---------------- Settings ----------------
#define SCREEN_WIDTH   128
#define SCREEN_HEIGHT  64
#define OLED_RESET     -1
#define SOIL_DRY_RAW   3200  // Calibrate for a real sensor
#define SOIL_WET_RAW   1300  // Calibrate for a real sensor
#define DRY_THRESHOLD  35    // Start irrigation below this percentage
#define WET_THRESHOLD  55    // Stop irrigation above this percentage
#define SAMPLE_MS      2000

// Wokwi virtual Wi-Fi. For real hardware, replace with your own network
// credentials locally. Do not publish real passwords to GitHub.
const char* WIFI_SSID = "Wokwi-GUEST";
const char* WIFI_PASS = "";

const char* MQTT_HOST = "broker.hivemq.com";
const uint16_t MQTT_PORT = 1883;
const char* MQTT_TOPIC = "yunus/smart-agriculture/telemetry";

DHTesp dht;
Adafruit_SSD1306 display(SCREEN_WIDTH, SCREEN_HEIGHT, &Wire, OLED_RESET);
WiFiClient wifiClient;
PubSubClient mqtt(wifiClient);

struct SensorData {
  int soilRaw = 0;
  int soilPercent = 0;
  int lightRaw = 0;
  float temperature = NAN;
  float humidity = NAN;
  bool pumpOn = false;
};

SensorData data;
SemaphoreHandle_t dataMutex;
TaskHandle_t sensorTaskHandle;
TaskHandle_t displayTaskHandle;
TaskHandle_t networkTaskHandle;

int clampInt(int value, int low, int high) {
  if (value < low) return low;
  if (value > high) return high;
  return value;
}

int soilPercentFromRaw(int raw) {
  // Larger ADC values are treated as drier. Adjust the two calibration
  // constants after measuring your actual sensor in dry and wet soil.
  int percent = map(raw, SOIL_DRY_RAW, SOIL_WET_RAW, 0, 100);
  return clampInt(percent, 0, 100);
}

void connectWiFi() {
  if (WiFi.status() == WL_CONNECTED) return;
  WiFi.mode(WIFI_STA);
  WiFi.begin(WIFI_SSID, WIFI_PASS);
  Serial.print("Connecting to Wi-Fi");
  unsigned long start = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - start < 15000) {
    delay(300);
    Serial.print(".");
  }
  Serial.println();
  if (WiFi.status() == WL_CONNECTED) {
    Serial.print("Wi-Fi connected. IP: ");
    Serial.println(WiFi.localIP());
  } else {
    Serial.println("Wi-Fi not connected; local monitoring continues.");
  }
}

void connectMQTT() {
  if (mqtt.connected() || WiFi.status() != WL_CONNECTED) return;
  mqtt.setServer(MQTT_HOST, MQTT_PORT);
  String clientId = "SmartAgri-" + String((uint32_t)ESP.getEfuseMac(), HEX);
  if (mqtt.connect(clientId.c_str())) {
    Serial.println("MQTT connected.");
  } else {
    Serial.print("MQTT connection failed, state=");
    Serial.println(mqtt.state());
  }
}

void publishTelemetry(const SensorData& s) {
  if (!mqtt.connected()) return;
  char payload[180];
  snprintf(payload, sizeof(payload),
           "{\"soil_percent\":%d,\"soil_raw\":%d,\"temperature_c\":%.1f,"
           "\"humidity_percent\":%.1f,\"light_raw\":%d,\"pump\":\"%s\"}",
           s.soilPercent, s.soilRaw, s.temperature, s.humidity,
           s.lightRaw, s.pumpOn ? "ON" : "OFF");
  mqtt.publish(MQTT_TOPIC, payload);
}

void sensorTask(void* parameter) {
  for (;;) {
    SensorData next;
    next.soilRaw = analogRead(SOIL_PIN);
    next.soilPercent = soilPercentFromRaw(next.soilRaw);
    next.lightRaw = analogRead(LIGHT_PIN);

    TempAndHumidity th = dht.getTempAndHumidity();
    next.temperature = th.temperature;
    next.humidity = th.humidity;

    // Hysteresis avoids rapid relay switching near the threshold.
    bool previousPump = false;
    if (xSemaphoreTake(dataMutex, pdMS_TO_TICKS(100)) == pdTRUE) {
      previousPump = data.pumpOn;
      xSemaphoreGive(dataMutex);
    }
    next.pumpOn = previousPump;
    if (next.soilPercent < DRY_THRESHOLD) next.pumpOn = true;
    if (next.soilPercent > WET_THRESHOLD) next.pumpOn = false;

    digitalWrite(RELAY_PIN, next.pumpOn ? HIGH : LOW);

    if (xSemaphoreTake(dataMutex, pdMS_TO_TICKS(100)) == pdTRUE) {
      data = next;
      xSemaphoreGive(dataMutex);
    }

    Serial.printf("Soil: %d%% (raw %d) | Temp: %.1f C | Humidity: %.1f%% | Light ADC: %d | Pump: %s\n",
                  next.soilPercent, next.soilRaw, next.temperature,
                  next.humidity, next.lightRaw, next.pumpOn ? "ON" : "OFF");
    vTaskDelay(pdMS_TO_TICKS(SAMPLE_MS));
  }
}

void displayTask(void* parameter) {
  for (;;) {
    SensorData snapshot;
    if (xSemaphoreTake(dataMutex, pdMS_TO_TICKS(100)) == pdTRUE) {
      snapshot = data;
      xSemaphoreGive(dataMutex);
    }

    display.clearDisplay();
    display.setTextSize(1);
    display.setTextColor(SSD1306_WHITE);
    display.setCursor(0, 0);
    display.println("SMART AGRICULTURE");
    display.println("----------------");
    display.printf("Soil: %d%%\n", snapshot.soilPercent);
    display.printf("Temp: %.1f C\n", snapshot.temperature);
    display.printf("Humidity: %.1f%%\n", snapshot.humidity);
    display.printf("Light ADC: %d\n", snapshot.lightRaw);
    display.printf("Pump: %s\n", snapshot.pumpOn ? "ON" : "OFF");
    display.display();

    vTaskDelay(pdMS_TO_TICKS(1000));
  }
}

void networkTask(void* parameter) {
  for (;;) {
    connectWiFi();
    if (WiFi.status() == WL_CONNECTED) {
      connectMQTT();
      mqtt.loop();

      SensorData snapshot;
      if (xSemaphoreTake(dataMutex, pdMS_TO_TICKS(100)) == pdTRUE) {
        snapshot = data;
        xSemaphoreGive(dataMutex);
      }
      publishTelemetry(snapshot);
    }
    vTaskDelay(pdMS_TO_TICKS(5000));
  }
}

void setup() {
  Serial.begin(115200);
  delay(300);
  analogReadResolution(12);
  pinMode(RELAY_PIN, OUTPUT);
  digitalWrite(RELAY_PIN, LOW);

  dht.setup(DHT_PIN, DHTesp::DHT22);
  Wire.begin(OLED_SDA, OLED_SCL);

  if (!display.begin(SSD1306_SWITCHCAPVCC, 0x3C)) {
    Serial.println("OLED not found. Check SDA/SCL and address 0x3C.");
  } else {
    display.clearDisplay();
    display.setTextColor(SSD1306_WHITE);
    display.setTextSize(1);
    display.setCursor(0, 0);
    display.println("Smart Agriculture");
    display.println("Starting...");
    display.display();
  }

  dataMutex = xSemaphoreCreateMutex();
  if (dataMutex == nullptr) {
    Serial.println("Mutex creation failed.");
    while (true) delay(1000);
  }

  connectWiFi();

  xTaskCreatePinnedToCore(sensorTask, "SensorTask", 4096, nullptr, 2, &sensorTaskHandle, 1);
  xTaskCreatePinnedToCore(displayTask, "DisplayTask", 4096, nullptr, 1, &displayTaskHandle, 1);
  xTaskCreatePinnedToCore(networkTask, "NetworkTask", 6144, nullptr, 1, &networkTaskHandle, 0);
}

void loop() {
  // Sensor, display and network work is handled by FreeRTOS tasks.
  vTaskDelay(pdMS_TO_TICKS(1000));
}
