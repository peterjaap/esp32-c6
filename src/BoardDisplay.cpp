#include "BoardDisplay.h"

#include <esp_heap_caps.h>
#include <new>

#include "BoardPins.h"
#include "PowerManager.h"

namespace {
using namespace BoardPins;

// Source rows that are rotated in one pass. The ESP32-C6 has no PSRAM, so a
// rotated bitmap is converted in small bands in internal RAM.
constexpr size_t kMaxBandPixels = 4096;

// CO5300 supports axis flips but not row/column exchange. This adapter keeps
// the panel in its native 480 x 480 address space and maps logical drawing
// operations into it for all four orientations.
class RotatedGfx : public Arduino_GFX {
 public:
  explicit RotatedGfx(Arduino_CO5300& panel)
      : Arduino_GFX(BoardDisplay::kWidth, BoardDisplay::kHeight), panel_(panel) {}

  bool begin(int32_t = GFX_NOT_DEFINED) override { return true; }

  void setRotation(uint8_t rotation) override {
    Arduino_GFX::setRotation(rotation & 3);
  }

  void startWrite() override { panel_.startWrite(); }
  void endWrite() override { panel_.endWrite(); }

  void writePixelPreclipped(int16_t x, int16_t y, uint16_t color) override {
    int16_t panel_x = 0;
    int16_t panel_y = 0;
    mapPoint(x, y, panel_x, panel_y);
    alignedFill(panel_x, panel_y, 1, 1, color);
  }

  void writeFastVLine(int16_t x, int16_t y, int16_t h,
                      uint16_t color) override {
    writeFillRectPreclipped(x, y, 1, h, color);
  }

  void writeFastHLine(int16_t x, int16_t y, int16_t w,
                      uint16_t color) override {
    writeFillRectPreclipped(x, y, w, 1, color);
  }

  void writeFillRectPreclipped(int16_t x, int16_t y, int16_t w, int16_t h,
                               uint16_t color) override {
    switch (_rotation) {
      case 1:
        alignedFill(BoardDisplay::kWidth - y - h, x, h, w, color);
        break;
      case 2:
        alignedFill(BoardDisplay::kWidth - x - w, BoardDisplay::kHeight - y - h,
                    w, h, color);
        break;
      case 3:
        alignedFill(y, BoardDisplay::kHeight - x - w, h, w, color);
        break;
      default:
        alignedFill(x, y, w, h, color);
        break;
    }
  }

  void draw16bitRGBBitmap(int16_t x, int16_t y, uint16_t* bitmap, int16_t w,
                          int16_t h) override {
    drawRgbBitmap(x, y, bitmap, w, h);
  }

  void draw16bitRGBBitmap(int16_t x, int16_t y, const uint16_t* bitmap,
                          int16_t w, int16_t h) override {
    drawRgbBitmap(x, y, bitmap, w, h);
  }

 private:
  template <typename PixelPointer>
  void drawRgbBitmap(int16_t x, int16_t y, PixelPointer bitmap, int16_t w,
                     int16_t h) {
    if (_rotation == 0) {
      panel_.draw16bitRGBBitmap(x, y, bitmap, w, h);
      return;
    }
    if (w <= 0 || h <= 0) {
      return;
    }

    // The CO5300 reliably streams RGB pixels through ordinary multi-row
    // windows, but not through the one-row/one-column windows that a naive
    // software rotation produces. Rotate the bitmap in bands of at least two
    // source rows and send each band through the native panel path.
    int16_t band_rows = static_cast<int16_t>(kMaxBandPixels / w);
    if (band_rows < 2) {
      band_rows = 2;
    }
    if (band_rows > h) {
      band_rows = h;
    }
    // One extra row lets the last band absorb a single leftover row.
    const size_t buffer_rows = static_cast<size_t>(band_rows) + 1;
    uint16_t* transformed = static_cast<uint16_t*>(heap_caps_malloc(
        buffer_rows * w * sizeof(uint16_t),
        MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT));

    if (transformed == nullptr) {
      // Allocation failure should degrade drawing speed, not remove the title
      // or artwork. This path uses the primitive that already renders text and
      // shapes correctly in every orientation.
      panel_.startWrite();
      for (int16_t row = 0; row < h; ++row) {
        for (int16_t column = 0; column < w; ++column) {
          int16_t panel_x = 0;
          int16_t panel_y = 0;
          mapPoint(x + column, y + row, panel_x, panel_y);
          panel_.writePixelPreclipped(
              panel_x, panel_y,
              bitmap[static_cast<int32_t>(row) * w + column]);
        }
      }
      panel_.endWrite();
      return;
    }

    int16_t row = 0;
    while (row < h) {
      int16_t rows = min<int16_t>(band_rows, h - row);
      if (h - row - rows == 1) {
        ++rows;
      }
      drawRotatedBand(x, y + row, bitmap + static_cast<int32_t>(row) * w, w,
                      rows, transformed);
      row += rows;
    }
    heap_caps_free(transformed);
  }

