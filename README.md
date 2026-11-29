# Jerry-Birthday
HAPPY BIRTHDAY JERRY! this will be the github code for the LED matrix display if you want to play around with the settings in more detail. I set up a webserver to make things easier for uploading certain images and stuff, so you won't have to worry too much. If something breaks or blows up just let me know (DO NOT CONNECT USB PORT WHILE PROGRAMMING WHEN THE WALL ADAPTER IS ALSO PLUGGED IN. IT WILL EXPLODE). Also Lmk if you wanna enhance the capabilities of this later on, because I've thought of using an IMU and implementing some type of fluid dynamics simulation but the esp32's compute power may constrain it. Maybe with low particle counts or something but ANWAYS, enjoy!

(just so you know, everything after this is most DEFINITELY clauded)
# Alright, lets bounce⚽ 

**A personalised, phone-controlled LED stadium.**

PixelPitch turns an ESP32 and a 64 × 32 HUB75 RGB LED matrix into a standalone display. It creates its own Wi-Fi network, hosts a web app on the device, and lets you pick animations, adjust brightness, and upload your own images and GIFs, all from a phone with no internet connection or companion app.

Built as a birthday gift covering embedded firmware, networking, real-time display drivers, filesystem management and front-end development.

---

## Features

- **Self-contained Wi-Fi access point.** The ESP32 hosts the network and the website, so no router or internet is needed.
- **Mobile-first web app** with a dark sports-tech design, live connection status and a display preview.
- **Built-in animations:** bouncing soccer ball, birthday message, goal celebration.
- **Custom image upload.** Images are resized to 64 × 32 in the browser and converted to RGB565 before upload.
- **GIF library.** Upload GIFs from your phone, store them on the device, play, delete one, or delete all.
- **Brightness control and display power toggle.**
- **Flicker-free rendering** using double-buffered DMA output.
- **Responsive playback.** The display loop is non-blocking, so the web interface stays usable while animations play.

---

## Status

| Feature | Status |
|---|---|
| Wi-Fi access point, web server, LittleFS hosting | ✅ Working |
| Built-in animations, brightness, power control | ✅ Working |
| Custom image upload | ✅ Working |
| GIF upload, storage, playback, deletion | 🧪 Implemented, being tested on hardware |
| Double-buffered rendering | 🧪 Implemented, being tested on hardware |
| Rotating soccer ball (sprite frames) | 📝 Planned |
| Browser-side GIF/MP4 → raw frame conversion | 📝 Planned |

---

## Hardware

| Part | Notes |
|---|---|
| ESP32 DevKit V1 | Programmed over USB |
| 64 × 32 HUB75 RGB LED matrix | 1 panel, no chaining |
| 5 V regulated power supply | Size for the panel; LED matrices can draw several amps at full white |

### Pin mapping (do not change without re-wiring)

| Signal | GPIO | Signal | GPIO |
|---|---|---|---|
| R1 | 25 | A | 23 |
| G1 | 26 | B | 19 |
| B1 | 27 | C | 5 |
| R2 | 14 | D | 17 |
| G2 | 12 | E | not used (-1) |
| B2 | 13 | LAT | 4 |
| | | OE | 15 |
| | | CLK | 16 |

> **Power tip:** power the panel from its own 5 V supply with thick wires, and share ground with the ESP32. An unstable supply is the most common cause of flicker and wrong colours.

---

## Project structure

```
jerry_birthday_matrix/
├── jerry_birthday_matrix      # Firmware (Wi-Fi, web server, display, GIF player)
├── data/               # Website, uploaded to the ESP32's LittleFS
│   ├── index.html
│   ├── style.css
│   └── script.js
├── README.md
├── .gitignore
└── LICENSE
```

---

## Getting started

### 1. Install the software

- **Arduino IDE 2.x** with the **ESP32 board package** (Boards Manager → "esp32" by Espressif).
- Libraries (Library Manager):
  - `ESP32-HUB75-MatrixPanel-I2S-DMA`
  - `AnimatedGIF` by Larry Bank (v2.x)
