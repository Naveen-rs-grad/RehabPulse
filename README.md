# Project: Rehab Pulse

The STM32 creates a command asking the knee node for a measurement.
It sends that command to the receiver through UART.
The receiver checks the command and forwards it through UDP over Wi-Fi.
The knee node takes the measurement and sends its response back through UDP.
The receiver checks that response and forwards it to the STM32 through UART.

## Receiver node

The ESP32 receiver acts as a gateway between our wireless sensor nodes and the STM32. It creates a Wi-Fi access point, exchanges sensor commands and responses using UDP, validates the messages, and forwards them over UART. This lets the STM32 communicate with both sensor nodes through one wired interface.


UDP:
1. Once connected, both sides listen on port 4210 : ( udp.begin(RP_UDP_PORT);)
2. The library’s beginPacket(), write(), and endPacket() send the UDP message.
3. The sensor prepares a response using our rp_format() and sends it to the receiver’s IP address.

Creates the local network that the sensor nodes join
Custom RehabPulse protocol

Its main functionality has three parts:
1. Forward commands: Receive a command from the STM32 through UART and send it to the appropriate sensor node through UDP.
2. Forward responses: Receive sensor measurements or command responses through UDP, validate them, and send them to the STM32 through UART.
3. Manage communication: Remember each node’s IP address, reject invalid messages, and buffer outgoing UART data until it can be transmitted.


```mermaid
flowchart LR
    K[Knee ESP32] <-->|Wi-Fi + UDP| R[Receiver ESP32]
    L[Load cell ESP32] <-->|Wi-Fi + UDP| R
    R <-->|UART wires| S[STM32]
```
pollController():
Reads incoming UART bytes from the STM32.
Collects them into complete command messages.
Checks each command and forwards it to the appropriate wireless node.
Sends any queued responses back to the STM32.


pollWireless() handles the sensor side.

This function:
- Checks for incoming UDP messages.
- Validates sensor measurements and responses.
- Remembers which IP address belongs to each node.
- Queues valid messages for delivery to the STM32.

```mermaid
flowchart TD
    H["Common header<br/>RP1,TYPE,NODE,BOOT"]

    H -->|"K: knee measurement — KN01"| K1["SEQ,MS"]
    K1 --> K2["THIGH,SHIN,ANGLE,CAL"]
    K2 --> K3["SESSION,ID"]

    H -->|"M: load cell measurement — LC01"| M1["SEQ,MS,RAW"]
    M1 --> M2["SENSOR,TARE,CAL,GRAMS,EVENT"]
    M2 --> M3["SESSION,ID"]

    H -->|"R: command response"| R1["SESSION,ID,OP,CODE"]
    R1 --> R2["OFFSET,FACTOR,NOISE,SAVED"]

    K3 --> CRC["*CRC<br/>Four hexadecimal digits"]
    M3 --> CRC
    R2 --> CRC
```

Example packet : RP1,K,KN01,731,12,5000,10.000,45.000,35.000,1,7,42*12B8
thigh tilt is 10°, shin tilt is 45°, and knee angle is 35°. It answers request 42 in session 7. 12B8 is the calculated CRC for this example.

```mermaid
sequenceDiagram
    participant S as STM32
    participant R as Receiver ESP32
    participant L as Load cell ESP32 — LC01

    S->>R: UART: Request READ for LC01
    Note over R: pollController() validates command<br/>and selects the load cell's IP

    R->>L: UDP to 192.168.4.2:4210 — READ
    Note over L: Validate command<br/>Collect 32 HX711 readings<br/>Calculate calibrated weight

    L-->>R: UDP response — 2500.000 grams
    Note over R: pollWireless() validates response<br/>Remembers sender IP<br/>queueController() stores response

    R-->>S: UART: Forward measurement with newline
```

If the receiver does not yet know the load cell’s IP—or its stored address is stale—it broadcasts the command to 192.168.4.255. The destination identifier LC01 tells the load cell to handle it.

The receiver validates messages through two paths:
- pollWireless() — responses arriving from sensor nodes over UDP.
- pollController() — commands arriving from the STM32 over UART.

VALIDATION in reciver node:
| Validation | Example |
|---|---|
| **CRC matches** | Recalculate the checksum and compare it with `*HHHH` |
| **Correct protocol** | First field must be `RP1` |
| **Correct structure** | Expected field count, recognized node identifier, no empty fields |
| **Valid numeric values** | Reject invalid numbers, infinity, and NaN |
| **Allowed values and relationships** | Flags must be `0/1`; calibrated knee angle must be `0–180°`; load calibration requires tare |

