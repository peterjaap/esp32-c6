#pragma once

// Copy to spotify_secrets.h (ignored by git) and fill in.
#define SPOTIFY_WIFI_SSID "YOUR_WIFI_SSID"
#define SPOTIFY_WIFI_PASSWORD "YOUR_WIFI_PASSWORD"

// Spotify Developer Dashboard -> your app -> Client ID. Redirect URI there:
// http://127.0.0.1:4381/callback . PKCE is used, so no client secret.
#define SPOTIFY_CLIENT_ID "YOUR_SPOTIFY_CLIENT_ID"
