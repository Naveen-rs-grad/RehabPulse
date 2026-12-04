// Expose framework libraries to PlatformIO's dependency scanner.
#include <Wire.h>
#include <WiFi.h>
#include <WiFiUdp.h>

// Compile the existing sketch directly so there is only one firmware source.
#include "../imu_sensor/imu_sensor.ino"
