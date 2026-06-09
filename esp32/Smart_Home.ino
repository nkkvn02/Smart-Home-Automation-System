#include <WiFi.h>
#include <WebServer.h>
#include <ArduinoJson.h>
#include <DHT.h>

const char* WIFI_NAME = "WIFI NAME";
const char* WIFI_PASSWORD = "WIFI PASSWORD";

WebServer server(80);

// ---------------- RGB LIGHTS ----------------

struct RgbZone {
  const char* id;
  int redPin;
  int greenPin;
  int bluePin;
  bool power;
  int brightness;
  int r;
  int g;
  int b;
};

RgbZone zones[] = {
  {"bedroom_1", 25, 26, 27, false, 100, 255, 255, 255},
  {"bedroom_2", 14, 12, 13, false, 100, 255, 255, 255},
  {"living_room", 32, 33, 15, false, 100, 255, 255, 255},
  {"outside", 4, 16, 17, false, 100, 255, 255, 255}
};

const int zoneCount = sizeof(zones) / sizeof(zones[0]);

const int rgbPwmFrequency = 5000;
const int rgbPwmResolution = 8;

// ---------------- GARAGE SERVO ----------------

const int garageServoPin = 23;
const int servoPwmFrequency = 50;
const int servoPwmResolution = 16;

const int garageClosedAngle = 0;
const int garageOpenAngle = 90;
const int garageStepDelayMs = 35;

bool garageOpen = false;
int currentGarageAngle = garageClosedAngle;

// ---------------- BEDROOM FANS ----------------

const int bedroom1FanRelayPin = 21;
const int bedroom2FanRelayPin = 22;

bool bedroom1FanOn = false;
bool bedroom2FanOn = false;

// ---------------- MQ-135 GAS SENSOR ----------------

const int gasSensorPin = 34;

int gasRaw = 0;
float gasVoltage = 0.0;
String gasStatus = "normal";

// ---------------- DHT11 SENSOR ----------------

#define DHTPIN 19
#define DHTTYPE DHT11

DHT dht(DHTPIN, DHTTYPE);

float temperatureC = 0.0;
float humidityPercent = 0.0;
bool climateOk = false;

// ---------------- RGB FUNCTIONS ----------------

RgbZone* findZone(String id) {
  for (int i = 0; i < zoneCount; i++) {
    if (id == zones[i].id) {
      return &zones[i];
    }
  }

  return nullptr;
}

void applyZone(int index) {
  RgbZone zone = zones[index];

  int brightnessValue = zone.power ? zone.brightness : 0;

  int redValue = zone.r * brightnessValue / 100;
  int greenValue = zone.g * brightnessValue / 100;
  int blueValue = zone.b * brightnessValue / 100;

  ledcWrite(zone.redPin, redValue);
  ledcWrite(zone.greenPin, greenValue);
  ledcWrite(zone.bluePin, blueValue);
}

void applyAllZones() {
  for (int i = 0; i < zoneCount; i++) {
    applyZone(i);
  }
}

// ---------------- GARAGE FUNCTIONS ----------------

void writeServoAngle(int angle) {
  angle = constrain(angle, 0, 180);

  int pulseUs = map(angle, 0, 180, 500, 2400);
  int duty = (pulseUs * 65535) / 20000;

  ledcWrite(garageServoPin, duty);
}

void moveGarageSlowly(int targetAngle) {
  targetAngle = constrain(targetAngle, 0, 180);

  if (currentGarageAngle < targetAngle) {
    for (int angle = currentGarageAngle; angle <= targetAngle; angle++) {
      writeServoAngle(angle);
      delay(garageStepDelayMs);
    }
  } else {
    for (int angle = currentGarageAngle; angle >= targetAngle; angle--) {
      writeServoAngle(angle);
      delay(garageStepDelayMs);
    }
  }

  currentGarageAngle = targetAngle;
}

void applyGarageDoor() {
  if (garageOpen) {
    Serial.println("Garage servo slowly moving to OPEN");
    moveGarageSlowly(garageOpenAngle);
  } else {
    Serial.println("Garage servo slowly moving to CLOSE");
    moveGarageSlowly(garageClosedAngle);
  }
}

// ---------------- FAN FUNCTIONS ----------------

void setRelayFan(int pin, bool on) {
  if (on) {
    pinMode(pin, OUTPUT);
    digitalWrite(pin, LOW);
  } else {
    pinMode(pin, INPUT);
  }
}