- The built-in `WiFi`, `WebServer` and `LittleFS` libraries come with the ESP32 package.
- A **LittleFS upload plugin** for Arduino IDE 2.x (for example `arduino-littlefs-upload`) so you can upload the `data/` folder.

### 2. Board settings

- Board: **ESP32 Dev Module**
- Partition Scheme: one with a large filesystem area, such as **No OTA (2MB APP / 2MB SPIFFS)**. The partition scheme sets how much space is left for saved GIFs.
 --> didn't have to worry abt this on my part
### 3. Upload (two separate steps)

The firmware and the website live in different places on the chip, so they are uploaded separately.

| What you changed | How to upload |
|---|---|
| `jerry_birthday_matrix.ino` | Normal **Upload** button |
| Anything in `data/` | **LittleFS upload** (command palette: `Ctrl/Cmd + Shift + P` → "Upload LittleFS to ESP32") |
(specifically Upload LittleFS to Pico/ESP8266/ESP32)
Close the Serial Monitor before a LittleFS upload, or it will fail. Uploading `data/` rewrites the filesystem, which **erases saved GIFs**.

### 4. Connect

1. On your phone, join the Wi-Fi network named in `WIFI_NAME` (default `PixelPitch`).
2. Open **http://192.168.4.1**. --> this IP directly, doesn't change at all

To change the network name or password, edit `WIFI_NAME` and `WIFI_PASSWORD` at the top of `jerry_birthday_matrix.ino`. Don't commit your real password to a public repository.

---

## Using the web app

- **Animations:** tap a card to switch.
- **GIF library:** play or delete saved GIFs, or delete all.
- **Upload a GIF:** choose a file, preview it, then *Save & play*.
- **Upload an image:** choose a file, check the 64 × 32 preview, then upload.
- **Brightness and power:** slider and toggle.

**GIF limits:** 400 KB per file, up to 12 GIFs, width up to 480 px. Frames are scaled to fit 64 × 32 (letterboxed). Small, simple GIFs, ideally close to 64 × 32, look best and play most smoothly.

---

## HTTP API

All endpoints return JSON unless an error is plain text.

| Endpoint | Method | Purpose |
|---|---|---|
| `/api/status` | GET | Current mode, brightness, power, active GIF |
| `/api/animation?name=soccer\|birthday\|goal\|image` | POST | Select a built-in animation |
| `/api/brightness?value=0-255` | POST | Set brightness |
| `/api/display?enabled=true\|false` | POST | Display on/off |
| `/api/image` | POST | Upload a 64×32 RGB565 image (4096 bytes, multipart) |
| `/api/gifs` | GET | List saved GIFs and storage usage |
| `/api/gif/upload` | POST | Upload a GIF (multipart) |
| `/api/gif/play?name=x.gif` | POST | Play a saved GIF |
| `/api/gif/delete?name=x.gif` | POST | Delete one GIF |
| `/api/gif/clear` | POST | Delete all GIFs |

---

## Customising it: adding your own code

PixelPitch is designed to be extended. Most changes fall into three categories.

### A. Add a new built-in animation (copy and paste this into claude along with code or something and it'll figure it out)

Example: a scrolling rainbow. This touches the firmware and the website.

**1. Firmware (`jerry_birthday_matrix`)**

Add a mode to the enum:

```cpp
enum AnimationMode {
  SOCCER,
  BIRTHDAY,
  GOAL,
  CUSTOM_IMAGE,
  GIF_PLAYER,
  RAINBOW        // new
};
```

Write the render function (draw only; the loop handles timing and buffer swapping):