## Knee node

| Sensor | ESP32 data pin, SDA | ESP32 clock pin, SCL |
|---|---:|---:|
| Thigh | GPIO 21 | GPIO 22 |
| Shin | GPIO 32 | GPIO 33 |

Link: https://hw101.tbs1.de/mpu6050/doc/MPU-6000-6050-Register-Map.pdf#page=46

Link: https://www.analog.com/en/resources/app-notes/an-1057.html

```mermaid
flowchart LR
    T[Thigh MPU6050] -->|I²C: Wire| E[Knee ESP32]
    S[Shin MPU6050] -->|I²C: Wire1| E
    E <-->|Wi-Fi + UDP| R[Receiver ESP32]
    R <-->|UART| M[STM32]
```

For READ, collect eight pairs of tilt readings and calculate their relative angle using circular averaging.

Circular averaging treats each angle as an arrow on a unit circle:
- cos(angle) gives the arrow’s horizontal component.
- sin(angle) gives its vertical component.

**A measurement is said to be noisy:**
Since SAMPLES = 8, the threshold is 4.

Remember that each angle contributes an arrow of length 1:
- Similar directions reinforce each other, producing a combined length close to 8.
- Widely different directions partially cancel, producing a shorter length.
- A combined length below 4 triggers NOISY.

## Load cell node

```mermaid
flowchart LR
    L["Load cell<br/>Force becomes a small voltage"] --> H["HX711<br/>Amplifies and digitizes"]
    H --> E["Load cell ESP32<br/>Checks readings and calculates grams"]
    E <-->|Wi-Fi + UDP| R["Receiver ESP32"]
    R <-->|UART| S["STM32"]
```

Sensor:
Strain gauges bonded directly to the body respond by changing their electrical resistance. A bridge circuit detects these small resistance changes and produces a millivolt signal. Signal conditioning electronics amplify or digitize the signal to produce a calibrated output proportional to the applied force. 

For READ, collect 32 new readings.
Sort them, discard the three lowest and three highest, and average the remaining 26 readings. This reduces the influence of occasional extreme readings.

A successful measurement returns an M packet through UDP. The receiver then forwards it to the STM32.

Grams = (averaged raw count - empty load offset) / calibration factor

| Operation | What it establishes |
|---|---|
| `TARE` | The raw reading corresponding to zero load |
| `CAL` | The change in raw counts per gram |
| `READ` | The unknown load using those values |

**A reading is said to be noisy:**
NOISY means the batch is insufficiently stable. After trimming the extremes, the code measures the difference between the largest and smallest remaining readings. If that spread exceeds its allowed threshold, it returns NOISY. Movement, vibration, or unstable electrical readings can cause this. During CAL, an insufficiently strong calibration signal can also produce NOISY.

## STM master processor mode

Its main functions are:
- Handle user commands: READ, TARE, ZERO KNEE, ANALYZE, profile selection, and streaming.
- Coordinate sensor requests: Send commands and accept responses matching the expected node, session, and request identifier.
- Guide an analysis: Capture knee angle, then left-leg and right-leg loads sequentially using the same pad.
- Calculate load asymmetry: Your code uses:
  asymmetry={ |L-R| / max(L,R)} x 100%
- Manage four profiles: Keep the latest confirmed analysis, saved-analysis count, largest recorded knee angle, and smallest recorded asymmetry.

```mermaid
flowchart LR
    C["Serial console"] <-->|USART2| S["STM32"]
    S <-->|USART1| R["ESP32 receiver"]
    R <-->|Wi-Fi + UDP| N["Knee and load cell nodes"]
    S <-->|Save and restore| F["Internal flash"]
```

| STM32 connection | Receiver ESP32 connection |
|---|---|
| PA9 — TX | GPIO 16 — RX |
| PA10 — RX | GPIO 17 — TX |
| GND | GND |

For a measurement request, the STM32:
1. Builds a RehabPulse command frame with a CRC and request identifiers.
2. Appends a newline and sends it over UART.
3. Waits while the receiver forwards it to the sensor.
4. Collects the returning UART bytes into a complete frame.
5. Validates the frame and matches it to the pending request.
A missing response produces a timeout after eight seconds.

For flash storage, live readings remain in RAM; confirmed analysis results are saved to flash.

