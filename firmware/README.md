# Sally Dial firmware

ESP-IDF firmware for the Axiometa Genesis Mini v1 rev2 Sally Dial.

Sally Dial is a wireless push-to-talk controller: hold the onboard user
button, speak, release, and the device uploads the recorded audio — plus
DHT11 temperature/humidity metadata — to the Sally Dial bridge. The 0.96"
IPS display shows listening/thinking/reply states and the passive buzzer
gives audible feedback.

Current module layout: Port 1 = passive buzzer, Port 2 = 0.96" IPS display,
Port 3 = DHT11 sensor, Port 4 = PDM microphone.

## Documentation

- [Hardware map](HARDWARE.md) — installed AX22 modules, connector signals,
  ESP32-S3 GPIOs, electrical behaviour, and primary documentation sources.
- [`main/board.h`](main/board.h) — canonical firmware constants for the hardware
  mapping.
- The companion bridge is at `../../services/sally-dial-bridge/`.

## Build and flash

Configure Wi-Fi locally in the gitignored `main/secrets.h`, then:

```bash
source ~/esp/esp-idf/export.sh
idf.py build
idf.py -p /dev/cu.usbmodem101 flash monitor
```

Do not commit `main/secrets.h`; use `main/secrets.h.example` as the template.