  template <typename PixelPointer>
  void drawRotatedBand(int16_t x, int16_t y, PixelPointer bitmap, int16_t w,
                       int16_t h, uint16_t* transformed) {
    const int16_t output_width = (_rotation & 1) ? h : w;
    const int16_t output_height = (_rotation & 1) ? w : h;
    for (int16_t row = 0; row < h; ++row) {
      for (int16_t column = 0; column < w; ++column) {
        const uint16_t color =
            bitmap[static_cast<int32_t>(row) * w + column];
        int32_t destination = 0;
        if (_rotation == 1) {
          destination = static_cast<int32_t>(column) * output_width +
                        (h - row - 1);
        } else if (_rotation == 2) {
          destination = static_cast<int32_t>(h - row - 1) * output_width +
                        (w - column - 1);
        } else {
          destination = static_cast<int32_t>(w - column - 1) * output_width +
                        row;
        }
        transformed[destination] = color;
      }
    }

    int16_t panel_x = 0;
    int16_t panel_y = 0;
    mapPoint(x, y, panel_x, panel_y);
    if (_rotation == 1) {
      panel_x -= h - 1;
    } else if (_rotation == 2) {
      panel_x -= w - 1;
      panel_y -= h - 1;
    } else {
      panel_y -= w - 1;
    }
    panel_.draw16bitRGBBitmap(panel_x, panel_y, transformed, output_width,
                              output_height);
  }

  // The CO5300 address window works in 2 x 2 pixel units (Waveshare rounds
  // every window to an even start and odd end). Unaligned or one-pixel
  // windows produce striped or missing lines, so each fill is widened to the
  // grid. This may paint one extra pixel per side in the same color.
  void alignedFill(int16_t x, int16_t y, int16_t w, int16_t h,
                   uint16_t color) {
    int16_t x0 = x & ~1;
    int16_t y0 = y & ~1;
    int16_t x1 = (x + w - 1) | 1;
    int16_t y1 = (y + h - 1) | 1;
    if (x1 >= BoardDisplay::kWidth) x1 = BoardDisplay::kWidth - 1;
    if (y1 >= BoardDisplay::kHeight) y1 = BoardDisplay::kHeight - 1;
    panel_.writeFillRectPreclipped(x0, y0, x1 - x0 + 1, y1 - y0 + 1, color);
  }

  void mapPoint(int16_t x, int16_t y, int16_t& panel_x,
                int16_t& panel_y) const {
    switch (_rotation) {
      case 1:
        panel_x = BoardDisplay::kWidth - y - 1;
        panel_y = x;
        break;
      case 2:
        panel_x = BoardDisplay::kWidth - x - 1;
        panel_y = BoardDisplay::kHeight - y - 1;
        break;
      case 3:
        panel_x = y;
        panel_y = BoardDisplay::kHeight - x - 1;
        break;
      default:
        panel_x = x;
        panel_y = y;
        break;
    }
  }

  Arduino_CO5300& panel_;
};
}  // namespace

bool BoardDisplay::begin(PowerManager& power) {
  if (panel_ != nullptr) {
    return true;
  }

  // Keep the microSD card off the shared display bus.
  pinMode(kSdCs, OUTPUT);
  digitalWrite(kSdCs, HIGH);

  power.resetDisplay();

  bus_ = new (std::nothrow) Arduino_ESP32QSPI(
      kLcdCs, kLcdSclk, kLcdSdio0, kLcdSdio1, kLcdSdio2, kLcdSdio3);
  if (bus_ == nullptr) {
    return false;
  }

  panel_ = new (std::nothrow) Arduino_CO5300(
      bus_, GFX_NOT_DEFINED, 0, kWidth, kHeight, 0, 0, 0, 0);
  if (panel_ == nullptr) {
    delete bus_;
    bus_ = nullptr;
    return false;
  }

  if (!panel_->begin()) {
    return false;
  }

  // Panel-specific settings from Waveshare's init sequence for this board
  // (manufacturer command page 0x20).
  bus_->beginWrite();
  bus_->writeC8D8(0xFE, 0x20);
  bus_->writeC8D8(0x19, 0x10);
  bus_->writeC8D8(0x1C, 0xA0);
  bus_->writeC8D8(0xFE, 0x00);
  bus_->endWrite();

  panel_->setRotation(0);
  panel_->fillScreen(RGB565_BLACK);
  panel_->setBrightness(210);
  surface_ = new (std::nothrow) RotatedGfx(*panel_);
  if (surface_ == nullptr) {
    return false;
  }
  surface_->setRotation(rotation_);
  return true;
}

Arduino_GFX& BoardDisplay::gfx() { return *surface_; }

void BoardDisplay::setRotation(uint8_t rotation) {
  rotation_ = rotation & 3;
  if (surface_ != nullptr) {
    surface_->setRotation(rotation_);
  }
}

int16_t BoardDisplay::width() const {
  return surface_ != nullptr ? surface_->width() : kWidth;
}

int16_t BoardDisplay::height() const {
  return surface_ != nullptr ? surface_->height() : kHeight;
}

void BoardDisplay::setBrightness(uint8_t value) {
  if (panel_ != nullptr) {
    panel_->setBrightness(value);
  }
}

void BoardDisplay::sleep() {
  if (panel_ != nullptr) {
    panel_->displayOff();
  }
}

void BoardDisplay::wake() {
  if (panel_ != nullptr) {
    panel_->displayOn();
  }
}
