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
#include <SoftwareSerial.h>
static const uint8_t DFPLAYER_RX_PIN = 4;   // D2 pin, ESP receives from DFPlayer TX
static const uint8_t DFPLAYER_TX_PIN = 5;   // D1 pin, ESP sends to DFPlayer RX

const int arrowHitpin = 0;
const int restartpin = 13;

// ---- NTP configuration ----
const char* NTP_SERVER = "in.pool.ntp.org";
const long GMT_OFFSET_SEC = 19800;
const int DAYLIGHT_OFFSET = 0;

// ---- Default MP3 settings ----
uint16_t g_currentTrack = 1;
uint8_t  g_currentVol   = 20;

// ---- Robust playback configuration ----
const uint8_t MP3_PLAY_RETRY_LIMIT = 2;
const uint16_t MP3_PLAY_CMD_DELAY_MS = 200;
const uint16_t MP3_RECOVERY_DELAY_MS = 500;

bool g_trackStartPending = false;
uint32_t g_trackStartMillis = 0;
uint16_t g_pendingTrack = 0;
uint8_t g_currentTrackRetryCount = 0;
bool g_skipToNextRequested = false;
bool g_retryRequested = false;
bool g_sourceRemovedDuringTrack = false;

struct PlaySchedule {
  uint8_t dayOfWeek;
  uint8_t hour;
  uint8_t minute;
  uint8_t numTracks;
  uint16_t tracks[20];
};

PlaySchedule schedules[] = {
  {0, 5, 45, 6, {1, 11, 3, 7, 6, 5}},
  {0, 17, 45, 4, {1, 4, 2, 10}},
  {1, 5, 45, 5, {1, 11, 3, 7, 6}},
  {1, 17, 45, 4, {1, 4, 2, 10}},
  {2, 5, 45, 8, {1, 11, 3, 7, 6, 5, 12, 13}},
  {2, 17, 45, 7, {1, 4, 2, 10, 8, 12, 13}},
  {3, 5, 45, 6, {1, 11, 3, 7, 6, 5}},
  {3, 17, 45, 5, {1, 4, 2, 10, 8}},
  {4, 5, 45, 6, {1, 11, 3, 7, 6, 5}},
  {4, 17, 45, 5, {1, 4, 2, 10, 8}},
  {5, 5, 45, 8, {1, 11, 3, 7, 6, 5, 12, 13}},
  {5, 17, 45, 7, {1, 4, 2, 10, 8, 12, 13}},
  {6, 5, 45, 6, {1, 11, 3, 7, 6, 5}},
  {6, 17, 45, 5, {1, 4, 2, 10, 8}}
};
const size_t NUM_SCHEDULES = sizeof(schedules) / sizeof(schedules[0]);

int lastScheduledDay = -1;
int lastScheduledHour = -1;
int lastScheduledMin = -1;

#include <ESP8266WiFi.h>
#include <WiFiClientSecure.h>
#include <UniversalTelegramBot.h>
#include <ArduinoJson.h>
#include <time.h>
#include <DFMiniMp3.h>

bool g_isPlaying = false;
int g_activeScheduleIndex = -1;
int g_playlistPos = -1;
bool g_playlistActive = false;

class Mp3Notify;
typedef DFMiniMp3<SoftwareSerial, Mp3Notify> DfMp3;

void clearPlaylistState();
bool playTrackWithGuard(uint16_t track);
void requestRetryCurrentTrack();
void requestSkipToNextTrack();
void playNextTrackInPlaylist();
void retryOrSkipCurrentTrack();
void processDeferredPlaybackRecovery();

class Mp3Notify {
public:
  static void OnError(DfMp3& mp3Ref, uint16_t errorCode) {
    DBG_PRINT("DFMini Error: ");
    DBG_PRINTLN(errorCode);
    if (g_isPlaying) {
      requestRetryCurrentTrack();
    }
  }

  static void OnPlayFinished(DfMp3& mp3Ref, DfMp3_PlaySources source, uint16_t track) {
    DBG_PRINT("Track finished: ");
    DBG_PRINT(track);
    DBG_PRINT(" from source ");
    DBG_PRINTLN((int)source);

    g_currentTrackRetryCount = 0;
    g_trackStartPending = false;
    g_sourceRemovedDuringTrack = false;

    if (g_playlistActive && g_activeScheduleIndex >= 0) {
      playNextTrackInPlaylist();
    } else {
      g_isPlaying = false;
    }
  }

  static void OnPlaySourceOnline(DfMp3& mp3Ref, DfMp3_PlaySources source) {
    DBG_PRINT("Play source online: ");
    DBG_PRINTLN((int)source);
  }

