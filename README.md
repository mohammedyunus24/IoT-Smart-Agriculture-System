# IoT Smart Agriculture System

An ESP32-based educational prototype for monitoring simulated soil moisture, temperature, humidity and light, with automatic irrigation control and remote telemetry.

## Current simulation components
- ESP32 DevKit V1
- Potentiometer used as a **soil-moisture input simulator**
- Photoresistor sensor
- DHT22 temperature/humidity sensor
- SSD1306 I2C OLED display
- Relay module used as a simulated pump switch

> Important: The potentiometer is not a real soil-moisture sensor, and the relay output is not a physical pump. This is a Wokwi simulation. Do not connect a real pump or mains voltage to this demo circuit.

## Features
- Periodic sensor sampling
- Soil-moisture percentage estimate with adjustable calibration
- Automatic pump/relay control with hysteresis
- OLED status display
- Wi-Fi connection using Wokwi virtual Wi-Fi
- MQTT telemetry to a public test broker
- FreeRTOS tasks for sensing, display and networking

## Pin map

| Function | ESP32 pin |
|---|---:|
| Soil simulator (potentiometer SIG) | GPIO 34 |
| Light sensor AO | GPIO 35 |
| DHT22 DATA | GPIO 15 |
| Relay IN | GPIO 26 |
| OLED SDA | GPIO 21 |
| OLED SCL | GPIO 22 |

## Wokwi setup
1. Create a new ESP32 Arduino project.
2. Replace `diagram.json` with the supplied file.
3. Replace `sketch.ino` with the supplied sketch.
4. Add the libraries listed in `libraries.txt` using Wokwi Library Manager.
5. Start the simulation and open Serial Monitor.

## Calibration
The soil percentage is an estimate. `SOIL_DRY_RAW` and `SOIL_WET_RAW` are example calibration values. In a real build, measure the sensor output in dry and wet soil and adjust these constants. The potentiometer simulation may need its own observed range calibration.

## MQTT
The example publishes JSON telemetry to the public HiveMQ test broker:
- Host: `broker.hivemq.com`
- Port: `1883`
- Topic: `yunus/smart-agriculture/telemetry`

This is an open demonstration broker. Do not send private or sensitive information. Choose a unique topic before sharing a live demo.

## Planned extensions
- Deep-sleep wake-up demonstration (separate test sketch, since continuous telemetry and deep sleep are competing modes)
- OTA update demonstration (requires a compatible network setup and a separate validation run)
- PCB schematic/layout in EasyEDA
- 3D enclosure concept

## Safety and limitations
This project is an educational simulation. A real irrigation system needs a suitable isolated driver, correctly rated power supply, flyback protection where appropriate, waterproofing, sensor calibration and safe electrical design. Never switch mains voltage in a student prototype.
