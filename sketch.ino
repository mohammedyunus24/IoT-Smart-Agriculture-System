
#include <WiFi.h>
#include <PubSubClient.h>
#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <DHT.h>
#include <math.h>

// ---------------- PIN CONFIGURATION ----------------
#define SOIL_PIN       34
#define LIGHT_PIN      35
#define DHT_PIN         4
#define RELAY_PIN      26

#define DHT_TYPE DHT22

// ---------------- OLED CONFIGURATION ----------------
#define SCREEN_WIDTH 128
#define SCREEN_HEIGHT 64
#define OLED_ADDRESS 0x3C

Adafruit_SSD1306 display(
  SCREEN_WIDTH,
  SCREEN_HEIGHT,
  &Wire,
  -1
);

DHT dht(DHT_PIN, DHT_TYPE);

// ---------------- WIFI AND MQTT ----------------
const char* WIFI_SSID = "Wokwi-GUEST";
const char* WIFI_PASSWORD = "";

const char* MQTT_SERVER = "broker.hivemq.com";
const int MQTT_PORT = 1883;

const char* MQTT_TOPIC =
  "yunus/smart-agriculture/telemetry";

WiFiClient espClient;
PubSubClient mqtt(espClient);

// ---------------- SOIL CALIBRATION ----------------
const int SOIL_DRY_RAW = 3200;
const int SOIL_WET_RAW = 1300;

const int PUMP_ON_THRESHOLD = 35;
const int PUMP_OFF_THRESHOLD = 55;

// Change this to LOW if your relay is active-low.
const int RELAY_ON = HIGH;
const int RELAY_OFF = LOW;

// ---------------- SHARED SENSOR DATA ----------------
struct SensorData {
  int soilRaw;
  int soilPercent;
  int lightRaw;
  float temperature;
  float humidity;
  bool dhtValid;
  bool pumpOn;
};

SensorData sensorData = {
  0, 0, 0, 0, 0, false, false
};

SemaphoreHandle_t dataMutex;

// ---------------- PUMP CONTROL ----------------
bool pumpState = false;

void updatePump(int soilPercent) {
  if (soilPercent < PUMP_ON_THRESHOLD) {
    pumpState = true;
  }
  else if (soilPercent > PUMP_OFF_THRESHOLD) {
    pumpState = false;
  }

  digitalWrite(
    RELAY_PIN,
    pumpState ? RELAY_ON : RELAY_OFF
  );
}

// ---------------- SENSOR TASK ----------------
void sensorTask(void* parameter) {
  for (;;) {

    SensorData newData;

    newData.soilRaw = analogRead(SOIL_PIN);
    newData.lightRaw = analogRead(LIGHT_PIN);

    newData.soilPercent = map(
      newData.soilRaw,
      SOIL_DRY_RAW,
      SOIL_WET_RAW,
      0,
      100
    );

    newData.soilPercent = constrain(
      newData.soilPercent,
      0,
      100
    );

    newData.temperature = dht.readTemperature();
    newData.humidity = dht.readHumidity();

    newData.dhtValid =
      !isnan(newData.temperature) &&
      !isnan(newData.humidity);

    updatePump(newData.soilPercent);
    newData.pumpOn = pumpState;

    if (xSemaphoreTake(dataMutex, portMAX_DELAY)) {
      sensorData = newData;
      xSemaphoreGive(dataMutex);
    }

    Serial.println("\n===== SMART AGRICULTURE =====");

    Serial.print("Soil Raw: ");
    Serial.println(newData.soilRaw);

    Serial.print("Soil Moisture: ");
    Serial.print(newData.soilPercent);
    Serial.println("%");

    Serial.print("Light Raw: ");
    Serial.println(newData.lightRaw);

    if (newData.dhtValid) {
      Serial.print("Temperature: ");
      Serial.print(newData.temperature);
      Serial.println(" C");

      Serial.print("Humidity: ");
      Serial.print(newData.humidity);
      Serial.println("%");
    } else {
      Serial.println("DHT22: Reading unavailable");
    }

    Serial.print("Pump: ");
    Serial.println(newData.pumpOn ? "ON" : "OFF");

    vTaskDelay(pdMS_TO_TICKS(2500));
  }
}

// ---------------- OLED TASK ----------------
void displayTask(void* parameter) {
  SensorData localData;

  for (;;) {

    if (xSemaphoreTake(dataMutex, portMAX_DELAY)) {
      localData = sensorData;
      xSemaphoreGive(dataMutex);
    }

    display.clearDisplay();
    display.setTextSize(1);
    display.setTextColor(SSD1306_WHITE);
    display.setCursor(0, 0);

    display.println("SMART AGRICULTURE");
    display.println("--------------------");

    display.print("Soil: ");
    display.print(localData.soilPercent);
    display.println("%");

    display.print("Light: ");
    display.println(localData.lightRaw);

    if (localData.dhtValid) {
      display.print("Temp: ");
      display.print(localData.temperature, 1);
      display.println(" C");

      display.print("Humidity: ");
      display.print(localData.humidity, 1);
      display.println("%");
    } else {
      display.println("DHT22: Waiting...");
    }

    display.println("--------------------");

    display.print("Pump: ");
    display.println(localData.pumpOn ? "ON" : "OFF");

    display.display();

    vTaskDelay(pdMS_TO_TICKS(1000));
  }
}

