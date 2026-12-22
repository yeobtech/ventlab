/*
  VentLab | ESP32 Dev Module (Arduino-ESP32 3.x)
  Libraries: PubSubClient, ArduinoJson 7, Adafruit DHT sensor library.
  Local classroom network only. Never retain motor commands on the broker.
*/
#include <WiFi.h>
#include <PubSubClient.h>
#include <ArduinoJson.h>
#include <DHT.h>

constexpr char WIFI_NAME[] = "YOUR_WIFI";
constexpr char WIFI_PASSWORD[] = "YOUR_WIFI_PASSWORD";
constexpr char SERVER[] = "192.168.1.10";
constexpr uint16_t PORT = 1883;
constexpr char MQTT_USER[] = "";
constexpr char MQTT_PASSWORD[] = "";
constexpr char SENSOR[] = "ventlab/room1/sensor";
constexpr char COMMAND[] = "ventlab/room1/command";
constexpr uint8_t DHT_PIN = 4;
constexpr uint8_t SERVO_PIN = 18;
constexpr uint8_t RESOLUTION = 14;
constexpr uint32_t INTERVAL = 2100;

WiFiClient transport;
PubSubClient broker(transport);
DHT sensor(DHT_PIN, DHT11);
uint32_t lastAttempt = 0, lastSample = 0, lastCommand = 0;
bool active = false, sentSample = false;

void stopSignal() {
  ledcWrite(SERVO_PIN, 0);
  active = false;
}

void command(char *topic, byte *payload, unsigned int size) {
  if (strcmp(topic, COMMAND) || !sentSample || millis() - lastSample >= 4000 || size > 128) return;
  JsonDocument data;
  if (deserializeJson(data, payload, size)) return;
  if (!data["angle"].is<int>() || !data["pulse_us"].is<int>()) return;
  int angle = data["angle"];
  int width = data["pulse_us"];
  if (angle < 0 || angle > 180 || width != 1000 + (angle * 1000 + 90) / 180) return;
  uint32_t duty = (width * (1UL << RESOLUTION) + 10000UL) / 20000UL;
  if (ledcWrite(SERVO_PIN, duty)) {
    active = true;
    lastCommand = millis();
    Serial.printf("Angle %d deg, pulse %d us\n", angle, width);
  }
}

void setup() {
  Serial.begin(115200);
  sensor.begin();
  if (!ledcAttach(SERVO_PIN, 50, RESOLUTION)) {
    Serial.println("PWM setup failed");
    while (true) delay(1000);
  }
  stopSignal();
  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(true);
  WiFi.begin(WIFI_NAME, WIFI_PASSWORD);
  broker.setServer(SERVER, PORT);
  broker.setSocketTimeout(2);
  broker.setCallback(command);
}

void loop() {
  uint32_t now = millis();
  if (active && (now - lastCommand >= 6000 || !broker.connected() || WiFi.status() != WL_CONNECTED)) stopSignal();
  if (WiFi.status() != WL_CONNECTED) {
    sentSample = false;
    delay(20);
    return;
  }
  if (!broker.connected()) {
    sentSample = false;
    if (now - lastAttempt >= 4000) {
      lastAttempt = now;
      String id = "VentLab-" + WiFi.macAddress();
      bool ok = MQTT_USER[0] ? broker.connect(id.c_str(), MQTT_USER, MQTT_PASSWORD) : broker.connect(id.c_str());
      if (ok && !broker.subscribe(COMMAND)) broker.disconnect();
    }
    return;
  }
  broker.loop();
  if (now - lastSample >= INTERVAL) {
    lastSample = now;
    float value = sensor.readTemperature();
    float humidity = sensor.readHumidity();
    if (isnan(value) || isnan(humidity)) {
      sentSample = false;
      Serial.println("Sensor read failed");
      return;
    }
    char msg[64];
    snprintf(msg, sizeof(msg), "{\"temperature\":%.1f,\"humidity\":%.1f}", value, humidity);
    sentSample = broker.publish(SENSOR, msg, false);
    Serial.println(msg);
  }
  delay(5);
}
