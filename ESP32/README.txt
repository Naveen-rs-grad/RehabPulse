RehabPulse ESP32 firmware - PlatformIO

Open this ESP32 folder in VS Code. The PlatformIO IDE extension provides
Project Tasks for each environment: loadcell, receiver, and knee. Expand the
desired environment and use General > Build, Upload, or Monitor.

Environment   Firmware source                          Hardware
loadcell      esp32_loadcell/esp32_loadcell.ino          HX711 DOUT=25, SCK=26
receiver      esp32_receiver/esp32_receiver.ino          STM32 UART RX=16, TX=17
knee          imu_sensor/imu_sensor.ino                  Thigh SDA=21/SCL=22,
                                                         shin SDA=32/SCL=33

All targets use the classic ESP32 Dev Module (esp32dev, 4 MB flash).
The pinned Espressif32 platform 9.0.0 supplies Arduino-ESP32 4.0.0, matching
the core version in the previous Arduino build report. PlatformIO installs
the compiler/framework and loadcell's HX711 0.7.5 dependency automatically.
The shared library stays in ../libraries/RehabPulse and is linked locally;
changes there are picked up without copying or installing it by hand.

PowerShell commands, from this folder:

  .\pio.cmd run                         Build all three nodes
  .\pio.cmd run -e loadcell              Build just the load cell
  .\pio.cmd run -e receiver              Build just the receiver
  .\pio.cmd run -e knee                  Build just the knee node
  .\pio.cmd device list                 List connected serial ports

Upload one node at a time, choosing its actual COM port (COM5 is an example):

  .\pio.cmd run -e loadcell -t upload --upload-port COM5
  .\pio.cmd run -e receiver -t upload --upload-port COM5
  .\pio.cmd run -e knee -t upload --upload-port COM5
  .\pio.cmd device monitor --port COM5 --baud 115200

Close the serial monitor before uploading. Exit the monitor with Ctrl+C.
When several boards are connected, set upload_port and monitor_port under
each environment in platformio.ini, or keep specifying the port explicitly.
The pio.cmd helper works in PowerShell and Command Prompt without changing
PowerShell's script execution policy. If pio is already on PATH, it can
replace .\pio.cmd in these commands.

Build artifacts are .pio/build/<environment>/firmware.bin and firmware.elf.
The src/*.cpp entry points expose framework libraries to PlatformIO's scanner
and include the original sketches directly. Edit the .ino files as usual;
no duplicated firmware sources need to be synchronized. If a sketch starts
using another framework library, also include its header in its entry point.
The loadcell_detection experiment is excluded from these production builds.