  static void OnPlaySourceInserted(DfMp3& mp3Ref, DfMp3_PlaySources source) {
    DBG_PRINT("Play source inserted: ");
    DBG_PRINTLN((int)source);
    if (g_sourceRemovedDuringTrack && g_isPlaying) {
      requestRetryCurrentTrack();
    }
  }

  static void OnPlaySourceRemoved(DfMp3& mp3Ref, DfMp3_PlaySources source) {
    DBG_PRINT("Play source removed: ");
    DBG_PRINTLN((int)source);
    if (g_isPlaying) {
      g_sourceRemovedDuringTrack = true;
    }
  }
};

SoftwareSerial dfSerial(DFPLAYER_RX_PIN, DFPLAYER_TX_PIN);
DfMp3 mp3(dfSerial);
WiFiClientSecure secureClient;
UniversalTelegramBot bot(BOT_TOKEN, secureClient);

unsigned long lastBotCheck = 0;
const unsigned long BOT_CHECK_INTERVAL_MS = 1500;
unsigned long lastScheduleCheckMs = 0;

const size_t WIFI_NETWORK_COUNT = sizeof(WIFI_SSIDS) / sizeof(WIFI_SSIDS[0]);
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

void initTime() {
  DBG_PRINTLN("Configuring NTP...");
  configTime(GMT_OFFSET_SEC, DAYLIGHT_OFFSET,
             "pool.ntp.org", "time.nist.gov");

  DBG_PRINT("NTP sync in progress");
  time_t now = time(nullptr);
  int retries = 0;
  while (now < 1609459200L && retries < 90) {
    delay(500);
    DBG_PRINT(".");
    now = time(nullptr);
    retries++;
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
    DBG_PRINTLN((unsigned long)now);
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

bool getLocalTimeStruct(struct tm* timeInfo) {
  time_t now = time(nullptr);
  if (now < 1609459200L) {
    return false;
  }
  localtime_r(&now, timeInfo);
  return true;
}

void clearPlaylistState() {
  g_playlistActive = false;
  g_activeScheduleIndex = -1;
  g_playlistPos = -1;
}

void markTrackStart(uint16_t track) {
  g_pendingTrack = track;
  g_trackStartPending = true;
  g_trackStartMillis = millis();
  g_sourceRemovedDuringTrack = false;
}

bool playTrackWithGuard(uint16_t track) {
  DBG_PRINT("Attempting to play track: ");
  DBG_PRINTLN(track);
  g_currentTrack = track;
  mp3.playMp3FolderTrack(track);
  delay(MP3_PLAY_CMD_DELAY_MS);
  g_isPlaying = true;
  markTrackStart(track);
  return true;
}

void requestRetryCurrentTrack() {
  g_retryRequested = true;
}

void requestSkipToNextTrack() {
  g_skipToNextRequested = true;
}

void playNextTrackInPlaylist() {
  if (!(g_playlistActive && g_activeScheduleIndex >= 0)) {
    DBG_PRINTLN("No active playlist; stopping playback state");
    g_isPlaying = false;
    return;
  }

  PlaySchedule &ps = schedules[g_activeScheduleIndex];
  g_playlistPos++;

  if (g_playlistPos < ps.numTracks) {
    uint16_t nextTrack = ps.tracks[g_playlistPos];
    g_currentTrackRetryCount = 0;
    DBG_PRINT("Skipping to next playlist track: ");
    DBG_PRINTLN(nextTrack);
    playTrackWithGuard(nextTrack);
  } else {
    DBG_PRINTLN("Playlist finished");
    clearPlaylistState();
    g_isPlaying = false;
  }
}

void retryOrSkipCurrentTrack() {
  if (g_currentTrackRetryCount < MP3_PLAY_RETRY_LIMIT) {
    g_currentTrackRetryCount++;
    DBG_PRINT("Retrying track ");
    DBG_PRINT(g_currentTrack);
    DBG_PRINT(" attempt ");
    DBG_PRINTLN(g_currentTrackRetryCount);

    delay(MP3_RECOVERY_DELAY_MS);
    playTrackWithGuard(g_currentTrack);
  } else {
    DBG_PRINT("Retry limit reached for track ");
    DBG_PRINTLN(g_currentTrack);

    if (g_playlistActive) {
      playNextTrackInPlaylist();
    } else {
      g_isPlaying = false;
      DBG_PRINTLN("Manual track failed; no playlist to continue");
    }
  }
}

void processDeferredPlaybackRecovery() {
  if (g_retryRequested) {
    g_retryRequested = false;
    retryOrSkipCurrentTrack();
  }

  if (g_skipToNextRequested) {
    g_skipToNextRequested = false;
    playNextTrackInPlaylist();
  }
}

void checkSchedule() {
  struct tm timeInfo;
  if (!getLocalTimeStruct(&timeInfo)) {
    return;
  }

  int currentDay = timeInfo.tm_wday;
  int currentHour = timeInfo.tm_hour;
  int currentMin = timeInfo.tm_min;

  if (currentDay == lastScheduledDay &&
      currentHour == lastScheduledHour &&
      currentMin == lastScheduledMin) {
    return;
  }

  for (size_t i = 0; i < NUM_SCHEDULES; i++) {
    PlaySchedule& s = schedules[i];
    if (s.dayOfWeek == currentDay && s.hour == currentHour && s.minute == currentMin) {
      DBG_PRINT("Schedule match -> Playlist tracks: ");
      DBG_PRINTLN(s.numTracks);

      if (s.numTracks > 0) {
        g_activeScheduleIndex = (int)i;
        g_playlistPos = 0;
        g_playlistActive = true;
        g_currentTrackRetryCount = 0;
        playTrackWithGuard(s.tracks[g_playlistPos]);
      }

      lastScheduledDay = currentDay;
      lastScheduledHour = currentHour;
      lastScheduledMin = currentMin;
      break;
    }
  }
}

bool isAuthorizedChat(const String& chat_id) {
  DBG_PRINTLN(chat_id);
  return (chat_id == CHAT_ID);
}

int parseIntAfterSpace(const String& text) {
  int idx = text.indexOf(' ');
  if (idx < 0) return -1;
  String numStr = text.substring(idx + 1);
  numStr.trim();
  if (numStr.length() == 0) return -1;
  return numStr.toInt();
}

void handleTelegramCommands(int numNewMessages) {
  DBG_PRINT("New Telegram messages: ");
  DBG_PRINTLN(numNewMessages);

  for (int i = 0; i < numNewMessages; i++) {
    String chat_id = String(bot.messages[i].chat_id);
    String text = bot.messages[i].text;
    String from = bot.messages[i].from_name;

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
      welcome += "/track n - Play track n\n";
      welcome += "/vol n - Set volume (0-30)\n";
      welcome += "/status - Query player status\n";
      welcome += "/stop - Stop playing\n";
      welcome += "/pause - Pause playing\n";
      welcome += "/resume - Resume playing\n";
      bot.sendMessage(chat_id, welcome, "");
    }
    else if (text.startsWith("/track")) {
      int t = parseIntAfterSpace(text);
      if (t <= 0) {
        bot.sendMessage(chat_id, "Usage: /track n", "");
        continue;
      }

      clearPlaylistState();
      g_currentTrackRetryCount = 0;
      playTrackWithGuard((uint16_t)t);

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
      msg.reserve(160);
      msg = "MP3 status:\n";
      msg += "Playing: ";
      msg += (g_isPlaying ? "YES" : "NO");
      msg += "\nTrack: ";
      msg += g_currentTrack;
      msg += "\nRetries used: ";
      msg += g_currentTrackRetryCount;
      msg += "\nPlaylist active: ";
      msg += (g_playlistActive ? "YES" : "NO");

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
      g_isPlaying = false;
      clearPlaylistState();
      g_currentTrackRetryCount = 0;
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
      bot.sendMessage(chat_id, "Unknown command. Type /start for help.", "");
    }
  }
}

void setup() {
  Serial.begin(115200);
  DBG_PRINTLN("Booting...");

  dfSerial.begin(9600);
  mp3.begin();
  mp3.setComRetries(5);
  delay(1000);
  mp3.setVolume(g_currentVol);

  while (connectWiFi(WIFI_CONNECT_TIMEOUT_MS) == false) {
  }

  initTime();
  secureClient.setInsecure();
  DBG_PRINTLN("Setup complete");
}

void loop() {
  if (millis() - lastBotCheck > BOT_CHECK_INTERVAL_MS) {
    int numNewMessages = bot.getUpdates(bot.last_message_received + 1);
    while (numNewMessages) {
      handleTelegramCommands(numNewMessages);
      numNewMessages = bot.getUpdates(bot.last_message_received + 1);
    }
    lastBotCheck = millis();
  }

  if (millis() - lastScheduleCheckMs > 5000) {
    checkSchedule();
    lastScheduleCheckMs = millis();
  }

  mp3.loop();
  processDeferredPlaybackRecovery();
}
