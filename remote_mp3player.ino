/****************************************************
 * USER CONFIGURATION SECTION
 * Edit these values to match your setup
 ****************************************************/

// ---- Compile-time debug macro ----
// Comment out the next line to disable debug prints
#define DEBUG_ENABLED

#ifdef DEBUG_ENABLED
#define DBG_PRINT(x) Serial.print(x)
#define DBG_PRINTLN(x) Serial.println(x)
#else
#define DBG_PRINT(x)
#define DBG_PRINTLN(x)
#endif

#include "config.h"

// ---- DFPlayer Mini pins (SoftwareSerial) ----
// Choose suitable pins for RX/TX (ESP8266 supports limited SoftwareSerial speeds)
#include <SoftwareSerial.h>
static const uint8_t DFPLAYER_RX_PIN = 4; // D2 pin Wroom2 ESP receives from DFPlayer TX
static const uint8_t DFPLAYER_TX_PIN = 5; // D1 pin Wroom2 ESP sends to DFPlayer RX

const int arrowHitpin = 0; // D3 pin in Wroom2 Pulled high in Flash button
//const int builtinledPin = 16;
const int restartpin = 13; // D7 pin in D1 mini v2

// ---- NTP configuration ----
const char* NTP_SERVER = "in.pool.ntp.org";
const long GMT_OFFSET_SEC = 19800; // e.g. IST = 5.5h * 3600 = 19800
const int DAYLIGHT_OFFSET = 0;     // adjust if needed

// ---- Default MP3 settings ----
uint16_t g_currentTrack = 1; // Will hold the currently requested track
uint8_t g_currentVol   = 20; // 0-30 for DFPlayer

// ---- Compile-time schedule ----
// Day of week: 0 = Sunday, 1 = Monday, ... 6 = Saturday
// Each schedule now has an array of tracks (a playlist) and a length.
typedef struct {
  uint8_t dayOfWeek;    // 0-6
  uint8_t hour;         // 0-23
  uint8_t minute;       // 0-59
  uint8_t numTracks;    // how many valid entries in tracks[]
  uint16_t tracks[20];   // playlist for this time slot (adjust size as needed)
} PlaySchedule;

// Example schedules: playlists at specific times
PlaySchedule schedules[] = {
  // Example: Saturday 14:54 -> play 6 tracks in sequence
  {0, 5, 45, 6, {1, 11, 3, 7,6,5}},
  {0, 17, 45, 4, {1, 4, 2,10 }},

  {1, 5, 45, 5, {1, 11, 3, 7, 6 }},
  {1, 17, 45, 4, {1, 4,2,10}},

  {2, 5, 45, 8, {1, 11, 3, 7, 6, 5,12,13}},
  {2, 17, 45, 7, {1, 4,2,10,8,12,13 }},

  {3, 5, 45, 6, {1, 11, 3, 7, 6, 5}},
  {3, 17, 45, 5, {1, 4,2,10,8 }},

  {4, 5, 45, 6, {1, 11, 3, 7, 6, 5}},
  {4, 17, 45,  5, {1, 4,2,10,8 }},

  {5, 5, 45, 8, {1, 11, 3, 7, 6, 5, 12, 13}},
  {5, 17, 45,  7, {1, 4,2,10,8,12,13 }},

  {6, 5, 45, 6, {1, 11, 3, 7, 6, 5}},
  {6, 17, 45,  5, {1, 4,2,10,8 }}

};

const size_t NUM_SCHEDULES = sizeof(schedules) / sizeof(schedules[0]);

// To avoid re-triggering within the same minute
int lastScheduledDay  = -1;
int lastScheduledHour = -1;
int lastScheduledMin  = -1;

/****************************************************
 * INCLUDE LIBRARIES
 ****************************************************/

#include <ESP8266WiFi.h>
#include <WiFiClientSecure.h>
#include <UniversalTelegramBot.h> // Universal Arduino Telegram Bot Library
#include <time.h>                 // NTP time functions

// DFMiniMp3 library by Makuna
#include <DFMiniMp3.h>

// MP3 player state
extern bool g_isPlaying;

// Playlist state for scheduled playback
extern int  g_activeScheduleIndex;
extern int  g_playlistPos;
extern bool g_playlistActive;
/****************************************************
 * DFMINI CALLBACKS
 * Implement callbacks used by DFMiniMp3 template
 ****************************************************/

class Mp3Notify {
public:
  // Called on error
  static void OnError(DFMiniMp3<SoftwareSerial, Mp3Notify>& mp3,
                      uint16_t errorCode) {
    DBG_PRINT("DFMini Error: ");
    DBG_PRINTLN(errorCode);
  }

