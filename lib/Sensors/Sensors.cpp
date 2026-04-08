#include "Sensors.h"
#include <esp_task_wdt.h>

// -------- Debug --------

#define DEBUG 0
#define R0_MQ135 76.63
#define R0_MQ4 11.0 // Adjust this value based on your calibration

// -------- Global Variables --------
SimpleJson data;

// -------- Pin definitions --------
#define DHTPIN 18     // Digital pin connected to the DHT sensor
#define DHTTYPE DHT11 // DHT 22 (AM2302), AM2321
#define MQ135_PIN 33  // MQ-135 Analog pin
#define MQ4_PIN 34    // MQ-4 Analog pin

// -------- Global Objects --------
DHT dht(DHTPIN, DHTTYPE);

// round floaat to 2 decimal places
static float round_float(float value, int places)
{
  float factor = powf(10.0f, places);
  value = roundf(value * factor) / factor;
  return value;
}

float mq135_ppm(uint16_t sensorValue)
{
  float volt = sensorValue * (3.3/ 4095); // Convert ADC value to voltage
  float rs = (3.3 - volt) / volt * 10.0;              // Calculate Rs
  float ratio = rs / R0_MQ135; // Calculate ratio Rs/R0

  float ppm = 116.602 * powf(ratio, -2.769); // Convert ratio to PPM using the formula
  return ppm;
}

float mq4_ppm(uint16_t sensorValue)
{
  float volt = sensorValue * (3.3 / 4095); // Convert ADC value to voltage
  float rs = (3.3 - volt) / volt * 10.0;  // Calculate Rs
  float ratio = rs / R0_MQ4;                // Calculate ratio Rs/R0

  float ppm = 10.0 * powf(ratio, -2.0); // Convert ratio to PPM using the formula
  return ppm;
}

// -------- Setup --------
void setupSensors()
{
  if (DEBUG)
  {
    // Serial.println();
    Serial.println("ESP32 Sensor Reading Started");
  }
  pinMode(MQ135_PIN, INPUT);
  pinMode(MQ4_PIN, INPUT);
  dht.begin();
  // --- ADC Configuration ---
  analogReadResolution(12);       // 12-bit ADC (0–4095)
  analogSetAttenuation(ADC_11db); // Full range (0–3.9V)
}

// -------- Sensor Reading --------
void monitorSensors()
{
  // --- DHT22 Sensor ---
  esp_task_wdt_reset();
  float humidity = dht.readHumidity();
  float temperature = dht.readTemperature(); // Celsius
  uint16_t methaneRaw = analogRead(MQ4_PIN);
  uint16_t co2Raw = analogRead(MQ135_PIN);

  if (isnan(humidity) || isnan(temperature))
  {
    if (DEBUG)
      Serial.println("Failed to read from DHT sensor!");
    humidity = 0;
    temperature = 0;
  }

  if (DEBUG)
  {
    Serial.print("Humidity: ");
    Serial.print(humidity);
    Serial.print(" %\t");
    Serial.print("Temperature: ");
    Serial.print(temperature);
    Serial.print(" *C ");
    Serial.print("\t");
    Serial.print("Methane (raw): ");
    Serial.print(methaneRaw);
    Serial.print("\t");
    Serial.print("CO2 (raw): ");
    Serial.println(co2Raw);
  }
  // Store readings in global JSON object
  data.set("humidity", round_float(humidity, 2));
  data.set("temperature", round_float(temperature, 2));
  float mq4_ppm_value =  round_float(mq4_ppm(methaneRaw), 2);
  // data.set("ch4", mq4_ppm_value);
  data.set("ch4", methaneRaw);
  float mq135_ppm_value = round_float(mq135_ppm(co2Raw), 2);
  // data.set("co2", mq135_ppm_value);
  data.set("co2", co2Raw);
  vTaskDelay(10 / portTICK_PERIOD_MS);
}

// -------- FreeRTOS Task --------
void monitorSensorsTask(void *pvParameters)
{
   // Initialize watchdog for this task. Timeout is 30 seconds.
  setupSensors();

  while (1)
  {
    // stack watermark
    // UBaseType_t stackHighWaterMark = uxTaskGetStackHighWaterMark(NULL);
    // Serial.printf("MonitorSensors stack remaining: %d bytes\n", stackHighWaterMark * sizeof(StackType_t));
    esp_task_wdt_reset();

    if (DEBUG)
      Serial.println("Reading sensors...");
    monitorSensors();
    if (DEBUG)
      Serial.println();
    vTaskDelay(1000 / portTICK_PERIOD_MS);
  }
}
