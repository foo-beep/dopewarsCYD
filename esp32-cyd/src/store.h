// NVS persistence for the CYD port: game prefs + high score table.
#pragma once
#include <Preferences.h>
#include "game.h"

class NvsStore : public dw::Store {
 public:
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