  // Called when a track finishes playing
  static void OnPlayFinished(DFMiniMp3<SoftwareSerial, Mp3Notify>& mp3,
                             DfMp3_PlaySources source,
                             uint16_t track) {
    DBG_PRINT("Track finished: ");
    DBG_PRINT(track);
    DBG_PRINT(" from source ");
    DBG_PRINTLN((int)source);

    // If we are in scheduled playlist mode, advance to next track
    if (g_playlistActive && g_activeScheduleIndex >= 0) {
      PlaySchedule &ps = schedules[g_activeScheduleIndex];

      g_playlistPos++;
      if (g_playlistPos < ps.numTracks) {
        uint16_t nextTrack = ps.tracks[g_playlistPos];
        DBG_PRINT("Playlist next track: ");
        DBG_PRINTLN(nextTrack);
        g_currentTrack = nextTrack;
        mp3.playMp3FolderTrack(g_currentTrack);
        g_isPlaying = true;
      } else {
        // Playlist completed
        DBG_PRINTLN("Playlist finished");
        g_playlistActive      = false;
        g_activeScheduleIndex = -1;
        g_playlistPos         = -1;
        g_isPlaying           = false;
      }
    } else {
      // Non-playlist track finished (manual /track etc.)
      g_isPlaying = false;
    }
  }

  static void OnPlaySourceOnline(DFMiniMp3<SoftwareSerial, Mp3Notify>& mp3,
                                 DfMp3_PlaySources source) {
    DBG_PRINT("Play source online: ");
    DBG_PRINTLN((int)source);
  }

  static void OnPlaySourceInserted(DFMiniMp3<SoftwareSerial, Mp3Notify>& mp3,
                                   DfMp3_PlaySources source) {
    DBG_PRINT("Play source inserted: ");
    DBG_PRINTLN((int)source);
  }

  static void OnPlaySourceRemoved(DFMiniMp3<SoftwareSerial, Mp3Notify>& mp3,
                                  DfMp3_PlaySources source) {
    DBG_PRINT("Play source removed: ");
    DBG_PRINTLN((int)source);
  }
};

/****************************************************
 * GLOBAL OBJECTS
 ****************************************************/

// Software serial for DFPlayer Mini
SoftwareSerial dfSerial(DFPLAYER_RX_PIN, DFPLAYER_TX_PIN); // RX, TX

// DFMiniMp3 instance with SoftwareSerial backend
DFMiniMp3<SoftwareSerial, Mp3Notify> mp3(dfSerial);

// Telegram bot
WiFiClientSecure secureClient;
UniversalTelegramBot bot(BOT_TOKEN, secureClient);

// Telegram polling control
unsigned long lastBotCheck = 0;
const unsigned long BOT_CHECK_INTERVAL_MS = 1500;

// MP3 player state
bool g_isPlaying = false;

// Playlist state for scheduled playback
int  g_activeScheduleIndex = -1; // which schedule is currently playing, -1 = none
int  g_playlistPos         = -1; // index within tracks[] of that schedule
bool g_playlistActive      = false; // true while we are auto-playing a schedule

/****************************************************
 * HELPER FUNCTIONS
 ****************************************************/
const size_t WIFI_NETWORK_COUNT = sizeof(WIFI_SSIDS) / sizeof(WIFI_SSIDS[0]);

// Configurable timeout per SSID attempt
const uint32_t WIFI_CONNECT_TIMEOUT_MS = 20000;

bool connectWiFi(uint32_t timeoutMs = WIFI_CONNECT_TIMEOUT_MS) {
  DBG_PRINTLN("Connecting to WiFi...");
  WiFi.mode(WIFI_STA);

  for (size_t i = 0; i < WIFI_NETWORK_COUNT; i++) {
    DBG_PRINT("Trying SSID: ");
    DBG_PRINTLN(WIFI_SSIDS[i]);

    WiFi.disconnect();
    delay(200);

    WiFi.begin(WIFI_SSIDS[i], WIFI_PASSWORDS[i]);

    uint32_t startMs = millis();

    while (WiFi.status() != WL_CONNECTED && (millis() - startMs) < timeoutMs) {
      delay(500);
      DBG_PRINT(".");
    }

    DBG_PRINTLN("");

    if (WiFi.status() == WL_CONNECTED) {
      DBG_PRINT("WiFi connected to: ");
      DBG_PRINTLN(WIFI_SSIDS[i]);
      DBG_PRINT("IP: ");
      DBG_PRINTLN(WiFi.localIP());
      return true;
    }

    DBG_PRINT("Failed to connect to: ");
    DBG_PRINTLN(WIFI_SSIDS[i]);
  }

  DBG_PRINTLN("Failed to connect to all configured WiFi networks.");
  return false;
}