void applyFans() {
  setRelayFan(bedroom1FanRelayPin, bedroom1FanOn);
  setRelayFan(bedroom2FanRelayPin, bedroom2FanOn);
}

bool setFanState(String fanId, bool power) {
  if (fanId == "bedroom_1") {
    bedroom1FanOn = power;
    setRelayFan(bedroom1FanRelayPin, bedroom1FanOn);
    return true;
  }

  if (fanId == "bedroom_2") {
    bedroom2FanOn = power;
    setRelayFan(bedroom2FanRelayPin, bedroom2FanOn);
    return true;
  }

  return false;
}

// ---------------- SENSOR FUNCTIONS ----------------

String getGasStatus(float voltage) {
  if (voltage >= 0.45) {
    return "danger";
  }

  if (voltage >= 0.25) {
    return "warning";
  }

  return "normal";
}

void readGasSensor() {
  gasRaw = analogRead(gasSensorPin);
  gasVoltage = gasRaw * (3.3 / 4095.0);
  gasStatus = getGasStatus(gasVoltage);
}

void readClimateSensor() {
  float humidity = dht.readHumidity();
  float temperature = dht.readTemperature();

  if (isnan(humidity) || isnan(temperature)) {
    climateOk = false;
    return;
  }

  humidityPercent = humidity;
  temperatureC = temperature;
  climateOk = true;
}

void addGasToJson(JsonDocument& doc) {
  JsonObject gas = doc.createNestedObject("gas");
  gas["raw"] = gasRaw;
  gas["voltage"] = gasVoltage;
  gas["status"] = gasStatus;
}

void addClimateToJson(JsonDocument& doc) {
  JsonObject climate = doc.createNestedObject("climate");
  climate["temperature"] = temperatureC;
  climate["humidity"] = humidityPercent;
  climate["ok"] = climateOk;
}

// ---------------- HTTP HANDLERS ----------------

void handleRoot() {
  server.send(200, "application/json", "{\"message\":\"ESP32 smart home controller is running\"}");
}

void handleSetRgb() {
  Serial.println("RGB command received");

  if (!server.hasArg("plain")) {
    server.send(400, "application/json", "{\"error\":\"Missing JSON body\"}");
    return;
  }

  String body = server.arg("plain");
  Serial.println(body);

  StaticJsonDocument<256> doc;
  DeserializationError error = deserializeJson(doc, body);

  if (error) {
    server.send(400, "application/json", "{\"error\":\"Invalid JSON\"}");
    return;
  }

  String zoneId = doc["zone"] | "";
  RgbZone* zone = findZone(zoneId);

  if (zone == nullptr) {
    server.send(404, "application/json", "{\"error\":\"Zone not found\"}");
    return;
  }

  zone->power = doc["power"] | zone->power;
  zone->brightness = doc["brightness"] | zone->brightness;
  zone->r = doc["r"] | zone->r;
  zone->g = doc["g"] | zone->g;
  zone->b = doc["b"] | zone->b;

  zone->brightness = constrain(zone->brightness, 0, 100);
  zone->r = constrain(zone->r, 0, 255);
  zone->g = constrain(zone->g, 0, 255);
  zone->b = constrain(zone->b, 0, 255);

  for (int i = 0; i < zoneCount; i++) {
    if (zone == &zones[i]) {
      applyZone(i);
      break;
    }
  }

  server.send(200, "application/json", "{\"status\":\"ok\",\"device\":\"rgb\"}");
}

void handleGarage() {
  Serial.println("Garage command received");

  if (!server.hasArg("plain")) {
    Serial.println("Garage error: missing JSON body");
    server.send(400, "application/json", "{\"error\":\"Missing JSON body\"}");
    return;
  }

  String body = server.arg("plain");
  Serial.println(body);

  StaticJsonDocument<128> doc;
  DeserializationError error = deserializeJson(doc, body);

  if (error) {
    Serial.println("Garage error: invalid JSON");
    server.send(400, "application/json", "{\"error\":\"Invalid JSON\"}");
    return;
  }

  garageOpen = doc["open"] | garageOpen;
  applyGarageDoor();

  if (garageOpen) {
    server.send(200, "application/json", "{\"status\":\"ok\",\"garage\":\"open\"}");
  } else {
    server.send(200, "application/json", "{\"status\":\"ok\",\"garage\":\"closed\"}");
  }
}

