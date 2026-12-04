// Expose framework libraries to PlatformIO's dependency scanner.
#include <WiFi.h>
#include <WiFiUdp.h>

// Compile the existing sketch directly so there is only one firmware source.
#include "../esp32_receiver/esp32_receiver.ino"