#include <TZ.h> // if you use it; otherwise safe to remove if not needed

// In your config section
const long gmtOffset_sec      = 19800; // IST: 5.5 * 3600
const int  daylightOffset_sec = 0;     // 0 or 3600

void initTime() {
  DBG_PRINTLN("Configuring NTP...");

  configTime(gmtOffset_sec, daylightOffset_sec,
             "pool.ntp.org", "time.nist.gov");

  // Wait up to 45 seconds for sync with more verbose logging
  DBG_PRINT("NTP sync in progress");
  time_t now   = time(nullptr);
  int    retries = 0;
  while (now < 1609459200L && retries < 90) { // 1609459200 = 2021-01-01 epoch
    delay(500);
    DBG_PRINT(".");
    now = time(nullptr);
    retries++;

    // Print actual timestamp every 10 retries to diagnose
    if (retries % 10 == 0) {
      DBG_PRINT(" [now=");
      DBG_PRINT(now);
      DBG_PRINT("]");
    }
  }
  DBG_PRINTLN("");

  if (now < 1609459200L) {
    DBG_PRINTLN("NTP sync FAILED - check your network/firewall");
    DBG_PRINT("Current timestamp: ");
    DBG_PRINTLN(now); // Should be ~0 or very small
  } else {
    DBG_PRINTLN("NTP sync SUCCESS");
    struct tm timeinfo;
    localtime_r(&now, &timeinfo);
    char buf[64];
    strftime(buf, sizeof(buf), "%Y-%m-%d %H:%M:%S %A", &timeinfo);
    DBG_PRINT("Local time: ");
    DBG_PRINTLN(buf);
  }
}

// Return current local time as tm struct
bool getLocalTimeStruct(struct tm* timeInfo) {
  time_t now = time(nullptr);
  if (now < 8 * 3600 * 2) {
    // time not set
    return false;
  }
  localtime_r(&now, timeInfo);
  return true;
}

// Check play schedule once a minute
void checkSchedule() {
  struct tm timeInfo;
  if (!getLocalTimeStruct(&timeInfo)) {
    return; // time not ready
  }

  int currentDay  = timeInfo.tm_wday; // 0-6, Sunday=0
  int currentHour = timeInfo.tm_hour;
  int currentMin  = timeInfo.tm_min;

  // Avoid re-triggering in the same minute
  if (currentDay  == lastScheduledDay &&
      currentHour == lastScheduledHour &&
      currentMin  == lastScheduledMin) {
    return;
  }

  for (size_t i = 0; i < NUM_SCHEDULES; i++) {
    PlaySchedule& s = schedules[i];
    if (s.dayOfWeek == currentDay &&
        s.hour      == currentHour &&
        s.minute    == currentMin) {

      DBG_PRINT("Schedule match -> Playlist tracks: ");
      DBG_PRINTLN(s.numTracks);

      if (s.numTracks > 0) {
        g_activeScheduleIndex = (int)i;
        g_playlistPos         = 0;
        g_playlistActive      = true;

        g_currentTrack = s.tracks[g_playlistPos];
        mp3.playMp3FolderTrack(g_currentTrack); // depends on card file naming
        g_isPlaying = true;
      }

      lastScheduledDay  = currentDay;
      lastScheduledHour = currentHour;
      lastScheduledMin  = currentMin;
      break;
    }
  }
}

// Simple helper to send messages only to authorized chat
bool isAuthorizedChat(const String& chat_id) {
  DBG_PRINTLN(chat_id);
  return (chat_id == CHAT_ID);
}

// Parse track number from a string like "/track 5"
int parseIntAfterSpace(const String& text) {
  int idx = text.indexOf(' ');
  if (idx < 0) return -1;
  String numStr = text.substring(idx + 1);
  numStr.trim();
  if (numStr.length() == 0) return -1;
  return numStr.toInt();
}

/****************************************************
 * TELEGRAM COMMAND HANDLER
 ****************************************************/

