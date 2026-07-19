# Sally Dial — flashing notes (hardware track)

This is the software-track hand-off for getting `sally-dial.bin` onto the
Axiometa Genesis Mini v1 rev2 (ESP32-S3) and confirming it runs. The software
track does **not** flash hardware — these are the exact commands for whoever
has the board on the bench.

- Board / pinout: see [`HARDWARE.md`](HARDWARE.md) and [`main/board.h`](main/board.h)
- Toolchain used to build: **ESP-IDF v5.2.1**
- Dev port on the reference Mac: **`/dev/cu.usbmodem101`** (native USB-Serial-JTAG)

---

## 0. One-time setup on the flashing machine

```bash
# ESP-IDF 5.2.1 must be installed. On the reference Mac it lives at ~/esp/esp-idf.
source ~/esp/esp-idf/export.sh          # puts idf.py on PATH, sets IDF_PATH

cd firmware/sally-dial
cp main/secrets.h.example main/secrets.h   # then edit: WIFI_SSID / WIFI_PASS / BRIDGE_URL
```

`main/secrets.h` is **gitignored** and must never be committed. If it is
missing, the build stops immediately with:

```
main/secrets.h is missing.
  Create it from the template and add your Wi-Fi + bridge URL:
      cp main/secrets.h.example main/secrets.h
```

`BRIDGE_URL` points at the Mac running `services/sally-dial-bridge`
(`http://<mac-LAN-ip>:8787/prompt`; find the IP with `ipconfig getifaddr en0`).

---

## 1. Build

```bash
source ~/esp/esp-idf/export.sh
cd firmware/sally-dial
idf.py set-target esp32s3     # only needed the first time / after fullclean
idf.py build
```

Healthy result (current):

```
sally-dial.bin binary size 0xe7ed0 bytes. Smallest app partition is 0x100000 bytes. 0x18130 bytes (9%) free.
Project build complete.
```

Artifacts land in `build/`:

| File | Flash offset |
| --- | --- |
| `build/bootloader/bootloader.bin` | `0x0` |
| `build/partition_table/partition-table.bin` | `0x8000` |
| `build/sally-dial.bin` | `0x10000` |

The build is clean (no warnings). If you change the mic pinout (below) or any
`sdkconfig.defaults` value, run `idf.py fullclean && idf.py set-target esp32s3`
before rebuilding so the change is picked up.

---

## 2. Flash + monitor

Plug the board in and confirm the port shows up:

```bash
ls /dev/cu.usbmodem*        # expect /dev/cu.usbmodem101
```

Flash and immediately open the serial monitor:

```bash
idf.py -p /dev/cu.usbmodem101 flash monitor
```

(`Ctrl+]` exits the monitor.) If flashing fails to auto-reset into the
bootloader, hold **BOOT**, tap **RESET**, release **BOOT**, and retry.

Monitor-only, without reflashing:

```bash
idf.py -p /dev/cu.usbmodem101 monitor
```

---

## 3. What a healthy boot log looks like

Serial console is native USB-Serial-JTAG at 115200. A good cold boot prints
roughly this sequence:

```
I (xxx) sally: Sally Dial starting
I (xxx) audio: PDM RX ready: 16000 Hz, clk GPIO17, data GPIO18 (swap=0)
I (xxx) dht11: temperature 21.4 C, humidity 43.0 %      <- only if the DHT11 answers
I (xxx) net: connecting to "<your-ssid>"...
I (xxx) net: got ip 192.168.x.y
```

You should also see/hear/observe:

- Display: `Sally / Booting`, then `Wi-Fi / Connecting`, then `Ready / Hold button`.
- Buzzer: a single short chirp once Wi-Fi is up (the "ready" beep).
- If Wi-Fi fails: one long 400 Hz error tone, `net: wifi connect failed`, and
  a `Wi-Fi error / Check secrets` screen — re-check `main/secrets.h`.

Push-to-talk round trip (button on GPIO 45, active-low):

```
I (xxx) sally: listening...
I (xxx) audio: captured NNNNN frames (X.Xs, NNNNN bytes)
I (xxx) net: HTTP 200: {"transcript":"...","reply":"...","display":{...}}
I (xxx) sally: reply: {"transcript":...}
```

Two beeps on press ("listening"), a short 1.8 kHz blip on release ("sending"),
three beeps when a reply arrives. The reply `title`/`reply` render on the LCD.

---

## 4. Is the PDM mic actually capturing, or silent?

The Port 4 PDM pinout (clk GPIO17 / data GPIO18) is **inferred**, not confirmed
against a schematic — this is the single most likely thing to be wrong on first
flash. Symptoms of a wrong pinout:

- `audio: captured N frames` prints a plausible frame count (capture *runs*),
  **but** the bridge comes back with an empty/failed transcription
  (`could not transcribe`, HTTP 422) or nonsense text, and
- the same silence happens every time regardless of how loud you speak.

Quick way to judge capture without any cloud calls: point the bridge at the
`assistant` target and watch the transcript the bridge logs. Flat silence or
constant noise ⇒ suspect the pinout (or the mic isn't seated in Port 4).

### Flip clock/data without hunting through code

Two supported ways, no driver edits (see the block in `main/board.h`):

1. Build-flag override (leaves source at the documented default):

   ```bash
   idf.py fullclean && idf.py set-target esp32s3
   idf.py build -DPDM_SWAP_CLK_DATA=1
   idf.py -p /dev/cu.usbmodem101 flash monitor
   ```

2. Or edit one line in `main/board.h`:

   ```c
   #define PDM_SWAP_CLK_DATA 1
   ```

Confirm which order you flashed from the boot log — the audio line prints the
effective pins and the swap state:

```
I (xxx) audio: PDM RX ready: 16000 Hz, clk GPIO18, data GPIO17 (swap=1)
```

**Report back to the firmware track:** the confirmed working clk/data order so
`PDM_SWAP_CLK_DATA`'s default can be made canonical in `board.h`.

---

## 5. Values the hardware track still needs to confirm and report back

- **PDM clk/data order** — which of `swap=0` / `swap=1` actually captures voice.
- **LCD panel window/offset** — the driver assumes an ST7735-class 160×80 panel
  with a 24-px row offset (`set_window()` in `main/display.c`). If the image is
  shifted, mirrored, or has a colour-inverted/whitewashed border, report the
  real visible window and offset so the panel init can be corrected.
- **Physical LCD pocket / window dimensions** — for the enclosure, not firmware,
  but note them here while the board is open.