```cpp
uint16_t colorWheel(uint8_t pos) {
  if (pos < 85)  return dma_display->color565(pos * 3, 255 - pos * 3, 0);
  if (pos < 170) { pos -= 85;  return dma_display->color565(255 - pos * 3, 0, pos * 3); }
  pos -= 170;
  return dma_display->color565(0, pos * 3, 255 - pos * 3);
}

void renderRainbow() {
  static uint8_t offset = 0;
  for (int x = 0; x < 64; x++) {
    dma_display->drawFastVLine(x, 0, 32, colorWheel((uint8_t)(x * 4 + offset)));
  }
  offset += 3;
}
```

Add it to the `switch` in `updateDisplay()`:

```cpp
case RAINBOW:
  renderRainbow();
  break;
```

Let the API select it, in `handleAnimation()`:

```cpp
else if (name == "rainbow") {
  newMode = RAINBOW;
}
```

Report it in `handleStatus()`:

```cpp
if (currentMode == RAINBOW) mode = "rainbow";
```

**2. Website (`data/index.html`)**

Add a card inside the `animation-grid`:

```html
<button class="animation-card" data-animation="rainbow">
  <span class="animation-icon">🌈</span>
  <span class="animation-name">Rainbow</span>
  <span class="animation-description">Colour sweep</span>
</button>
```

No JavaScript changes are needed. Cards are wired up automatically from `data-animation`.

**3. Upload both** the sketch (normal upload) and `data/` (LittleFS upload).

### B. Change the look of the website

Edit `data/style.css` (colours are CSS variables at the top: `--green`, `--background`, `--surface`, ...) or `data/index.html`, then do a **LittleFS upload**. No firmware re-upload is needed.

> Tip: the website can be developed on a PC first. Open `data/index.html` in a browser to iterate on layout, then upload to the ESP32 to test against the real API.

### C. Add a new API endpoint

1. Write a handler function in `jerry_birthday_matrix`.
2. Register it in `setupWebServer()`:

```cpp
server.on("/api/myfeature", HTTP_POST, handleMyFeature);
```

3. Call it from `data/script.js`, using the existing helper:

```js
await apiPost("/api/myfeature", { value: 42 });
```

4. Upload the sketch, plus `data/` if you changed the website.

### Rules to keep it stable

- Keep `loop()` non-blocking. Never use long `delay()` calls, or the website will stop responding.
- Draw with `dma_display`, and call `dma_display->flipDMABuffer()` once per finished frame (the existing code already does this).
- Don't change the pin mapping or panel resolution unless the wiring changes.
- Keep each upload endpoint's size limits to protect the ESP32's RAM and flash.

---

## Updating the project on GitHub

```bash
git add .
git commit -m "Add rainbow animation"
git push
```

Add a `.gitignore` for build output and editor files, and keep secrets (such as a real Wi-Fi password) out of commits.

---

## Troubleshooting

| Problem | Try |
|---|---|
| Website shows "File not found" | Upload `data/` with the LittleFS tool |
| Saved GIFs vanished | A LittleFS upload erased them; re-upload GIFs |
| LittleFS upload fails | Close the Serial Monitor; check the partition scheme |
| Flicker or wrong colours | Check the 5 V supply, wire thickness and shared ground |
| "Not enough storage space" | Delete GIFs, or pick a partition scheme with more filesystem space |
| GIF rejected | Must be a valid GIF, ≤ 400 KB and ≤ 480 px wide |
| Display fails to start | Check the Serial log; if RAM is the issue, set `config.double_buff = false` |
| Upload fails with "Failed to fetch" | Stay close to the device; the page retries GIF uploads automatically |

---

## Roadmap

- Rotating soccer-ball animation from precomputed sprite frames
- Browser-side conversion of GIF and MP4 to raw 64 × 32 frames for smoother, sharper playback
- Persistent custom image (survive reboot)
- Playlist and scheduling

---

## Credits

- [ESP32-HUB75-MatrixPanel-I2S-DMA](https://github.com/mrcodetastic/ESP32-HUB75-MatrixPanel-DMA)
- [AnimatedGIF](https://github.com/bitbank2/AnimatedGIF) by Larry Bank

## License

See [LICENSE](LICENSE).