// ---------------- WIFI CONNECTION ----------------
void connectWiFi() {
  if (WiFi.status() == WL_CONNECTED) {
    return;
  }

  Serial.println("Connecting to WiFi...");

  WiFi.mode(WIFI_STA);
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);

  int attempts = 0;

  while (
    WiFi.status() != WL_CONNECTED &&
    attempts < 20
  ) {
    vTaskDelay(pdMS_TO_TICKS(500));
    attempts++;
  }

  if (WiFi.status() == WL_CONNECTED) {
    Serial.println("WiFi Connected!");

    Serial.print("IP Address: ");
    Serial.println(WiFi.localIP());
  } else {
    Serial.println("WiFi connection failed.");
  }
}

// ---------------- MQTT CONNECTION ----------------
void connectMQTT() {
  if (mqtt.connected()) {
    return;
  }

  String clientId = "SmartAgriculture-";
  clientId += String((uint32_t)ESP.getEfuseMac(), HEX);

  Serial.println("Connecting to MQTT...");

  if (mqtt.connect(clientId.c_str())) {
    Serial.println("MQTT Connected!");
  } else {
    Serial.print("MQTT failed. State: ");
    Serial.println(mqtt.state());
  }
}

// ---------------- NETWORK TASK ----------------
void networkTask(void* parameter) {
  SensorData localData;

  mqtt.setServer(MQTT_SERVER, MQTT_PORT);

  for (;;) {

    connectWiFi();

    if (WiFi.status() == WL_CONNECTED) {

      if (!mqtt.connected()) {
        connectMQTT();
      }

      mqtt.loop();

      if (mqtt.connected()) {

        if (xSemaphoreTake(dataMutex, portMAX_DELAY)) {
          localData = sensorData;
          xSemaphoreGive(dataMutex);
        }

        char payload[200];

        if (localData.dhtValid) {
          snprintf(
            payload,
            sizeof(payload),
            "{\"soil\":%d,\"soil_raw\":%d,"
            "\"light\":%d,\"temperature\":%.2f,"
            "\"humidity\":%.2f,\"pump\":%s}",
            localData.soilPercent,
            localData.soilRaw,
            localData.lightRaw,
            localData.temperature,
            localData.humidity,
            localData.pumpOn ? "true" : "false"
          );
        } else {
          snprintf(
            payload,
            sizeof(payload),
            "{\"soil\":%d,\"soil_raw\":%d,"
            "\"light\":%d,\"temperature\":null,"
            "\"humidity\":null,\"pump\":%s}",
            localData.soilPercent,
            localData.soilRaw,
            localData.lightRaw,
            localData.pumpOn ? "true" : "false"
          );
        }

        if (mqtt.publish(MQTT_TOPIC, payload)) {
          Serial.print("MQTT Published: ");
          Serial.println(payload);
        } else {
          Serial.println("MQTT publish failed.");
        }
      }
    }

    vTaskDelay(pdMS_TO_TICKS(5000));
  }
}

// ---------------- SETUP ----------------
void setup() {
  Serial.begin(115200);
  delay(1000);

  Serial.println("\nSMART AGRICULTURE SYSTEM");
  Serial.println("Initializing...");

  pinMode(RELAY_PIN, OUTPUT);
  digitalWrite(RELAY_PIN, RELAY_OFF);

  analogReadResolution(12);

  dht.begin();

  Wire.begin(21, 22);

  if (!display.begin(
        SSD1306_SWITCHCAPVCC,
        OLED_ADDRESS
      )) {
    Serial.println("OLED initialization failed!");
  } else {
    display.clearDisplay();
    display.setTextSize(1);
    display.setTextColor(SSD1306_WHITE);
    display.setCursor(0, 0);
    display.println("SMART AGRICULTURE");
    display.println("System Starting...");
    display.display();
    Serial.println("OLED initialized.");
  }

  dataMutex = xSemaphoreCreateMutex();

  if (dataMutex == NULL) {
    Serial.println("Mutex creation failed!");
    while (true) {
      delay(1000);
    }
  }

  xTaskCreatePinnedToCore(
    sensorTask,
    "SensorTask",
    4096,
    NULL,
    2,
    NULL,
    1
  );

  xTaskCreatePinnedToCore(
    displayTask,
    "DisplayTask",
    4096,
    NULL,
    1,
    NULL,
    1
  );

  xTaskCreatePinnedToCore(
    networkTask,
    "NetworkTask",
    6144,
    NULL,
    1,
    NULL,
    0
  );

  Serial.println("All tasks started.");
}

void loop() {
  vTaskDelay(pdMS_TO_TICKS(1000));
}
