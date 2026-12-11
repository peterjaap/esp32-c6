#pragma once

#ifdef CLAWD_SPOTIFY

#include <stdint.h>

// Wi-Fi and the Spotify Client ID live in spotify_secrets.h, which git
// ignores. Copy spotify_secrets.example.h to start.
#include "spotify_secrets.h"

namespace SpotifyConfig {
inline constexpr char kHostname[] = "clawdmeter";
inline constexpr char kRedirectUri[] = "http://127.0.0.1:4381/callback";
inline constexpr char kSpotifyScopes[] =
    "user-read-playback-state user-read-currently-playing user-modify-playback-state";
inline constexpr char kTimezone[] = "UTC0";

inline constexpr uint32_t kPollPlayingMs = 3000;   // page visible, music playing
inline constexpr uint32_t kPollIdleMs = 15000;     // page hidden or nothing playing
inline constexpr uint32_t kWiFiRetryMs = 15000;
inline constexpr uint32_t kStartDelayMs = 15000;  // after boot
inline constexpr char kAlbumArtPath[] = "/album.jpg";
inline constexpr char kAlbumArtTempPath[] = "/album.tmp";
// The firmware's 16 MB table names its data partition "spiffs"; it is
// mounted as LittleFS for the album art cache.
inline constexpr char kArtPartitionLabel[] = "spiffs";
}  // namespace SpotifyConfig

#endif  // CLAWD_SPOTIFY
