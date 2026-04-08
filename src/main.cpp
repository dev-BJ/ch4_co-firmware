#include <Arduino.h>
#include <LiquidCrystal_I2C.h>
#include "Connectivity.h"
#include "Sensors.h"
#include <esp_task_wdt.h>

#define DEBUG 1
#define DEVICE_ID "ESP32_CH4_CO_MONITOR"

// ========== Pin definitions ==========
#define LCD_ADDRESS 0x27
#define LCD_COLS 20
#define LCD_ROWS 4
#define LCD_SDA 21
#define LCD_SCL 22
#define BUZZER_PIN 14
#define MQ4_LED 27
#define MQ135_LED 26

// ========== Forward Declarations ==========
void initLCD();
void displayConnectivity();
void displaySensorData();
void displayOtherStatus();
int getSignalLevel(long value, long min, long max);
void updateLCDLine(uint8_t row, const String &text);
void monitorTaskSetup();
void sendToServer();

// ========== LCD Custom Characters ==========
byte lcdBars[6][8] = {
    {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00}, // 0 bars
    {0b00000, 0b00000, 0b00000, 0b00000, 0b00000, 0b10000, 0b10000, 0b10000},
    {0b00000, 0b00000, 0b00000, 0b00000, 0b01000, 0b11000, 0b11000, 0b11000},
    {0b00000, 0b00000, 0b00000, 0b00100, 0b01100, 0b11100, 0b11100, 0b11100},
    {0b00000, 0b00000, 0b00010, 0b00110, 0b01110, 0b11110, 0b11110, 0b11110},
    {0b00001, 0b00001, 0b00011, 0b00111, 0b01111, 0b11111, 0b11111, 0b11111}};

byte lcdBLE[8] = {
    0b00000,
    0b01110,
    0b01001,
    0b01110,
    0b01001,
    0b01110,
    0b00000,
    0b00000};

byte noSignal[8] = {
    0b00000,
    0b10001,
    0b01010,
    0b00100,
    0b00100,
    0b01010,
    0b10001,
    0b00000};

LiquidCrystal_I2C lcd(LCD_ADDRESS, LCD_COLS, LCD_ROWS);

void setup()
{
    Serial.begin(115200);
    Serial.println("CH4 & CO2 Monitor Starting...");

    esp_task_wdt_init(300, true);
    esp_task_wdt_add(NULL);

    pinMode(BUZZER_PIN, OUTPUT);
    pinMode(MQ4_LED, OUTPUT);
    pinMode(MQ135_LED, OUTPUT);

    // digitalWrite(MQ4_LED, HIGH);

    initLCD();
    lcd.setCursor(0, 0);
    lcd.print("CH4 & CO2 Monitor");
    lcd.setCursor(0, 1);
    lcd.print("Initializing...");

    // Start connectivity and sensors tasks
    monitorTaskSetup();

    vTaskDelay(2000 / portTICK_PERIOD_MS);
    lcd.clear();
}

void loop()
{
    bool mq4_threshold = data.getFloat("ch4") > 1000; // Example threshold for methane in ppm
    bool mq135_threshold = data.getFloat("co2") > 400; // Example threshold for CO2 in ppm

    if (mq4_threshold)
    {
        digitalWrite(MQ4_LED, HIGH);
    }
    else
    {
        digitalWrite(MQ4_LED, LOW);
    }

    if (mq135_threshold)
    {
        digitalWrite(MQ135_LED, HIGH);
    }
    else
    {
        digitalWrite(MQ135_LED, LOW);
    }

    if (mq4_threshold || mq135_threshold)
    {
        tone(BUZZER_PIN, 1000, 100);
    }
    else
    {
        noTone(BUZZER_PIN);
    }        

    // Update LCD Display
    displayConnectivity();
    displaySensorData();
    sendToServer();
    // Reset watchdog to prevent Interrupt WDT timeout on CPU0
    esp_task_wdt_reset();

    vTaskDelay(500 / portTICK_PERIOD_MS);
}

// ========== Helper Functions ==========
int getSignalLevel(long value, long min, long max)
{
    if (value <= min)
        return 0;
    if (value >= max)
        return 5;
    return (int)((value - min) * 5 / (max - min));
}

void updateLCDLine(uint8_t row, const String &text)
{
    lcd.setCursor(0, row);
    lcd.print(String("                    ").substring(0, LCD_COLS)); // clear line

    int textWidth = text.length();
    int lines = textWidth / LCD_COLS + (textWidth % LCD_COLS > 0 ? 1 : 0);
    for (int i = 0; i < lines; i++)
    {
        int start = i * LCD_COLS;
        int end = start + LCD_COLS;
        if (end > textWidth)
        {
            end = textWidth;
        }
        lcd.setCursor(0, row + i);
        lcd.print(text.substring(start, end));
    }
}

void initLCD()
{
    lcd.init();
    lcd.backlight();
    lcd.clear();

    // Create custom characters
    for (int i = 0; i <= 5; i++)
        lcd.createChar(i, lcdBars[i]);
    lcd.createChar(6, noSignal);
    lcd.createChar(7, lcdBLE);
}

void monitorTaskSetup()
{
    xTaskCreatePinnedToCore(
        monitorConnectivityTask, // Function to implement the task
        "MonitorConnectivity",   // Name of the task
        10240,                    // Stack size in bytes (increased from 4096 to accommodate BLE/WiFi init)
        NULL,                    // Task input parameter
        1,                       // Priority of the task
        NULL,                    // Task handle
        1);                      // Core where the task should run

    xTaskCreatePinnedToCore(
        monitorSensorsTask,
        "MonitorSensors",
        10240,
        NULL,
        2,
        NULL,
        0);
}

void displayConnectivity()
{
    lcd.setCursor(0, 0);
    lcd.print("                    "); // clear line
    lcd.setCursor(0, 0);

    int signalLevel = 0;

    if (status.activeConnection == "WiFi")
    {
        signalLevel = getSignalLevel(status.wifiRssi, -100, -30);
    }

    lcd.print(status.activeConnection);
    lcd.setCursor(status.activeConnection.length() + 1, 0);
    lcd.write(status.activeConnection == "None" ? 6 : byte(signalLevel));

    lcd.setCursor(LCD_COLS - 1, 0);
    lcd.write(status.bleDeviceConnected ? 7 : '\0');
}

void displaySensorData()
{
    char line_data[32];
    String line1 = "T:" + String(data.getFloat("temperature"), 1) + "C";
    line1 += " H:" + String(data.getFloat("humidity"), 2) + "%";
    String line2 = "CH4:" + String(data.getFloat("ch4"), 2) + "ppm";
    String line3 = "CO2:" + String(data.getFloat("co2"), 2) + "ppm";

    updateLCDLine(1, line1);

    // if (line1.length() > LCD_COLS)
    // {
    //     updateLCDLine(2, line1.substring(LCD_COLS));
    // }
    // else
    // {
    //     updateLCDLine(2, "");
    // }
    updateLCDLine(2, line2);
    updateLCDLine(3, line3);
}

void sendToServer()
{
    data.set("deviceId", DEVICE_ID);
    String jsonData = data.toString();
    if (DEBUG)
    {
        Serial.print("Sending data to server: ");
        Serial.println(jsonData);
    }
    sendDataToServer(jsonData.c_str());
}