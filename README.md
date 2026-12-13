# Remote MP3 Player with Scheduled Playlists

A Wi-Fi-enabled MP3 player built around an **ESP8266 (LOLIN/WEMOS D1 Mini)** and a **DFPlayer Mini**. It plays playlists at configured days and times, and can also be controlled remotely through a Telegram bot.

The current sketch includes playback recovery handling: DFPlayer errors can request a retry, and a scheduled playlist can advance if the current track continues to fail after the configured retry limit.

## Features

- Scheduled playlists based on day of week and local time.
- NTP time synchronization (default timezone: India Standard Time, UTC+05:30).
- Multiple Wi-Fi networks, tried in the order listed in `config.h`.
- Telegram commands for track selection, volume, status, stop, pause and resume.
- Telegram commands restricted to the configured chat ID.
- Sequential playback of tracks in each scheduled playlist.
- DFPlayer error/source-removal event handling and bounded retry attempts.
- Serial debug output at 115200 baud, enabled by default.

## Hardware

| Component | Connection / details |
|---|---|
| Controller | LOLIN/WEMOS D1 Mini / ESP8266 |
| MP3 module | DFPlayer Mini |
| Storage | microSD card supported by the DFPlayer Mini |
| ESP8266 D2 (GPIO4) | SoftwareSerial RX; connect to DFPlayer TX |
| ESP8266 D1 (GPIO5) | SoftwareSerial TX; connect to DFPlayer RX |
| GND | Common ground between ESP8266 and DFPlayer |
| Supply | Connect DFPlayer VCC according to the module and power-supply requirements |

### Wiring

```text
ESP8266 D2 (GPIO4)  <── DFPlayer TX
ESP8266 D1 (GPIO5)  ──> DFPlayer RX
ESP8266 GND         ─── DFPlayer GND
Power supply        ─── DFPlayer VCC
```

A 1 kΩ series resistor on the ESP8266 TX-to-DFPlayer RX line is commonly used for protection. Ensure the DFPlayer and ESP8266 share a common ground and that the supply can handle the DFPlayer's current demand.

The sketch also declares D3/GPIO0 (`arrowHitpin`) and D7/GPIO13 (`restartpin`), but the current program does not configure or use these pins.

## microSD card and audio files

The sketch calls `playMp3FolderTrack(track)`, so place audio files in the DFPlayer's `mp3` folder using four-digit track names:

```text
/mp3/0001.mp3
/mp3/0002.mp3
/mp3/0003.mp3
...
```

The track number in a schedule or Telegram `/track` command refers to the number in this folder. Prepare and test the card with the DFPlayer Mini before installation.

## Software requirements

Use the Arduino IDE with the ESP8266 board package installed.

**Board selection:** `LOLIN(WEMOS) D1 R2 & mini` (select the appropriate flash settings for your board; the original project documentation used 80 MHz and 4 MB flash).

Libraries used by the sketch:

| Library / header | Purpose |
|---|---|
| ESP8266 Arduino core (`ESP8266WiFi.h`) | Wi-Fi connectivity and ESP8266 support |
| `SoftwareSerial.h` | Serial communication with the DFPlayer |
| `DFMiniMp3.h` (Makuna DFMiniMp3 library) | DFPlayer Mini control and callbacks |
| `UniversalTelegramBot.h` | Telegram Bot API integration |
| `ArduinoJson.h` | JSON support used by the Telegram library dependency chain |
| `WiFiClientSecure.h` | Secure client for Telegram |
| `time.h` | NTP/system time functions |

Install the DFMiniMp3 and UniversalTelegramBot libraries using the Arduino IDE Library Manager. Install ArduinoJson if it is not already installed as a dependency. The ESP8266 Wi-Fi, secure client, SoftwareSerial and time headers are provided by the ESP8266 core.

## Configuration: `config.h`

The sketch includes `config.h` and expects the following symbols:

- `WIFI_SSIDS`: an array of Wi-Fi network names.
- `WIFI_PASSWORDS`: a corresponding array of Wi-Fi passwords.
- `BOT_TOKEN`: Telegram bot token.
- `CHAT_ID`: the Telegram chat ID allowed to control the player.

Create `config.h` in the same directory as `remote_mp3player.ino`:

```cpp
#pragma once

// Wi-Fi networks are tried in array order.
// Keep WIFI_SSIDS and WIFI_PASSWORDS the same length.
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

// Telegram bot configuration.
// Create a bot with @BotFather and put its token here.
const char* BOT_TOKEN = "YOUR_TELEGRAM_BOT_TOKEN";

// Chat ID permitted to control this player.
const char* CHAT_ID = "YOUR_TELEGRAM_CHAT_ID";
```

**Keep credentials private.** Do not commit `config.h` or publish your Wi-Fi passwords, Telegram bot token or chat ID. Add the file to `.gitignore`:

```gitignore
config.h
```

The number of entries in `WIFI_SSIDS` and `WIFI_PASSWORDS` must match. The program tries each configured network in turn, allowing a device to connect at different known locations.

## Scheduled playlists

Schedules are defined directly in the `schedules[]` array in `remote_mp3player.ino`. Each entry has this format:

```cpp
{ dayOfWeek, hour, minute, numberOfTracks, { trackNumbers... } }
```

