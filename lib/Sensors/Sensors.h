#ifndef SENSORS_H
#define SENSORS_H

#include <Arduino.h>
#include "SimpleJson.h"
#include <DHT.h>

extern SimpleJson data;

// Setup and control functions
void setupSensors();
void monitorSensors();
void monitorSensorsTask(void *pvParameters);

#endif
