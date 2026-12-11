#pragma once

#include "esphome/core/component.h"
#include "esphome/core/gpio.h"
#include "esphome/core/log.h"
#include "esphome/components/display/display_buffer.h"

#include "esphome/core/defines.h"

#ifdef USE_GDEY075T7_GRAYSCALE
#include <GxEPD2_4G_4G.h>
#else
#include <GxEPD2_BW.h>
#endif
#include <SPI.h>

namespace esphome {
namespace gdey075t7_gxepd2 {

#ifdef USE_GDEY075T7_GRAYSCALE
// 4 grey levels (2 bit per pixel); full refresh uses the greyscale waveform.
// WARNING: the GxEPD2_4G white LUT is not DC balanced (net 9 frames per refresh),
// residual charge builds up with frequent refreshes (grey bands after ~1000).
using GDEY075T7Panel = GxEPD2_750_GDEY075T7;
using GDEY075T7Epd = GxEPD2_4G_4G<GDEY075T7Panel, GDEY075T7Panel::HEIGHT / 2>;
#else
// GxEPD2 refreshes this panel with its fast full update (OTP waveform at a forced
// 90 °C, ~1.2 s, short flashing). clean_refresh() adds one refresh with the normal,
// temperature-compensated OTP waveform (long flashing phases) to clean the panel.
class GDEY075T7Panel : public GxEPD2_750_GDEY075T7 {
 public:
  using GxEPD2_750_GDEY075T7::GxEPD2_750_GDEY075T7;
  void clean_refresh(uint8_t value);  // whole screen: 0xFF = white, 0x00 = black
};
using GDEY075T7Epd = GxEPD2_BW<GDEY075T7Panel, GDEY075T7Panel::HEIGHT / 2>;
#endif

class GDEY075T7GxEPD2 : public display::DisplayBuffer {
 public:
  void set_cs_pin(InternalGPIOPin *pin) { this->cs_pin_ = pin; }
  void set_dc_pin(InternalGPIOPin *pin) { this->dc_pin_ = pin; }
  void set_reset_pin(InternalGPIOPin *pin) { this->reset_pin_ = pin; }
  void set_busy_pin(InternalGPIOPin *pin) { this->busy_pin_ = pin; }
  void set_clk_pin(InternalGPIOPin *pin) { this->clk_pin_ = pin; }
  void set_mosi_pin(InternalGPIOPin *pin) { this->mosi_pin_ = pin; }
  // Greyscale mode only: map 1/3-covered edge pixels to white (slimmer text).
  void set_light_edges(bool light) {
#ifdef USE_GDEY075T7_GRAYSCALE
    this->light_edges_ = light;
#endif
  }

  // Black/white mode only: on cold boot (power on / reset, not deep-sleep wake)
  // run this many black->white cycles with the thorough waveform (0 = off).
  void set_clean_cycles(uint8_t cycles) { this->clean_cycles_ = cycles; }
  // Run `cycles` black->white cycles with the thorough waveform now (e.g. once a
  // night from a lambda: id(epd).clean(5)). Ends on white; the next update()
  // draws the content. Black/white mode only (no-op with a warning otherwise).
  void clean(uint8_t cycles);

  void setup() override;
  void update() override;
  void dump_config() override;
  void on_safe_shutdown() override;
  void fill(Color color) override;

  float get_setup_priority() const override { return setup_priority::PROCESSOR; }

  display::DisplayType get_display_type() override {
#ifdef USE_GDEY075T7_GRAYSCALE
    return display::DisplayType::DISPLAY_TYPE_GRAYSCALE;
#else
    return display::DisplayType::DISPLAY_TYPE_BINARY;
#endif
  }

 protected:
  static const int WIDTH = 800;
  static const int HEIGHT = 480;

  int get_width_internal() override { return WIDTH; }
  int get_height_internal() override { return HEIGHT; }
  void draw_absolute_pixel_internal(int x, int y, Color color) override;

  InternalGPIOPin *cs_pin_{nullptr};
  InternalGPIOPin *dc_pin_{nullptr};
  InternalGPIOPin *reset_pin_{nullptr};
  InternalGPIOPin *busy_pin_{nullptr};
  InternalGPIOPin *clk_pin_{nullptr};
  InternalGPIOPin *mosi_pin_{nullptr};

#ifdef USE_GDEY075T7_GRAYSCALE
  // ESPHome colour -> grey value for GxEPD2_4G (0 = black, 255 = white).
  // COLOR_ON means ink, so more colour means darker; anti-aliased font pixels
  // arrive as gradients between background and foreground.
  uint8_t to_grey_(Color color) const {
    const uint8_t ink = std::max(std::max(color.r, color.g), std::max(color.b, color.w));
    const uint8_t level = (ink * 3 + 127) / 255;  // 0 = white .. 3 = black
    static const uint8_t NORMAL[4] = {255, 170, 85, 0};
    static const uint8_t LIGHT[4] = {255, 255, 170, 0};
    return (this->light_edges_ ? LIGHT : NORMAL)[level];
  }
  bool light_edges_{false};
#endif

  uint8_t clean_cycles_{0};
  GDEY075T7Epd *epd_{nullptr};
};

}  // namespace gdey075t7_gxepd2
}  // namespace esphome