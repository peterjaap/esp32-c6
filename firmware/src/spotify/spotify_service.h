#pragma once

#ifdef CLAWD_SPOTIFY

#include <Arduino.h>

#include "spotify_client.h"

// Wi-Fi, Spotify polling, playback commands and the OAuth setup page run in a
// background FreeRTOS task, so a slow HTTPS request never stalls LVGL, Clawd
// or BLE in loop(). The page reads a copy of the state; it never touches the
// network.

enum class SpotifyState : uint8_t {
  kDisabled,      // no credentials compiled in
  kConnecting,    // joining Wi-Fi / syncing the clock
  kNeedsLogin,    // Wi-Fi up, no Spotify authorization yet
  kNothingPlaying,
  kPlaying,       // a track is loaded (playing or paused)
  kError,
};

struct SpotifySnapshot {
  uint32_t version = 0;      // bumps on every change
  SpotifyState state = SpotifyState::kConnecting;
  TrackInfo track;
  String detail;             // status line: SSID, setup URL or error
  uint32_t art_version = 0;  // bumps when a new album.jpg is in place
};

void spotify_service_start();

// Copies the current state into `out` when it changed since `out.version`.
bool spotify_service_snapshot(SpotifySnapshot& out);

// Queues a playback command; the task sends it right away.
void spotify_service_command(PlaybackCommand command);

// Tells the task whether the page is on screen, to poll faster when it is.
void spotify_service_set_visible(bool visible);

// Serializes access to the album art file between the task (download) and
// the page (decode).
bool spotify_art_lock(uint32_t timeout_ms);
void spotify_art_unlock();

#endif  // CLAWD_SPOTIFY