After a complete profile analysis, the program asks whether to save. If the user answers Y, it:
1. Builds a record containing the profile number, analysis results, updated count, and best values.
2. Adds a checksum.
3. Finds the next unused record slot.
4. Unlocks flash and programs the record using HAL_FLASH_Program().
5. Writes a special completion marker last.
6. Reads the record back to verify it.

The project reserves flash sector 7, starting at 0x08060000, with 128 KB available. The linker keeps the application program outside this reserved area

Each save appends a new record, preserving earlier records. On startup, the code scans flash, checks the completion markers and checksums, and restores the latest valid record for each profile. An incomplete save can therefore be ignored while the previous valid result remains available.

When the reserved area fills, it reports STORAGE_FULL; the current implementation does not automatically erase it.

```
User types STREAM BOTH and presses Enter
                  ↓
USART2 interrupt callbacks buffer the received bytes
                  ↓
Main loop processes the bytes and recognizes the complete command
                  ↓
command() enables streaming and sets streamMask = 3
                  ↓
RehabCentral_Poll() starts a load READ
                  ↓
After completion and the scheduled delay, it starts a knee READ
                  ↓
The cycle repeats
```

Queuing operation for UART buffers are managed by the arduino lib but in STM we implemented a ring buffer of 512 bytes

The buffer is filled by the UART tx handler in stm and by the library in esp32

The STM32 checks both message integrity and whether the response belongs to the request it is waiting for. It then applies additional checks before analysis or storage.

VALIDATION in STM32 main processor:
| Check | What it verifies |
|---|---|
| Complete line | Wait until the terminating newline arrives |
| Buffer/character limits | Reject oversized or malformed lines |
| CRC and format | `rp_parse()` checks the checksum, `RP1` format, field count, and numeric values |
| Message type | Accept only `M` — load, `K` — knee, or `R` — command result |


## Networking

### Stage 1
Stage 1 is about getting a sensor onto the RehabPulse Wi-Fi network and ready to receive a command.

The bridge ESP32 (BR01) acts as the AP, or access point. It creates a Wi-Fi network named RehabPulse-Test on channel 1.
- SSID is the network name: RehabPulse-Test.
- Channel is the radio channel the devices use to communicate.
- STA means station. That’s the role of the load-cell ESP32 because it joins the network created by the bridge.

1. Scan: LC01 listens for nearby Wi-Fi networks and finds the SSID RehabPulse-Test.
2. Associate: LC01 asks to join that access point, and BR01 accepts it as a Wi-Fi station.
3. WPA2 key exchange: Using their configured Wi-Fi credentials, the devices establish the keys that protect wireless traffic between them.

-> At this point the wifi link is established

The bridge also runs a DHCP server. Its job is to assign network settings to stations as they join.

| Message | Direction | Meaning |
|---|---|---|
| **Discover** | Sensor → network | “Is there a DHCP server that can give me an address?” |
| **Offer** | Bridge → sensor | “I can offer you `192.168.4.2`.” |
| **Request** | Sensor → network | “I’d like to use the offered `192.168.4.2`.” |
| **Acknowledge** | Bridge → sensor | “Confirmed. You may use that address.” |

The slide also mentions ARP. That’s the mechanism the networking stack uses when it needs to translate a local IPv4 address into a Wi-Fi MAC address. It runs as needed in the background.

LC01 has joined the secured Wi-Fi network, received its IP settings, and is listening for commands on UDP port 4210. No load-cell reading has been requested yet. The remaining job for Stage 2 is for the bridge’s RehabPulse code to learn “node LC01 is reachable at this IP.”

### Stage 2

Stage 2 is where the bridge learns the current IP address of your load-cell node, LC01. At the end of Stage 1, the sensor has joined Wi-Fi and is listening on UDP port 4210. Now the STM32 asks, “Is the load-cell node online?”

Bridge → sensor nodes by broadcast. The bridge sends a UDP packet to 192.168.4.255:4210. Broadcast means both the load-cell and knee ESP32s can receive it. Inside the packet, the target is LC01. The load-cell node recognizes its ID and handles the command. The knee node sees a different ID and ignores it.

Load-cell node → bridge by unicast. LC01 sends PING OK directly to the bridge at 192.168.4.1:4210. Unicast means this reply has one destination. The sensor already has the bridge’s address from Stage 1, and it can also see the sender’s address on the incoming command.

The bridge learns the mapping and forwards the reply. Suppose LC01 was assigned 192.168.4.2. When the bridge receives the reply, it combines two pieces of information from that same packet:


### Stage 3
