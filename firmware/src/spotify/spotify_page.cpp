#ifdef CLAWD_SPOTIFY

#include "spotify_page.h"

#include <Arduino.h>
#include <JPEGDEC.h>
#include <LittleFS.h>
#include <esp_heap_caps.h>
#include <new>

#include "spotify_config.h"
#include "spotify_service.h"

LV_FONT_DECLARE(font_styrene_28);
LV_FONT_DECLARE(font_styrene_20);

namespace {
// Album art is decoded once per track into a small internal-RAM buffer
// (the C6 has no PSRAM) and scaled up by LVGL.
constexpr int kArt = 100;         // decoded art, kArt x kArt RGB565 (20 KB)
constexpr int kArtShown = 200;    // on-screen size (px), LVGL scales 2x
constexpr uint32_t kGreen = 0x1ED760;

lv_obj_t* screen = nullptr;
lv_obj_t* art = nullptr;
lv_obj_t* art_placeholder = nullptr;
lv_obj_t* title = nullptr;
lv_obj_t* artist = nullptr;
lv_obj_t* progress = nullptr;
lv_obj_t* status = nullptr;
lv_obj_t* controls = nullptr;
lv_obj_t* play_label = nullptr;

SpotifySnapshot snap;
uint32_t shown_art_version = 0;
uint32_t next_progress_ms = 0;
bool optimistic_playing = false;

uint16_t* art_pixels = nullptr;
lv_image_dsc_t art_dsc = {};
int src_w = 0;  // decoded (pre-resample) size
int src_h = 0;

File jpeg_file;

void* jpeg_open(const char* path, int32_t* size) {
  jpeg_file = LittleFS.open(path, "r");
  if (!jpeg_file) return nullptr;
  *size = (int32_t)jpeg_file.size();
  return &jpeg_file;
}
void jpeg_close(void* h) { static_cast<File*>(h)->close(); }
int32_t jpeg_read(JPEGFILE* f, uint8_t* buf, int32_t len) {
  return (int32_t) static_cast<File*>(f->fHandle)->read(buf, len);
}
int32_t jpeg_seek(JPEGFILE* f, int32_t pos) {
  return static_cast<File*>(f->fHandle)->seek(pos) ? pos : -1;
}
// Nearest-neighbour resample of each decoded block into the kArt x kArt
// buffer, so no full-size frame is ever held.
int jpeg_draw(JPEGDRAW* d) {
  for (int row = 0; row < d->iHeight; ++row) {
    const int sy = d->y + row;
    if (sy >= src_h) break;
    const int ty = sy * kArt / src_h;  // later rows overwrite earlier ones
    const uint16_t* in = d->pPixels + row * d->iWidth;
    for (int col = 0; col < d->iWidth; ++col) {
      const int sx = d->x + col;
      if (sx >= src_w) break;
      art_pixels[ty * kArt + sx * kArt / src_w] = in[col];
    }
  }
  return 1;
}

bool ensure_art_buffer() {
  if (art_pixels != nullptr) return true;
  art_pixels = (uint16_t*)heap_caps_malloc(kArt * kArt * 2,
                                           MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
  if (art_pixels == nullptr) Serial.println("spotify: no RAM for album art");
  return art_pixels != nullptr;
}

enum class Decode { kOk, kFailed, kBusy };

// The service holds the art lock through every HTTPS request, so the
// decoder's scratch RAM and a TLS session are never needed at once.
Decode decode_art() {
  if (!ensure_art_buffer()) return Decode::kFailed;
  if (!spotify_art_lock(0)) return Decode::kBusy;
  JPEGDEC* jpeg = new (std::nothrow) JPEGDEC();
  bool ok = false;
  if (jpeg != nullptr &&
      jpeg->open(SpotifyConfig::kAlbumArtPath, jpeg_open, jpeg_close, jpeg_read,
                 jpeg_seek, jpeg_draw)) {
    const int w = jpeg->getWidth();
    const int h = jpeg->getHeight();
    int scale = 1;
    int options = 0;
    while (scale < 8 && (w / (scale * 2) >= kArt && h / (scale * 2) >= kArt)) scale *= 2;
    if (scale == 2) options = JPEG_SCALE_HALF;
    if (scale == 4) options = JPEG_SCALE_QUARTER;
    if (scale == 8) options = JPEG_SCALE_EIGHTH;
    src_w = w / scale;
    src_h = h / scale;
    jpeg->setPixelType(RGB565_LITTLE_ENDIAN);
    ok = src_w > 0 && src_h > 0 && jpeg->decode(0, 0, options) == 1;
    jpeg->close();
  }
  delete jpeg;
  spotify_art_unlock();
  if (!ok) {
    Serial.println("spotify: album art decode failed");
    return Decode::kFailed;
  }
  art_dsc.header.magic = LV_IMAGE_HEADER_MAGIC;
  art_dsc.header.cf = LV_COLOR_FORMAT_RGB565;
  art_dsc.header.w = kArt;
  art_dsc.header.h = kArt;
  art_dsc.header.stride = kArt * 2;
  art_dsc.data_size = kArt * kArt * 2;
  art_dsc.data = (const uint8_t*)art_pixels;
  // Same buffer, new pixels: clear the source first so LVGL re-reads it.
  lv_image_set_src(art, nullptr);
  lv_image_set_src(art, &art_dsc);
  lv_image_set_scale(art, 256 * kArtShown / kArt);
  lv_obj_invalidate(art);
  return Decode::kOk;
}

void send(PlaybackCommand c) {
  spotify_service_command(c);
  if (c == PlaybackCommand::kTogglePlayPause) {
    optimistic_playing = !optimistic_playing;
    lv_label_set_text(play_label, optimistic_playing ? LV_SYMBOL_PAUSE : LV_SYMBOL_PLAY);
  }
}

void on_prev(lv_event_t*) { send(PlaybackCommand::kPrevious); }
void on_play(lv_event_t*) { send(PlaybackCommand::kTogglePlayPause); }
void on_next(lv_event_t*) { send(PlaybackCommand::kNext); }

lv_obj_t* make_button(lv_obj_t* parent, const char* symbol, lv_event_cb_t cb) {
  lv_obj_t* b = lv_button_create(parent);
  lv_obj_set_size(b, 110, 72);
  lv_obj_set_style_bg_color(b, lv_color_hex(0x1A1A1A), 0);
  lv_obj_set_style_bg_color(b, lv_color_hex(0x333333), LV_STATE_PRESSED);
  lv_obj_set_style_radius(b, 36, 0);
  lv_obj_set_style_shadow_width(b, 0, 0);
  lv_obj_set_style_border_width(b, 0, 0);
  lv_obj_add_event_cb(b, cb, LV_EVENT_CLICKED, nullptr);
  lv_obj_t* l = lv_label_create(b);
  lv_label_set_text(l, symbol);
  lv_obj_set_style_text_font(l, &lv_font_montserrat_32, 0);
  lv_obj_set_style_text_color(l, lv_color_white(), 0);
  lv_obj_center(l);
  return l;
}

void update_progress() {
  const TrackInfo& t = snap.track;
  uint32_t p = t.progress_ms;
  if (t.is_playing) p += millis() - t.sampled_at_ms;
  if (t.duration_ms > 0 && p > t.duration_ms) p = t.duration_ms;
  const int32_t v = t.duration_ms > 0 ? (int32_t)((uint64_t)p * 1000 / t.duration_ms) : 0;
  lv_bar_set_value(progress, v, LV_ANIM_OFF);
}

void show_track(bool show) {
  if (show) {
    lv_obj_remove_flag(title, LV_OBJ_FLAG_HIDDEN);
    lv_obj_remove_flag(artist, LV_OBJ_FLAG_HIDDEN);
    lv_obj_remove_flag(progress, LV_OBJ_FLAG_HIDDEN);
    lv_obj_remove_flag(controls, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(status, LV_OBJ_FLAG_HIDDEN);
  } else {
    lv_obj_add_flag(title, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(artist, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(progress, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(controls, LV_OBJ_FLAG_HIDDEN);
    lv_obj_remove_flag(status, LV_OBJ_FLAG_HIDDEN);
  }
}

void show_art(bool real) {
  if (real) {
    lv_obj_remove_flag(art, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(art_placeholder, LV_OBJ_FLAG_HIDDEN);
  } else {
    lv_obj_add_flag(art, LV_OBJ_FLAG_HIDDEN);
    lv_obj_remove_flag(art_placeholder, LV_OBJ_FLAG_HIDDEN);
  }
}

void apply_snapshot() {
  switch (snap.state) {
    case SpotifyState::kPlaying: {
      show_track(true);
      lv_label_set_text(title, snap.track.title.c_str());
      lv_label_set_text(artist, snap.track.artists.c_str());
      optimistic_playing = snap.track.is_playing;
      lv_label_set_text(play_label, optimistic_playing ? LV_SYMBOL_PAUSE : LV_SYMBOL_PLAY);
      update_progress();
      break;
    }
    case SpotifyState::kNothingPlaying:
      show_track(false);
      show_art(false);
      lv_label_set_text(status, "Nothing is playing\n\nStart Spotify on any device");
      break;
    case SpotifyState::kNeedsLogin: {
      show_track(false);
      show_art(false);
      String text = "Connect Spotify\n\nRun tools/spotify_oauth_bridge.py\nthen open ";
      text += snap.detail;
      lv_label_set_text(status, text.c_str());
      break;
    }
    case SpotifyState::kConnecting:
      show_track(false);
      lv_label_set_text(status, (String("Connecting\n\n") + snap.detail).c_str());
      break;
    case SpotifyState::kDisabled:
    case SpotifyState::kError:
      show_track(false);
      lv_label_set_text(status, (String("Spotify unavailable\n\n") + snap.detail).c_str());
      break;
  }
}
}  // namespace

lv_obj_t* spotify_page_create(int width, int height) {
  screen = lv_obj_create(nullptr);
  lv_obj_set_style_bg_color(screen, lv_color_black(), 0);
  lv_obj_set_style_bg_opa(screen, LV_OPA_COVER, 0);
  lv_obj_clear_flag(screen, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_set_scrollbar_mode(screen, LV_SCROLLBAR_MODE_OFF);

  const int art_top = 40;
  art_placeholder = lv_obj_create(screen);
  lv_obj_set_size(art_placeholder, kArtShown, kArtShown);
  lv_obj_align(art_placeholder, LV_ALIGN_TOP_MID, 0, art_top);
  lv_obj_set_style_bg_color(art_placeholder, lv_color_hex(0x1A1A1A), 0);
  lv_obj_set_style_border_width(art_placeholder, 0, 0);
  lv_obj_set_style_radius(art_placeholder, 16, 0);
  lv_obj_clear_flag(art_placeholder, (lv_obj_flag_t)(LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE));
  lv_obj_t* note = lv_label_create(art_placeholder);
  lv_label_set_text(note, LV_SYMBOL_AUDIO);
  lv_obj_set_style_text_font(note, &lv_font_montserrat_32, 0);
  lv_obj_set_style_text_color(note, lv_color_hex(kGreen), 0);
  lv_obj_center(note);

  art = lv_image_create(screen);
  lv_obj_set_size(art, kArtShown, kArtShown);
  lv_obj_align(art, LV_ALIGN_TOP_MID, 0, art_top);
  lv_image_set_inner_align(art, LV_IMAGE_ALIGN_CENTER);
  lv_image_set_antialias(art, true);
  lv_obj_add_flag(art, LV_OBJ_FLAG_HIDDEN);

  title = lv_label_create(screen);
  lv_obj_set_width(title, width - 100);
  lv_label_set_long_mode(title, LV_LABEL_LONG_SCROLL_CIRCULAR);
  lv_obj_set_style_text_align(title, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_set_style_text_font(title, &font_styrene_28, 0);
  lv_obj_set_style_text_color(title, lv_color_white(), 0);
  lv_obj_align(title, LV_ALIGN_TOP_MID, 0, art_top + kArtShown + 16);

  artist = lv_label_create(screen);
  lv_obj_set_width(artist, width - 120);
  lv_label_set_long_mode(artist, LV_LABEL_LONG_DOT);
  lv_obj_set_style_text_align(artist, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_set_style_text_font(artist, &font_styrene_20, 0);
  lv_obj_set_style_text_color(artist, lv_color_hex(0xB3B3B3), 0);
  lv_obj_align(artist, LV_ALIGN_TOP_MID, 0, art_top + kArtShown + 54);

  progress = lv_bar_create(screen);
  lv_obj_set_size(progress, width - 140, 6);
  lv_obj_align(progress, LV_ALIGN_TOP_MID, 0, art_top + kArtShown + 90);
  lv_bar_set_range(progress, 0, 1000);
  lv_obj_set_style_bg_color(progress, lv_color_hex(0x404040), LV_PART_MAIN);
  lv_obj_set_style_bg_color(progress, lv_color_hex(kGreen), LV_PART_INDICATOR);

  controls = lv_obj_create(screen);
  lv_obj_set_size(controls, 360, 80);
  lv_obj_align(controls, LV_ALIGN_BOTTOM_MID, 0, -24);
  lv_obj_set_style_bg_opa(controls, LV_OPA_TRANSP, 0);
  lv_obj_set_style_border_width(controls, 0, 0);
  lv_obj_set_style_pad_all(controls, 0, 0);
  lv_obj_clear_flag(controls, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_set_flex_flow(controls, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(controls, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER,
                        LV_FLEX_ALIGN_CENTER);
  make_button(controls, LV_SYMBOL_PREV, on_prev);
  play_label = make_button(controls, LV_SYMBOL_PLAY, on_play);
  make_button(controls, LV_SYMBOL_NEXT, on_next);

  status = lv_label_create(screen);
  lv_obj_set_width(status, width - 100);
  lv_label_set_long_mode(status, LV_LABEL_LONG_WRAP);
  lv_obj_set_style_text_align(status, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_set_style_text_font(status, &font_styrene_20, 0);
  lv_obj_set_style_text_color(status, lv_color_white(), 0);
  lv_obj_align(status, LV_ALIGN_TOP_MID, 0, art_top + kArtShown + 24);
  lv_label_set_text(status, "Connecting");

  show_track(false);
  (void)height;
  ensure_art_buffer();  // before Wi-Fi, while the heap is unfragmented
  spotify_service_start();
  return screen;
}

void spotify_page_tick(bool visible) {
  spotify_service_set_visible(visible);
  if (screen == nullptr) return;
  if (spotify_service_snapshot(snap)) {
    apply_snapshot();
  }
  // Decode new art only while the page is on screen (a ~100 ms stall).
  if (visible && snap.art_version != shown_art_version) {
    const Decode result = decode_art();
    if (result != Decode::kBusy) {
      shown_art_version = snap.art_version;
      show_art(result == Decode::kOk);
    }
  }
  if (visible && snap.state == SpotifyState::kPlaying &&
      (int32_t)(millis() - next_progress_ms) >= 0) {
    next_progress_ms = millis() + 500;
    update_progress();
  }
}

#endif  // CLAWD_SPOTIFY
