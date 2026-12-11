#ifdef CLAWD_SPOTIFY

#include "spotify_service.h"

#include <LittleFS.h>
#include <WiFi.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <freertos/semphr.h>
#include <freertos/task.h>
#include <esp_heap_caps.h>
#include <time.h>

#include "spotify_config.h"
#include "spotify_portal.h"
#include "pages.h"

namespace {
SpotifyClient client;
SpotifyPortal* portal = nullptr;

SemaphoreHandle_t state_mutex = nullptr;
SemaphoreHandle_t art_mutex = nullptr;
QueueHandle_t command_queue = nullptr;
SpotifySnapshot shared;  // guarded by state_mutex
volatile bool page_visible = false;
bool fs_ready = false;
String current_art_url;

void publish(SpotifyState state, const TrackInfo* track, const String& detail,
             bool new_art = false) {
  static const char* const kNames[] = {"disabled", "connecting", "needs login",
                                       "nothing playing", "playing", "error"};
  if (state != shared.state || detail != shared.detail) {
    Serial.printf("spotify: state %s %s\n", kNames[(int)state], detail.c_str());
  }
  xSemaphoreTake(state_mutex, portMAX_DELAY);
  shared.state = state;
  if (track != nullptr) shared.track = *track;
  shared.detail = detail;
  if (new_art) shared.art_version++;
  shared.version++;
  xSemaphoreGive(state_mutex);
}

String deviceUrl() {
  return String("http://") + WiFi.localIP().toString();
}

bool connectWiFi() {
  if (WiFi.status() == WL_CONNECTED) return true;
  publish(SpotifyState::kConnecting, nullptr, String("Wi-Fi: ") + SPOTIFY_WIFI_SSID);
  WiFi.mode(WIFI_STA);
  WiFi.setHostname(SpotifyConfig::kHostname);
  WiFi.begin(SPOTIFY_WIFI_SSID, SPOTIFY_WIFI_PASSWORD);
  const uint32_t deadline = millis() + 25000;
  while (WiFi.status() != WL_CONNECTED && (int32_t)(millis() - deadline) < 0) {
    vTaskDelay(pdMS_TO_TICKS(200));
  }
  if (WiFi.status() != WL_CONNECTED) {
    Serial.printf("spotify: Wi-Fi failed, status %d\n", (int)WiFi.status());
    WiFi.disconnect();
    publish(SpotifyState::kError, nullptr, "Wi-Fi connection failed");
    return false;
  }
  Serial.printf("spotify: Wi-Fi up, %s, RSSI %d dBm\n",
                WiFi.localIP().toString().c_str(), (int)WiFi.RSSI());
  return true;
}

bool syncClock() {
  if (time(nullptr) > 1700000000) return true;
  g_spotify_stage = "ntp";
  publish(SpotifyState::kConnecting, nullptr, "Syncing clock");
  configTzTime(SpotifyConfig::kTimezone, "time.cloudflare.com", "pool.ntp.org");
  const uint32_t deadline = millis() + 20000;
  while (time(nullptr) < 1700000000 && (int32_t)(millis() - deadline) < 0) {
    vTaskDelay(pdMS_TO_TICKS(200));
  }
  return time(nullptr) > 1700000000;
}

// Fetches the current track and its artwork; returns the next poll delay.
uint32_t poll() {
  if (!client.hasRefreshToken() && !client.isAuthorized()) {
    publish(SpotifyState::kNeedsLogin, nullptr, deviceUrl());
    return SpotifyConfig::kPollIdleMs;
  }
  TrackInfo track;
  String error;
  if (!client.fetchCurrentlyPlaying(track, error)) {
    if (!client.isAuthorized()) {
      publish(SpotifyState::kNeedsLogin, nullptr, deviceUrl());
    } else {
      publish(SpotifyState::kError, nullptr, error);
    }
    return SpotifyConfig::kPollIdleMs;
  }
  if (!track.available) {
    current_art_url = String();
    publish(SpotifyState::kNothingPlaying, &track, String());
    return page_visible ? SpotifyConfig::kPollPlayingMs : SpotifyConfig::kPollIdleMs;
  }

  publish(SpotifyState::kPlaying, &track, String());
  g_spotify_stage = "artwork";
  if (fs_ready && !track.artwork_url.isEmpty() && track.artwork_url != current_art_url) {
    // The caller holds the art lock, so the page never decodes a
    // half-written file.
    String art_error;
    const bool ok = client.downloadArtwork(track.artwork_url, LittleFS,
                                           SpotifyConfig::kAlbumArtPath,
                                           SpotifyConfig::kAlbumArtTempPath, art_error);
    current_art_url = track.artwork_url;
    if (ok) {
      publish(SpotifyState::kPlaying, &track, String(), true);
    } else {
      Serial.printf("spotify: artwork failed: %s\n", art_error.c_str());
    }
  }
  return page_visible && track.is_playing ? SpotifyConfig::kPollPlayingMs
                                          : SpotifyConfig::kPollIdleMs;
}

void task(void*) {
  fs_ready = LittleFS.begin(true, "/littlefs", 4, SpotifyConfig::kArtPartitionLabel);
  if (!fs_ready) Serial.println("spotify: art cache unavailable");
  if (!client.begin(SPOTIFY_CLIENT_ID)) {
    publish(SpotifyState::kDisabled, nullptr, "Set SPOTIFY_CLIENT_ID");
    vTaskDelete(nullptr);
    return;
  }

  // Let BLE connect and the first screens render before Wi-Fi and TLS take
  // their share of the C6's RAM.
  vTaskDelay(pdMS_TO_TICKS(SpotifyConfig::kStartDelayMs));

  bool services_started = false;
  uint32_t next_poll_ms = 0;
  for (;;) {
    g_spotify_stage = "wifi";
    if (WiFi.status() != WL_CONNECTED) {
      if (!connectWiFi() || !syncClock()) {
        vTaskDelay(pdMS_TO_TICKS(SpotifyConfig::kWiFiRetryMs));
        continue;
      }
      next_poll_ms = millis();
    }
    // The setup page (and its web server's RAM) only exists while Spotify
    // still needs a login.
    g_spotify_stage = "portal";
    const bool needs_login = !client.hasRefreshToken() && !client.isAuthorized();
    if (needs_login && !services_started) {
      portal = new SpotifyPortal(client);
      portal->begin();
      services_started = true;
    }
    if (portal != nullptr) {
      portal->handleClient();
      if (portal->takeAuthorizationCompleted()) next_poll_ms = millis();
    }

    PlaybackCommand command;
    if (xQueueReceive(command_queue, &command, 0) == pdTRUE) {
      String error;
      bool playing = false;
      xSemaphoreTake(state_mutex, portMAX_DELAY);
      playing = shared.track.is_playing;
      xSemaphoreGive(state_mutex);
      spotify_art_lock(60000);
      g_spotify_stage = "command";
      const bool sent = client.sendPlaybackCommand(command, playing, error);
      spotify_art_unlock();
      if (!sent) {
        Serial.printf("spotify: command failed: %s\n", error.c_str());
      }
      vTaskDelay(pdMS_TO_TICKS(150));
      next_poll_ms = millis();
    }

    if ((int32_t)(millis() - next_poll_ms) >= 0) {
      spotify_art_lock(60000);  // see spotify_page decode_art()
      g_spotify_stage = "poll";
      next_poll_ms = millis() + poll();
      g_spotify_stage = "after poll";
      spotify_art_unlock();
      static uint32_t next_heap_log_ms = 0;
      if ((int32_t)(millis() - next_heap_log_ms) >= 0) {
        next_heap_log_ms = millis() + 60000;
        Serial.printf("spotify: heap free %u, largest %u, min %u, stack left %u\n",
                      (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
                      (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL),
                      (unsigned)heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL),
                      (unsigned)uxTaskGetStackHighWaterMark(nullptr));
      }
    }
    // Short waits keep the setup page responsive; commands wake the task.
    g_spotify_stage = "idle wait";
    if (xQueuePeek(command_queue, &command, pdMS_TO_TICKS(50)) == pdTRUE) continue;
  }
}
}  // namespace