void handleFan() {
  Serial.println("Fan command received");

  if (!server.hasArg("plain")) {
    Serial.println("Fan error: missing JSON body");
    server.send(400, "application/json", "{\"error\":\"Missing JSON body\"}");
    return;
  }

  String body = server.arg("plain");
  Serial.println(body);

  StaticJsonDocument<128> doc;
  DeserializationError error = deserializeJson(doc, body);

  if (error) {
    Serial.println("Fan error: invalid JSON");
    server.send(400, "application/json", "{\"error\":\"Invalid JSON\"}");
    return;
  }

  String fanId = doc["fan"] | "";
  bool power = doc["power"] | false;

  bool found = setFanState(fanId, power);

  if (!found) {
    server.send(404, "application/json", "{\"error\":\"Fan not found\"}");
    return;
  }

  server.send(200, "application/json", "{\"status\":\"ok\",\"device\":\"fan\"}");
}

void handleGetGas() {
  readGasSensor();

  StaticJsonDocument<256> doc;
  addGasToJson(doc);

  String response;
  serializeJson(doc, response);

  server.send(200, "application/json", response);
}

void handleGetClimate() {
  readClimateSensor();

  StaticJsonDocument<256> doc;
  addClimateToJson(doc);

  String response;
  serializeJson(doc, response);

  server.send(200, "application/json", response);
}

void handleGetState() {
  readGasSensor();
  readClimateSensor();

  StaticJsonDocument<1800> doc;

  JsonArray array = doc.createNestedArray("zones");

  for (int i = 0; i < zoneCount; i++) {
    JsonObject item = array.createNestedObject();
    item["zone"] = zones[i].id;
    item["power"] = zones[i].power;
    item["brightness"] = zones[i].brightness;
    item["r"] = zones[i].r;
    item["g"] = zones[i].g;
    item["b"] = zones[i].b;
  }

  JsonObject garage = doc.createNestedObject("garage");
  garage["open"] = garageOpen;
  garage["angle"] = currentGarageAngle;
  garage["closedAngle"] = garageClosedAngle;
  garage["openAngle"] = garageOpenAngle;

  JsonArray fans = doc.createNestedArray("fans");

  JsonObject fan1 = fans.createNestedObject();
  fan1["fan"] = "bedroom_1";
  fan1["power"] = bedroom1FanOn;

  JsonObject fan2 = fans.createNestedObject();
  fan2["fan"] = "bedroom_2";
  fan2["power"] = bedroom2FanOn;

  addGasToJson(doc);
  addClimateToJson(doc);

  String response;
  serializeJson(doc, response);

  server.send(200, "application/json", response);
}

// ---------------- SETUP / LOOP ----------------

void setup() {
  Serial.begin(115200);

  analogReadResolution(12);
  analogSetPinAttenuation(gasSensorPin, ADC_11db);

  dht.begin();

  setRelayFan(bedroom1FanRelayPin, false);
  setRelayFan(bedroom2FanRelayPin, false);

  for (int i = 0; i < zoneCount; i++) {
    ledcAttach(zones[i].redPin, rgbPwmFrequency, rgbPwmResolution);
    ledcAttach(zones[i].greenPin, rgbPwmFrequency, rgbPwmResolution);
    ledcAttach(zones[i].bluePin, rgbPwmFrequency, rgbPwmResolution);
  }

  ledcAttach(garageServoPin, servoPwmFrequency, servoPwmResolution);

  applyAllZones();
  writeServoAngle(currentGarageAngle);
  applyFans();
  readGasSensor();
  readClimateSensor();

  WiFi.begin(WIFI_NAME, WIFI_PASSWORD);

  Serial.print("Connecting to WiFi");

  while (WiFi.status() != WL_CONNECTED) {
    delay(500);
    Serial.print(".");
  }

  Serial.println();
  Serial.println("WiFi connected");
  Serial.print("ESP32 IP address: ");
  Serial.println(WiFi.localIP());

  server.on("/", HTTP_GET, handleRoot);
  server.on("/rgb", HTTP_POST, handleSetRgb);
  server.on("/garage", HTTP_POST, handleGarage);
  server.on("/fan", HTTP_POST, handleFan);
  server.on("/gas", HTTP_GET, handleGetGas);
  server.on("/climate", HTTP_GET, handleGetClimate);
  server.on("/state", HTTP_GET, handleGetState);

  server.begin();

  Serial.println("HTTP server started");
}

void loop() {
  server.handleClient();
}