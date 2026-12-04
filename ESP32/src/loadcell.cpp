// Expose framework libraries to PlatformIO's dependency scanner.
#include <Preferences.h>
#include <WiFi.h>
#include <WiFiUdp.h>

// Compile the existing sketch directly so there is only one firmware source.
#include "../esp32_loadcell/esp32_loadcell.ino"