void spotify_service_start() {
  if (state_mutex != nullptr) return;
  state_mutex = xSemaphoreCreateMutex();
  art_mutex = xSemaphoreCreateMutex();
  command_queue = xQueueCreate(4, sizeof(PlaybackCommand));
  // TLS needs a deep stack. Priority 0 (below loop()'s 1): the network only
  // runs while loop() sleeps in its delay(5), so a long TLS exchange never
  // starves the UI, Clawd or BLE on the single C6 core.
  xTaskCreate(task, "spotify", 12288, nullptr, 0, nullptr);
}

bool spotify_service_snapshot(SpotifySnapshot& out) {
  if (state_mutex == nullptr) return false;
  bool changed = false;
  xSemaphoreTake(state_mutex, portMAX_DELAY);
  if (shared.version != out.version) {
    out = shared;
    changed = true;
  }
  xSemaphoreGive(state_mutex);
  return changed;
}

void spotify_service_command(PlaybackCommand command) {
  if (command_queue != nullptr) xQueueSend(command_queue, &command, 0);
}

void spotify_service_set_visible(bool visible) { page_visible = visible; }

bool spotify_art_lock(uint32_t timeout_ms) {
  return art_mutex != nullptr &&
         xSemaphoreTake(art_mutex, pdMS_TO_TICKS(timeout_ms)) == pdTRUE;
}

void spotify_art_unlock() { xSemaphoreGive(art_mutex); }

#endif  // CLAWD_SPOTIFY
