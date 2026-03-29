# remote_mp3player
# Remote MP3 Player with Scheduled Playlist (ESP8266 + DFPlayer Mini)
[README.md](https://github.com/user-attachments/files/26330242/README.md)
***

```markdown
# Remote MP3 Player with Scheduled Playlist (ESP8266 + DFPlayer Mini)

A WiFi-enabled MP3 player built on the ESP8266 (LOLIN/WEMOS D1 Mini) that supports:
- **Scheduled playlists** triggered by day of week and time (via NTP)
- **Remote control** via a Telegram bot (play, pause, stop, volume, track)
- **Sequential playlist playback** per schedule entry using the DFPlayer Mini module

---

## Hardware

| Component | Details |
|---|---|
| Microcontroller | LOLIN (WEMOS) D1 Mini / ESP8266 (Wroom2) |
| MP3 Module | DFPlayer Mini |
| Storage | MicroSD card (FAT32, tracks in `/mp3/` folder) |
| Connection | SoftwareSerial (RX: D2 / GPIO4, TX: D1 / GPIO5) |
| Input pin | D3 / GPIO0 (pulled high, Flash button) |
| Restart pin | D7 / GPIO13 |

### Wiring

```

ESP8266 D2 (GPIO4) ──► DFPlayer TX
ESP8266 D1 (GPIO5) ──► DFPlayer RX
ESP8266 GND        ──► DFPlayer GND
ESP8266 3.3V/5V    ──► DFPlayer VCC

```

> Add a 1kΩ resistor in series on the TX line (ESP → DFPlayer RX) to protect the module.

---

## Software Dependencies

Install the following libraries via Arduino Library Manager:

| Library | Author | Purpose |
|---|---|---|
| `DFPlayer_Mini_Mp3_by_Makuna` | Makuna | DFPlayer Mini driver |
| `UniversalTelegramBot` | Brian Lough | Telegram bot integration |
| `ESP8266WiFi` | ESP8266 core | WiFi connectivity |
| `SoftwareSerial` | ESP8266 core | UART for DFPlayer |
| `time.h` | ESP8266 core | NTP time functions |

**Arduino IDE Board:** `LOLIN(WEMOS) D1 R2 & mini` — 80 MHz, 4MB Flash

---

## Configuration

Create a `config.h` file in the same folder as `remote_mp3player.ino` with the following:

```cpp
// config.h
#pragma once

#define WIFI_SSID       "your_wifi_ssid"
#define WIFI_PASSWORD   "your_wifi_password"

#define BOT_TOKEN       "your_telegram_bot_token"
#define CHAT_ID         "your_telegram_chat_id"
```

> `config.h` is **not** committed to the repository. Keep it private.

---

## Features

### Scheduled Playlist

Define one or more schedules in `remote_mp3player.ino`:

```cpp
PlaySchedule schedules[] = {
  // {dayOfWeek, hour, minute, numTracks, {track1, track2, ...}}
  {1, 7, 30, 3, {1, 2, 3}},   // Monday 07:30 → play tracks 1, 2, 3
  {5, 8, 0,  2, {10, 11}}     // Friday 08:00 → play tracks 10, 11
};
```

- **Day of week:** 0 = Sunday … 6 = Saturday
- **Tracks:** Up to 8 tracks per schedule slot (adjustable via `tracks[8]`)
- Tracks play sequentially; the next track starts automatically via the `OnPlayFinished` callback
- Re-triggering within the same minute is suppressed


### SD Card File Naming

The DFPlayer Mini expects MP3 files in the `/mp3/` folder on the SD card, named as:

```
/mp3/0001.mp3
/mp3/0002.mp3
...
```

Track numbers in the schedule correspond to these filenames.

### Telegram Remote Control

Once connected, send commands to your bot:


| Command | Description |
| :-- | :-- |
| `/start` | Show available commands |
| `/track n` | Play track number `n` immediately |
| `/vol n` | Set volume (0–30) |
| `/status` | Show current playing status and time |
| `/stop` | Stop playback |
| `/pause` | Pause playback |
| `/resume` | Resume playback |

> Manual `/track` commands cancel any active scheduled playlist.

---

## NTP Time Sync

The device syncs time on boot using:

- `pool.ntp.org`
- `time.nist.gov`

Timezone is set to **IST (UTC+5:30)** by default:

```cpp
const long gmtOffset_sec      = 19800; // 5.5 * 3600
const int  daylightOffset_sec = 0;
```

Change `gmtOffset_sec` to match your timezone.

---

## Code Structure

```
remote_mp3player/
├── remote_mp3player.ino   # Main sketch
└── config.h               # WiFi & Telegram credentials (not committed)
```


### Key code sections

| Section | Description |
| :-- | :-- |
| `PlaySchedule` struct | Holds day, time, and tracks[] playlist per entry |
| `class Mp3Notify` | DFMiniMp3 callbacks; `OnPlayFinished` advances the playlist |
| `checkSchedule()` | Runs every 5s; starts the matching playlist at the right time |
| `handleTelegramCommands()` | Processes all incoming Telegram bot messages |
| `initTime()` | Configures and waits for NTP time synchronization |
| `connectWiFi()` | Connects to WiFi using credentials from `config.h` |


---

## Debug Output

Debug prints are enabled by default over Serial at **115200 baud**. To disable, comment out this line in the sketch:

```cpp
#define DEBUG_ENABLED
```


---

## Known Limitations

- `SoftwareSerial` on ESP8266 is limited in speed; keep baud at 9600 for the DFPlayer
- The DFPlayer `OnPlayFinished` callback requires `mp3.loop()` to be called in the main `loop()`
- TLS for Telegram is set to `setInsecure()` for compatibility; for production use, configure a proper root certificate anchor

---

## License

MIT License. See `LICENSE` for details.

```

***

Save this as `README.md` in the root of your `remote_mp3player` project folder and push it alongside `remote_mp3player.ino`. Just remember to **not** commit `config.h` — add it to `.gitignore`:

```


# .gitignore

config.h
should have following content

const char* WIFI_SSIDS[] = {
  "HomeWiFi",
  "OfficeWiFi",
  "MobileHotspot"
};

const char* WIFI_PASSWORDS[] = {
  "home_password",
  "office_password",
  "hotspot_password"
};

// ---- Telegram bot configuration ----
// Get token from BotFather
const char* BOT_TOKEN = "YOUR STRING";
// Get chat id from @myidbot or from bot debugging
const char* CHAT_ID   = "YOUR CHAT ID";

```
```

