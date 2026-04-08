#include <Connectivity.h>

#define DEBUG 0
#define ERASE_NVS 0
#define HTTP_URL "https://ch-4-co.vercel.app/api/readings?headless=true"
// #define HTTP_URL "http://10.136.193.41:3000/api/readings?headless=true"
#define HTTP_CONTENT_TYPE "application/json"

// BLE Service & Characteristics
#define SERVICE_UUID "4fafc201-1fb5-459e-8fcc-c5c9c331914b"
#define CHARACTERISTIC_UUID_SSID "beb5483e-36e1-4688-b7f5-ea07361b26a8"
#define CHARACTERISTIC_UUID_PASS "beb5483f-36e1-4688-b7f5-ea07361b26a8"
#define CHARACTERISTIC_UUID_STATUS "beb54840-36e1-4688-b7f5-ea07361b26a8"

#define PUBLISH_DELAY 5000

// Signal strength thresholds
const int WIFI_RSSI_THRESHOLD = -70; // dBm
char bleDeviceName[] = "CH4_CO ESP32 Provisioner";

// --- Global Objects ---
WiFiClientSecure wifiClient;
Preferences prefs;
HTTPClient http;

// --- State Management Structs ---
Config config;
BleHandles ble;
// Define the global status object here, as declared in the header
Status status;

// --- BLE Callback Implementations ---
class ServerCallbacks : public NimBLEServerCallbacks
{
  void onConnect(NimBLEServer *pServer, NimBLEConnInfo &pInfo) override
  {
    status.bleDeviceConnected = true;
    ble.pCharStatus->setValue("Connected");
    // Serial.println("Connected to BLE device");
  }
  void onDisconnect(BLEServer *pServer, NimBLEConnInfo &pInfo, int reason) override
  {
    status.bleDeviceConnected = false;
    ble.pCharStatus->setValue("Disconnected");
    BLEDevice::startAdvertising();
    // Serial.println("Disconnected from BLE device");
  }
} serverCallbacks;

class CharCallbacks : public NimBLECharacteristicCallbacks
{
  void onWrite(BLECharacteristic *pCharacteristic, NimBLEConnInfo &pInfo) override
  {
    std::string value = pCharacteristic->getValue();
    if (value.length() > 0)
    {
      if (pCharacteristic->getUUID().equals(BLEUUID(CHARACTERISTIC_UUID_SSID)))
      {
        config.ssid = value.c_str();
        status.wifiCredentialsUpdated = true;
        if (DEBUG)
          Serial.println("New SSID: " + config.ssid);
      }
      else if (pCharacteristic->getUUID().equals(BLEUUID(CHARACTERISTIC_UUID_PASS)))
      {
        config.password = value.c_str();
        status.wifiCredentialsUpdated = true;
        if (DEBUG)
          Serial.println("New Password: " + config.password);
      }

      if (status.wifiCredentialsUpdated)
      {
        saveWiFiCredentials();
        pCharacteristic->notify();
      }
    }
  }

} characteristicCallbacks;

// --- NVS (Storage) Functions ---
void saveWiFiCredentials()
{
  prefs.begin("wifi", false);
  prefs.putString("ssid", config.ssid.c_str());
  prefs.putString("pass", config.password.c_str());
  prefs.end();
  if (DEBUG)
    Serial.println("Saved WiFi");
}

void loadWiFiCredentials()
{
  if (prefs.begin("wifi", true))
  {
    config.ssid = prefs.getString("ssid", "");
    config.password = prefs.getString("pass", "");
    prefs.end();
    if (DEBUG)
      Serial.println("Loaded credentials: SSID=" + config.ssid + ", Pass=" + (config.password == "" ? "None" : "****"));
  }
}

// Helper to reduce BLE characteristic creation boilerplate
static BLECharacteristic *createCharacteristic(BLEService *pService, const char *uuid)
{
  BLECharacteristic *pCharacteristic = pService->createCharacteristic(
      uuid,
      NIMBLE_PROPERTY::WRITE | NIMBLE_PROPERTY::READ | NIMBLE_PROPERTY::NOTIFY);
  // Add the CCCD (Client Characteristic Configuration Descriptor) with encrypted read/write permissions.
  // This is a security best practice. It requires a bonded device to enable notifications.
  pCharacteristic->createDescriptor(BLEUUID((uint16_t)0x2902),
                                    NIMBLE_PROPERTY::READ_ENC | NIMBLE_PROPERTY::WRITE_ENC);
  pCharacteristic->setCallbacks(&characteristicCallbacks);
  return pCharacteristic;
}

// --- Setup and Connection Logic ---
void setupBLE()
{
  BLEDevice::init(bleDeviceName);
  ble.pServer = BLEDevice::createServer();
  ble.pServer->setCallbacks(&serverCallbacks);
  BLEService *pService = ble.pServer->createService(SERVICE_UUID);

  ble.pCharSSID = createCharacteristic(pService, CHARACTERISTIC_UUID_SSID);
  ble.pCharPass = createCharacteristic(pService, CHARACTERISTIC_UUID_PASS);
  ble.pCharStatus = createCharacteristic(pService, CHARACTERISTIC_UUID_STATUS);

  ble.pCharSSID->setValue(config.ssid);
  ble.pCharPass->setValue(config.password);
  ble.pCharStatus->setValue("Disconnected");

  pService->start();
  BLEAdvertising *pAdvertising = BLEDevice::getAdvertising();
  pAdvertising->setName(bleDeviceName);
  pAdvertising->addServiceUUID(pService->getUUID());
  pAdvertising->enableScanResponse(false);
  pAdvertising->setPreferredParams(0x06, 0x0C80);
  pAdvertising->start();
}

