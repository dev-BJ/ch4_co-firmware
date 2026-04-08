#ifndef CONNECTIVITY_H
#define CONNECTIVITY_H

#include <Arduino.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <nvs_flash.h>
#include <NimBLEDevice.h>
#include <Preferences.h>
#include <esp_task_wdt.h>
#include <HTTPClient.h>

void saveWiFiCredentials();
void loadWiFiCredentials();
void setupBLE();
bool connectWiFi();
void monitorConnectivity();
void monitorConnectivityTask(void *pvParameters);
void sendDataToServer(const char *data);

struct Status
{
    String activeConnection = "None";
    long wifiRssi = -100;
    bool bleDeviceConnected = false;
    bool wifiCredentialsUpdated = false;
    bool switchNetwork = false;
    char lastReceivedMessage[256] = "None";
};

struct Config
{
    String ssid;
    String password;
};

struct BleHandles
{
    BLEServer *pServer = nullptr;
    BLECharacteristic *pCharSSID = nullptr;
    BLECharacteristic *pCharPass = nullptr;
    BLECharacteristic *pCharStatus = nullptr;
};

extern Config config;
extern Status status;

#endif // CONNECTIVITY_H