- `dayOfWeek`: `0` = Sunday, `1` = Monday, ..., `6` = Saturday.
- `hour`: 0–23.
- `minute`: 0–59.
- `numberOfTracks`: number of valid track numbers in the list.
- Track list: up to **20** entries per schedule, matching the `tracks[20]` array in `PlaySchedule`.

The current sketch contains two schedule slots per day, at **05:45** and **17:45**. The track lists currently configured are:

| Day | 05:45 playlist | 17:45 playlist |
|---|---|---|
| Sunday | 1, 11, 3, 7, 6, 5 | 1, 4, 2, 10 |
| Monday | 1, 11, 3, 7, 6 | 1, 4, 2, 10 |
| Tuesday | 1, 11, 3, 7, 6, 5, 12, 13 | 1, 4, 2, 10, 8, 12, 13 |
| Wednesday | 1, 11, 3, 7, 6, 5 | 1, 4, 2, 10, 8 |
| Thursday | 1, 11, 3, 7, 6, 5 | 1, 4, 2, 10, 8 |
| Friday | 1, 11, 3, 7, 6, 5, 12, 13 | 1, 4, 2, 10, 8, 12, 13 |
| Saturday | 1, 11, 3, 7, 6, 5 | 1, 4, 2, 10, 8 |

Edit `schedules[]` to change the days, times or tracks. Ensure `numTracks` matches the number of track numbers supplied and does not exceed 20.

The schedule checker runs approximately every five seconds. A matching schedule is started once for that day/hour/minute; the stored last-triggered time prevents repeated triggering during the same minute. Tracks in an active scheduled playlist are started sequentially when the DFPlayer reports that the previous track has finished.

## Telegram remote control

Start a chat with your Telegram bot and send `/start` to display the command list.

| Command | Action |
|---|---|
| `/start` | Display available commands |
| `/track n` | Play track `n` immediately |
| `/vol n` | Set volume from 0 to 30 |
| `/status` | Report playing state, current track, retry count, playlist state and local time (when available) |
| `/stop` | Stop playback and clear the scheduled-playlist state |
| `/pause` | Pause playback |
| `/resume` | Resume playback |

Only messages from the configured `CHAT_ID` are accepted. Other chat IDs receive an `Unauthorized user` response.

A manual `/track n` command clears the active scheduled playlist before starting the requested track. `/stop` also clears the playlist state. `/pause` and `/resume` control playback but do not explicitly clear the playlist state.

## Playback recovery behaviour

The current sketch adds recovery handling around track playback:

- Track starts are sent through `playTrackWithGuard()`, which records the requested track and applies a 200 ms command delay.
- The DFPlayer error callback requests a retry when the program believes playback is active.
- DFPlayer source removal during playback is recorded. If the source is subsequently reported inserted while playback is active, a retry is requested.
- A track can be retried up to **two times** (`MP3_PLAY_RETRY_LIMIT = 2`), with a 500 ms recovery delay (`MP3_RECOVERY_DELAY_MS`).
- When the retry limit is reached during a scheduled playlist, the program advances to the next playlist track. If a manual track fails after its retries, playback state is set to not playing.
- The `/status` response includes the retry count and whether a scheduled playlist is active.

These are event-driven recovery actions based on DFPlayer callbacks; they do not guarantee detection of every possible missing, corrupt or unplayable audio file.

## Time synchronization

At startup, the ESP8266 connects to Wi-Fi and configures time using NTP servers (`pool.ntp.org` and `time.nist.gov`). The configured offset is:

```cpp
const long GMT_OFFSET_SEC = 19800; // UTC+05:30 (IST)
const int DAYLIGHT_OFFSET = 0;
```

Change `GMT_OFFSET_SEC` and `DAYLIGHT_OFFSET` in the sketch for another timezone. The program waits for time synchronization during startup and logs a failure if a valid timestamp is not obtained within its retry window. Scheduled playback depends on valid system time.

## Debugging

Serial debug output is enabled by default at **115200 baud**. To disable the debug macros, comment out:

```cpp
#define DEBUG_ENABLED
```

Useful startup and runtime messages include Wi-Fi connection attempts, assigned IP address, NTP synchronization result, schedule matches, Telegram messages, DFPlayer callbacks and playback retry activity.

## Important implementation notes

- DFPlayer communication uses `SoftwareSerial` at **9600 baud**.
- `mp3.loop()` is called continuously from the main `loop()` and is required to process DFMiniMp3 notifications.
- Telegram HTTPS uses `secureClient.setInsecure()` in this sketch. This disables certificate verification; it is convenient for compatibility/testing but is not the recommended security configuration for a deployed device. Configure certificate validation if stronger TLS security is required.
- Wi-Fi connection is retried indefinitely during startup until one of the configured networks connects.
- The current sketch does not implement automatic Wi-Fi reconnection after a later connection drop.

## Source layout

```text
remote_mp3player/
├── remote_mp3player.ino   # ESP8266 application
├── config.h               # Local credentials; do not commit
└── .gitignore             # Excludes config.h
```

## License

The earlier project README states that the project is under the MIT License. Retain that statement only if the repository includes the corresponding `LICENSE` file and the project owner intends to distribute it under MIT terms.