bool connectWiFi()
{
  if (config.ssid[0] == '\0' || config.password[0] == '\0')
  {
    status.wifiRssi = -100;
    if (DEBUG)
      Serial.println("WiFi: No credentials");
    return false;
  }

  WiFi.begin(config.ssid.c_str(), config.password.c_str());
  int attempts = 0;
  // Wait for connection, but not indefinitely. 30 * 200ms = 6 seconds.
  while (WiFi.status() != WL_CONNECTED && attempts < 30)
  {
    vTaskDelay(200 / portTICK_PERIOD_MS);
    attempts++;
  }

  if (WiFi.status() == WL_CONNECTED)
  {
    status.wifiRssi = WiFi.RSSI();
    if (DEBUG)
      Serial.println("WiFi connected, RSSI: " + String(status.wifiRssi));
    return true;
  }
  status.wifiRssi = -100;
  if (WiFi.status() != WL_NO_SHIELD && WiFi.status() != WL_IDLE_STATUS)
  {
    WiFi.disconnect(false); // Disconnect but don't turn off WiFi module
  }
  if (DEBUG)
    Serial.println("WiFi: Connection failed or timed out.");
  return false;
}

void monitorConnectivity()
{
  // Handle BLE updates
  if (status.bleDeviceConnected && status.wifiCredentialsUpdated)
  {
    status.wifiCredentialsUpdated = false;
    WiFi.disconnect();
    status.activeConnection = "None";
    if (DEBUG)
      Serial.println("BLE: Credentials updated, resetting connection");
  }

  // Check signal strengths every 5 seconds
  static unsigned long lastCheck = 0;
  if (millis() - lastCheck >= 5000 || status.activeConnection == "None")
  {
    bool wifiAvailable = connectWiFi();
    esp_task_wdt_reset(); // Reset WDT after WiFi check

    if (wifiAvailable && status.wifiRssi > WIFI_RSSI_THRESHOLD)
    {
      if (status.activeConnection != "WiFi")
      {
        status.activeConnection = "WiFi";
        if (DEBUG)
          Serial.println("COnnectiing to WiFi");
      }
    }
    else
    {
      status.activeConnection = "None";
      if (DEBUG)
        Serial.println("No network available");
    }
    lastCheck = millis();
  }
}

// OTA Update HTML Page (with progress
void initNvs()
{
  esp_err_t err = nvs_flash_init();
  if (ERASE_NVS)
    nvs_flash_erase();
  if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND)
  {
    ESP_ERROR_CHECK(nvs_flash_erase());
    err = nvs_flash_init();
  }
  esp_task_wdt_reset(); // Reset WDT after NVS initialization
  ESP_ERROR_CHECK(err);
}

void monitorConnectivityTask(void *pvParameters)
{
  initNvs();
  prefs.begin("wifi", false);
  prefs.end();
  loadWiFiCredentials();
  setupBLE();

  while (1)
  {
    // stack watermark
    // UBaseType_t stackHighWaterMark = uxTaskGetStackHighWaterMark(NULL);
    // Serial.printf("MonitorConnectivity stack remaining: %d bytes\n", stackHighWaterMark * sizeof(StackType_t));
    // Reset the watchdog at the beginning of each loop iteration.
    esp_task_wdt_reset();

    if (DEBUG)
      Serial.println();
    if (DEBUG)
      Serial.println("Monitoring connectivity...");
    monitorConnectivity();

    if (DEBUG)
      Serial.println();
    vTaskDelay(500 / portTICK_PERIOD_MS);
  }
}

void sendDataToServer(const char *data)
{
  // Guard: Only proceed if we have an active connection and MQTT is connected.
  if (status.activeConnection == "None" && WiFi.status() != WL_CONNECTED)
  {
    return;
  }

  // Rate-limit publishing to once every 5 seconds.
  static unsigned long lastPublish = 0;
  if (millis() - lastPublish < PUBLISH_DELAY)
  {
    return;
  }

  try
  {
    wifiClient.stop(); // force close previous TLS session
    wifiClient.setInsecure();
    wifiClient.setTimeout(15000); // 5 seconds timeout for client operations
    esp_task_wdt_reset();

    http.begin(wifiClient, HTTP_URL);
    http.addHeader("Content-Type", HTTP_CONTENT_TYPE);
    // Prevent blocking indefinitely by setting a reasonable timeout (milliseconds)
    http.setTimeout(5000);
    int httpResCode = http.POST(data);
    esp_task_wdt_reset(); // Reset WDT after HTTP request

    if (httpResCode > 0)
    {
      Serial.print("HTTP Response code: ");
      Serial.println(httpResCode);
      String payload = http.getString();
      esp_task_wdt_reset();
      Serial.println("Server Response:");
      Serial.println(payload);
    }
    else
    {
      Serial.print("Error code: ");
      Serial.println(httpResCode);
    }
    http.end();
    esp_task_wdt_reset();
    lastPublish = millis();
    // return httpResCode;
  }
  catch (...)
  {
    Serial.println("POST request exception");
    return;
  }
}