# Gopala Smart Cattle Collar (ESP32)

ESP32 firmware for the Gopala cattle monitoring system.

## Features
- GPS tracking (NEO-6M)
- Temperature & humidity (DHT11)
- Motion detection (PIR)
- Geofence with SAFE / WARNING / BREACH zones
- Buzzer alerts
- Local web dashboard
- Sends data to Gopala AI Studio website

## Pin Connections
| Component | ESP32 Pin |
|-----------|-----------|
| GPS TX    | GPIO 16   |
| GPS RX    | GPIO 17   |
| Buzzer    | GPIO 25   |
| DHT11     | GPIO 4    |
| PIR       | GPIO 27   |

## Current ESP32 IP
`10.149.93.82` (local network only)

## How to use
1. Open `gopala_collar.ino` in Arduino IDE / Arduino Cloud
2. Update WiFi credentials if needed
3. Upload to ESP32
4. The device will send data to https://gopala.ai.studio