void handleTelegramCommands(int numNewMessages) {
  DBG_PRINT("New Telegram messages: ");
  DBG_PRINTLN(numNewMessages);

  for (int i = 0; i < numNewMessages; i++) {
    String chat_id = String(bot.messages[i].chat_id);
    String text    = bot.messages[i].text;
    String from    = bot.messages[i].from_name;

    DBG_PRINT("Message from ");
    DBG_PRINT(from);
    DBG_PRINT(": ");
    DBG_PRINTLN(text);

    if (!isAuthorizedChat(chat_id)) {
      bot.sendMessage(chat_id, "Unauthorized user", "");
      continue;
    }

    if (text == "/start") {
      String welcome = "Welcome, " + from + ".\n";
      welcome += "Commands:\n";
      welcome += "/track n  - Play track n\n";
      welcome += "/vol n    - Set volume (0-30)\n";
      welcome += "/status   - Query player status\n";
      welcome += "/stop     - Stop playing\n";
      welcome += "/pause    - Pause playing\n";
      welcome += "/resume   - Resume playing\n";
      bot.sendMessage(chat_id, welcome, "");
    }
    else if (text.startsWith("/track")) {
      int t = parseIntAfterSpace(text);
      if (t <= 0) {
        bot.sendMessage(chat_id, "Usage: /track n", "");
        continue;
      }
      g_playlistActive      = false; // stop any scheduled playlist
      g_activeScheduleIndex = -1;
      g_playlistPos         = -1;

      g_currentTrack = (uint16_t)t;
      mp3.playMp3FolderTrack(g_currentTrack);
      g_isPlaying = true;
      String msg = "Playing track ";
      msg += g_currentTrack;
      bot.sendMessage(chat_id, msg, "");
    }
    else if (text.startsWith("/vol")) {
      int v = parseIntAfterSpace(text);
      if (v < 0 || v > 30) {
        bot.sendMessage(chat_id, "Volume must be 0-30", "");
        continue;
      }
      g_currentVol = (uint8_t)v;
      mp3.setVolume(g_currentVol);
      String msg = "Volume set to ";
      msg += g_currentVol;
      bot.sendMessage(chat_id, msg, "");
    }
    else if (text == "/status") {
      struct tm timeInfo;
      String msg;
      msg.reserve(120);
      msg  = "MP3 status:\n";
      msg += "Playing: ";
      msg += (g_isPlaying ? "YES" : "NO");
      msg += "\nTrack: ";
      msg += g_currentTrack;

      if (getLocalTimeStruct(&timeInfo)) {
        char buf[32];
        strftime(buf, sizeof(buf), "%Y-%m-%d %H:%M:%S", &timeInfo);
        msg += "\nTime: ";
        msg += buf;
      }
      bot.sendMessage(chat_id, msg, "");
    }
    else if (text == "/stop") {
      mp3.stop();
      g_isPlaying        = false;
      g_playlistActive   = false;
      g_activeScheduleIndex = -1;
      g_playlistPos      = -1;
      bot.sendMessage(chat_id, "Playback stopped", "");
    }
    else if (text == "/pause") {
      mp3.pause();
      g_isPlaying = false;
      bot.sendMessage(chat_id, "Playback paused", "");
    }
    else if (text == "/resume") {
      mp3.start();
      g_isPlaying = true;
      bot.sendMessage(chat_id, "Playback resumed", "");
    }
    else {
      bot.sendMessage(chat_id,
                      "Unknown command. Type /start for help.",
                      "");
    }
  }
}

/****************************************************
 * ARDUINO SETUP
 ****************************************************/

void setup() {
  Serial.begin(115200);
  DBG_PRINTLN("\nBooting...");

  // DFPlayer serial
  dfSerial.begin(9600); // DFPlayer default baud
  mp3.begin();          // Initialize DFPlayer
  delay(1000);
  // Set initial volume
  mp3.setVolume(g_currentVol);

  // WiFi
  while ( connectWiFi(WIFI_CONNECT_TIMEOUT_MS) == false );

  // NTP time
  initTime();

  // Telegram TLS root cert: ESP8266 core usually provides TELEGRAM_CERTIFICATE_ROOT macro
  secureClient.setInsecure();
  // For production, you should set real root certs.

  DBG_PRINTLN("Setup complete");
}

/****************************************************
 * ARDUINO LOOP
 ****************************************************/

unsigned long lastScheduleCheckMs = 0;

void loop() {
  // Periodically poll Telegram
  if (millis() - lastBotCheck > BOT_CHECK_INTERVAL_MS) {
    int numNewMessages = bot.getUpdates(bot.last_message_received + 1);
    while (numNewMessages) {
      handleTelegramCommands(numNewMessages);
      numNewMessages = bot.getUpdates(bot.last_message_received + 1);
    }
    lastBotCheck = millis();
  }

  // Periodically check schedule (every ~5 seconds; internal logic ensures minute-level trigger)
  if (millis() - lastScheduleCheckMs > 5000) {
    checkSchedule();
    lastScheduleCheckMs = millis();
  }

  // Let DFMiniMp3 process notifications (if needed)
  mp3.loop(); // non-blocking; required for some features
}
