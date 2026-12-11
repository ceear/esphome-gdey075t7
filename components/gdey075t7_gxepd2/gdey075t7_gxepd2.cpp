#include "gdey075t7_gxepd2.h"

#include <esp_sleep.h>
#include "esphome/core/application.h"

namespace esphome {
namespace gdey075t7_gxepd2 {

static const char *const TAG = "gdey075t7_gxepd2";

#ifndef USE_GDEY075T7_GRAYSCALE
void GDEY075T7Panel::clean_refresh(uint8_t value) {
  // Public API: initialises the controller (power on, OTP LUT) and writes the new frame.
  this->writeScreenBuffer(value);
  // Previous frame = inverse, so every pixel makes a full transition.
  this->_writeCommand(0x10);
  this->_startTransfer();
  for (uint32_t i = 0; i < uint32_t(WIDTH) * uint32_t(HEIGHT) / 8; i++)
    this->_transfer(static_cast<uint8_t>(~value));
  this->_endTransfer();
  // Normal OTP waveform: no forced temperature, use the internal sensor
  // (the regular update forces 90 °C for the fast waveform and sets this again).
  this->_writeCommand(0xE0);  // CCSET
  this->_writeData(0x00);     // TSFIX off
  this->_writeCommand(0x41);  // TSE
  this->_writeData(0x00);     // internal temperature sensor
  this->_writeCommand(0x12);  // display refresh
  this->_waitWhileBusy("clean_refresh", 4000);
}
#endif

void GDEY075T7GxEPD2::setup() {
  ESP_LOGCONFIG(TAG, "Setting up GDEY075T7 GxEPD2 display");

  SPI.begin(
      this->clk_pin_->get_pin(),
      -1,
      this->mosi_pin_->get_pin(),
      this->cs_pin_->get_pin());

  this->epd_ =
      new GDEY075T7Epd(
          GDEY075T7Panel(
              this->cs_pin_->get_pin(),
              this->dc_pin_->get_pin(),
              this->reset_pin_->get_pin(),
              this->busy_pin_->get_pin()));

  // Long panel refreshes block the main loop: keep the task watchdog fed while
  // the driver waits for BUSY (a stuck panel must not reset-loop the ESP).
  this->epd_->epd2.setBusyCallback([](const void *) {
    App.feed_wdt();
    delay(1);
  });

  this->epd_->init(0, true, 2, false);

  // Waking from deep sleep: the panel still shows the last image. Skip the
  // blank frame so the old image stays visible until the next update() replaces
  // it in a single full refresh (avoids a visible white phase and one refresh).
  if (esp_sleep_get_wakeup_cause() != ESP_SLEEP_WAKEUP_UNDEFINED) {
    ESP_LOGD(TAG, "Woke from deep sleep - keeping previous image");
    return;
  }

#ifndef USE_GDEY075T7_GRAYSCALE
  // Cold boot with cleaning: alternate black/white with the thorough waveform.
  // Ends on white, so the blank frame below is not needed.
  if (this->clean_cycles_ > 0) {
    this->clean(this->clean_cycles_);
    return;
  }
#endif

  // Cold boot: initial blank frame so the panel starts in a known state.
  this->epd_->firstPage();
  do {
    this->epd_->fillScreen(GxEPD_WHITE);
  } while (this->epd_->nextPage());
}

void GDEY075T7GxEPD2::clean(uint8_t cycles) {
  if (this->epd_ == nullptr || cycles == 0) return;
#ifdef USE_GDEY075T7_GRAYSCALE
  ESP_LOGW(TAG, "Panel cleaning is only available in black/white mode");
#else
  const uint32_t start = millis();
  for (uint8_t i = 0; i < cycles; i++) {
    this->epd_->epd2.clean_refresh(0x00);
    this->epd_->epd2.clean_refresh(0xFF);
  }
  // Never leave the panel under drive voltage between refreshes (the regular
  // update powers off by itself; the next one may come minutes later).
  this->epd_->powerOff();
  ESP_LOGI(TAG, "Panel cleaning: %u cycles in %u ms", cycles, (unsigned) (millis() - start));
#endif
}

void GDEY075T7GxEPD2::dump_config() {
  ESP_LOGCONFIG(TAG, "GDEY075T7 GxEPD2 Display");
#ifdef USE_GDEY075T7_GRAYSCALE
  ESP_LOGCONFIG(TAG, "  Mode: 4-level greyscale (GxEPD2_4G), edges: %s", this->light_edges_ ? "light" : "normal");
#else
  ESP_LOGCONFIG(TAG, "  Mode: black/white");
  if (this->clean_cycles_ > 0)
    ESP_LOGCONFIG(TAG, "  Cleaning on cold boot: %u cycles", this->clean_cycles_);
#endif
  LOG_UPDATE_INTERVAL(this);
  if (this->cs_pin_ != nullptr) {
    ESP_LOGCONFIG(TAG, "  CS pin: GPIO%d", this->cs_pin_->get_pin());
  }
  if (this->dc_pin_ != nullptr) {
    ESP_LOGCONFIG(TAG, "  DC pin: GPIO%d", this->dc_pin_->get_pin());
  }
  if (this->reset_pin_ != nullptr) {
    ESP_LOGCONFIG(TAG, "  RESET pin: GPIO%d", this->reset_pin_->get_pin());
  }
  if (this->busy_pin_ != nullptr) {
    ESP_LOGCONFIG(TAG, "  BUSY pin: GPIO%d", this->busy_pin_->get_pin());
  }
  if (this->clk_pin_ != nullptr) {
    ESP_LOGCONFIG(TAG, "  CLK pin: GPIO%d", this->clk_pin_->get_pin());
  }
  if (this->mosi_pin_ != nullptr) {
    ESP_LOGCONFIG(TAG, "  MOSI pin: GPIO%d", this->mosi_pin_->get_pin());
  }
}

void GDEY075T7GxEPD2::on_safe_shutdown() {
  if (this->epd_ != nullptr) {
    this->epd_->hibernate();
  }
}

void GDEY075T7GxEPD2::fill(Color color) {
  if (this->get_clipping().is_set()) {
    Display::fill(color);
    return;
  }
  if (this->epd_ == nullptr) return;
#ifdef USE_GDEY075T7_GRAYSCALE
  static const uint16_t LEVELS[4] = {GxEPD_BLACK, GxEPD_DARKGREY, GxEPD_LIGHTGREY, GxEPD_WHITE};
  this->epd_->fillScreen(LEVELS[to_grey_(color) >> 6]);
#else
  this->epd_->fillScreen(color.is_on() ? GxEPD_BLACK : GxEPD_WHITE);
#endif
}

void GDEY075T7GxEPD2::update() {
  if (this->epd_ == nullptr) return;
  const uint32_t start = millis();
  this->epd_->setFullWindow();
  this->epd_->firstPage();
  do {
    this->do_update_();
  } while (this->epd_->nextPage());
  ESP_LOGD(TAG, "update: %u ms", (unsigned) (millis() - start));
}

void GDEY075T7GxEPD2::draw_absolute_pixel_internal(int x, int y, Color color) {
  if (x < 0 || y < 0 || x >= WIDTH || y >= HEIGHT) return;
  if (this->epd_ == nullptr) return;
#ifdef USE_GDEY075T7_GRAYSCALE
  this->epd_->drawGreyPixel(x, y, to_grey_(color));
#else
  this->epd_->drawPixel(x, y, color.is_on() ? GxEPD_BLACK : GxEPD_WHITE);
#endif
}

}  // namespace gdey075t7_gxepd2
}  // namespace esphome