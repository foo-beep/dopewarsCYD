// NVS persistence for the CYD port: game prefs + high score table.
#pragma once
#include <Preferences.h>
#include "game.h"

// Touch calibration: raw endpoints for the two screen axes after swap
// resolution, computed by the first-boot 4-target calibration.
struct TouchCal {
  uint32_t magic;  // 'T','C','A','1'
  int32_t h1, h2;  // raw values at screen x = 25 and x = 295
  int32_t v1, v2;  // raw values at screen y = 25 and y = 215
  uint8_t swap;    // 1 if the raw X/Y axes are swapped vs the screen
};

constexpr uint32_t TOUCH_CAL_MAGIC = 0x54434132u;  // "TCA2"

// Display configuration: panel rotation chosen at first boot
struct DispCfg {
  uint32_t magic;  // 'R','O','T','1'
  int8_t rot;      // TFT_eSPI rotation (1 or 3)
};

constexpr uint32_t DISP_CFG_MAGIC = 0x524F5431u;  // "ROT1"

class NvsStore : public dw::Store {
 public:
  bool loadDispCfg(DispCfg& c) {
    Preferences p;
    if (!p.begin("dw", true)) return false;
    bool ok = p.getBytes("disp", &c, sizeof c) == sizeof c && c.magic == DISP_CFG_MAGIC;
    p.end();
    return ok;
  }
  void saveDispCfg(const DispCfg& c) {
    Preferences p;
    if (!p.begin("dw", false)) return;
    p.putBytes("disp", &c, sizeof c);
    p.end();
  }
  bool loadTouchCal(TouchCal& c) {
    Preferences p;
    if (!p.begin("dw", true)) return false;
    bool ok = p.getBytes("tcal", &c, sizeof c) == sizeof c && c.magic == TOUCH_CAL_MAGIC;
    p.end();
    return ok;
  }
  void saveTouchCal(const TouchCal& c) {
    Preferences p;
    if (!p.begin("dw", false)) return;
    p.putBytes("tcal", &c, sizeof c);
    p.end();
  }
  bool hasPrefs() {
    Preferences p;
    if (!p.begin("dw", true)) return false;
    bool have = p.getBytesLength("prefs") > 0;
    p.end();
    return have;
  }
  bool loadPrefs(void* blob, size_t cap) override {
    Preferences p;
    if (!p.begin("dw", true)) return false;
    size_t got = p.getBytes("prefs", blob, cap);
    p.end();
    return got == cap;
  }
  void savePrefs(const void* blob, size_t len) override {
    Preferences p;
    if (!p.begin("dw", false)) return;
    p.putBytes("prefs", blob, len);
    p.end();
  }
  void loadHS(uint8_t* hs) override {
    Preferences p;
    if (!p.begin("dw", true)) return;
    if (p.getBytesLength("hs") != dw::HS_SIZE) { p.end(); return; }
    p.getBytes("hs", hs, dw::HS_SIZE);
    p.end();
  }
  void saveHS(const uint8_t* hs) override {
    Preferences p;
    if (!p.begin("dw", false)) return;
    p.putBytes("hs", hs, dw::HS_SIZE);
    p.end();
  }
};
