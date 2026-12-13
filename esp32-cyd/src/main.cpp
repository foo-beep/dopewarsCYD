// DopeWars 2.4.6 for the ESP32 "Cheap Yellow Display" (ESP32-2432S028).
// Native C++ port of the web/Palm OS remake in the repository root.
//
// UI: the web "Screen" view only - the plain 160x160 Palm game screen, scaled
// 1.5x to 240x240 (black borders left/right), rendered with the same drawing
// rules as palmos.js (black title bars, dithered trigger frames, dotted field
// underlines, 2px dialog frames). No Palm device chrome, no Modern restyling.
//
// Input: an on-screen keyboard area slides over the bottom of the screen for
// field edits; it alternates between letters (abc) and numerals (123) to match
// the field being edited, with a manual toggle. Buttons: Ok / Max / "000" /
// Cancel per the original forms, plus Entire Debt (repay) and Max Amount
// (borrow).
#include <Arduino.h>
#include <SPI.h>
#include <TFT_eSPI.h>
#include <XPT2046_Touchscreen.h>
#include "game.h"
#include "alerts.h"
#include "store.h"

// CYD ESP32-2432S028 touch wiring (separate VSPI bus, not the display bus)
#define TOUCH_CLK_PIN 25
#define TOUCH_MISO_PIN 39
#define TOUCH_MOSI_PIN 32
#define TOUCH_CS_PIN 33
#define TOUCH_IRQ_PIN 36

static TFT_eSPI tft;
static XPT2046_Touchscreen touch(TOUCH_CS_PIN, TOUCH_IRQ_PIN);
static NvsStore nvs;
static dw::Game* game;
static TouchCal tcal;
static bool tcalValid = false;
static uint8_t dispRot = 1;

// ---------------------------------------------------------------- palette

static const uint16_t C_PAPER = TFT_WHITE;
static const uint16_t C_INK = TFT_BLACK;
static const uint16_t C_KB_BG = 0x1082;      // keyboard panel: dark grey-green
static const uint16_t C_KB_KEY = 0x2124;     // keyboard keys
static const uint16_t C_KB_OK = TFT_DARKGREEN;
static const uint16_t C_KB_TOGGLE = 0x7220;  // amber-ish toggle

// ---------------------------------------------------------------- layout

// Palm 160x160 screen scaled 1.5x, centred: 40px black borders left/right.
static const int GAME_X = 40, GAME_Y = 0, GAME_W = 240, GAME_H = 240;
static inline int PX(int x) { return GAME_X + x * 3 / 2; }
static inline int PY(int y) { return y * 3 / 2; }
static inline int PW(int w) { return w * 3 / 2; }

// on-screen keyboard area (over the bottom of the screen while editing)
static const int KB_Y = 150, KB_H = 90;

// ---------------------------------------------------------------- buttons

struct Btn {
  int16_t x, y, w, h;
  const char* label;
  int id;
  bool enabled;
};

static Btn btns[40];
static int nBtns;

enum {
  ID_NONE = 0, ID_SELL, ID_JET, ID_BUY, ID_MENU, ID_OK, ID_CANCEL, ID_START,
  ID_NEWGAME, ID_SCORES, ID_VERIFY, ID_ABOUT, ID_CALIB, ID_DISP, ID_BACK,
  ID_LOC_BASE = 200,   // + location index
  ID_ROW_BASE = 300,   // + drug index (sell zone)
  ID_PRICE_BASE = 400, // + drug index (buy zone)
};

static void resetBtns() { nBtns = 0; }

static void addBtn(int16_t x, int16_t y, int16_t w, int16_t h, const char* label, int id,
                   bool enabled = true) {
  if (nBtns >= 40) return;
  btns[nBtns++] = {x, y, w, h, label, id, enabled};
}

static void drawBtn(const Btn& b, uint16_t color) {
  tft.fillRect(b.x, b.y, b.w, b.h, color);
  tft.drawRect(b.x, b.y, b.w, b.h, TFT_WHITE);
  if (b.label && b.label[0]) {
    tft.setTextColor(TFT_WHITE);
    tft.setTextDatum(MC_DATUM);
    tft.setTextFont(2);
    tft.drawString(b.label, b.x + b.w / 2, b.y + b.h / 2 + 1);
    tft.setTextDatum(TL_DATUM);
  }
}

// Palm std font ~6px/char at 1x
static int textW(const char* s, bool large = false) {
  return tft.textWidth(s, large ? 4 : 2);
}

// plain text on white, Palm coords
static void pText(const char* s, int x, int y, bool bold = false) {
  int tw = textW(s);
  tft.fillRect(PX(x), PY(y), tw, PW(11), C_PAPER);
  tft.setTextColor(C_INK);
  tft.setTextFont(2);
  tft.drawString(s, PX(x), PY(y) - 1);
  if (bold) tft.drawString(s, PX(x) + 1, PY(y) - 1);
}

// inverted text on black (title bars)
static void pTextInv(const char* s, int x, int y) {
  tft.setTextColor(C_PAPER);
  tft.setTextFont(2);
  tft.drawString(s, PX(x), PY(y) - 1);
  tft.drawString(s, PX(x) + 1, PY(y) - 1);
}

static void pInk(int x, int y, int w, int h) { tft.fillRect(PX(x), PY(y), PW(w), PW(h), C_INK); }
static void pPaper(int x, int y, int w, int h) { tft.fillRect(PX(x), PY(y), PW(w), PW(h), C_PAPER); }

// ---------------------------------------------------------------- palm widgets

// 1px round frame drawn just outside (x,y,w,h), like Palm buttons
static void roundFrame(int x, int y, int w, int h) {
  int fx = x - 1, fy = y - 1, fw = w + 2, fh = h + 2;
  pInk(fx + 2, fy, fw - 4, 1);
  pInk(fx + 2, fy + fh - 1, fw - 4, 1);
  pInk(fx, fy + 2, 1, fh - 4);
  pInk(fx + fw - 1, fy + 2, 1, fh - 4);
  pInk(fx + 1, fy + 1, 1, 1);
  pInk(fx + fw - 2, fy + 1, 1, 1);
  pInk(fx + 1, fy + fh - 2, 1, 1);
  pInk(fx + fw - 2, fy + fh - 2, 1, 1);
}

// dithered 1px frame outside bounds, like Palm selector triggers
static void grayRect(int x, int y, int w, int h) {
  for (int i = x - 1; i <= x + w; i++) {
    if ((i + y - 1) % 2 == 0) pInk(i, y - 1, 1, 1);
    if ((i + y + h) % 2 == 0) pInk(i, y + h, 1, 1);
  }
  for (int j = y - 1; j <= y + h; j++) {
    if ((x - 1 + j) % 2 == 0) pInk(x - 1, j, 1, 1);
    if ((x + w + j) % 2 == 0) pInk(x + w, j, 1, 1);
  }
}

// 2px dialog frame outside the window bounds
static void dialogFrame(int x, int y, int w, int h) {
  pInk(x - 1, y - 2, w + 2, 2);
  pInk(x - 1, y + h, w + 2, 2);
  pInk(x - 2, y - 1, 2, h + 2);
  pInk(x + w, y - 1, 2, h + 2);
}

// modal: full-width black bar, centred white bold title. non-modal: black bar
// behind the title only + 2px line under the title row.
static void pTitle(int formX, int formY, int formW, const char* title, bool modal) {
  if (!title || !title[0]) return;
  int tw = textW(title) * 2 / 3;  // back to palm px
  if (modal) {
    pInk(formX, formY, formW, 11);
    pTextInv(title, formX + (formW - tw) / 2, formY);
  } else {
    pInk(formX, formY, tw + 4, 11);
    pTextInv(title, formX + 2, formY);
    pInk(formX, formY + 11, formW, 2);
  }
}

static void pButton(int x, int y, int w, int h, const char* label, int id, bool enabled = true) {
  if (!enabled) return;
  pPaper(x - 1, y - 1, w + 2, h + 2);
  roundFrame(x, y, w, h);
  int tw = textW(label);
  tft.setTextColor(C_INK);
  tft.setTextFont(2);
  tft.drawString(label, PX(x) + (PW(w) - tw) / 2, PY(y) + (PW(h) - 16) / 2 - 1);
  addBtn(PX(x - 1), PY(y - 1), PW(w + 2), PW(h + 2), label, id);
}

static void pTrigger(int x, int y, int w, int h, const char* label, int id, bool enabled = true) {
  pPaper(x, y, w, h);
  grayRect(x, y, w, h);
  if (label && label[0]) {
    int tw = textW(label);
    tft.setTextColor(C_INK);
    tft.setTextFont(2);
    tft.drawString(label, PX(x) + (PW(w) - tw) / 2, PY(y) + (PW(h) - 16) / 2 - 1);
  }
  if (enabled) addBtn(PX(x - 1), PY(y - 1), PW(w + 2), PW(h + 2), nullptr, id);
}

static void pField(int x, int y, int w, int h, const char* text, bool focused) {
  for (int l = 0; l < 1; l++) {
    int uy = y + 10;
    pPaper(x, y, w, 11);
    for (int i = x; i < x + w; i += 2) pInk(i, uy, 1, 1);
  }
  tft.setTextColor(C_INK);
  tft.setTextFont(2);
  tft.drawString(text, PX(x), PY(y) - 1);
  if (focused) {
    int cx = x + (int)(textW(text) * 2 / 3);
    if (cx > x + w - 1) cx = x + w - 1;
    pInk(cx, y, 1, 10);
  }
}

// ---------------------------------------------------------------- touch

static void waitRelease() {
  while (touch.touched()) delay(10);
}

static void calMap(int h, int v, int& sx, int& sy) {
  sx = constrain((int)map(h, (long)tcal.h1, (long)tcal.h2, 0, 320), 0, 319);
  sy = constrain((int)map(v, (long)tcal.v1, (long)tcal.v2, 0, 240), 0, 239);
}

static bool getTouchPt(uint16_t& sx, uint16_t& sy) {
  if (!touch.tirqTouched() || !touch.touched()) return false;
  TS_Point p = touch.getPoint();
  if (tcalValid) {
    int tx, ty;
    calMap(tcal.swap ? p.y : p.x, tcal.swap ? p.x : p.y, tx, ty);
    sx = tx;
    sy = ty;
  } else {
    sx = constrain((int)map(p.x, 200, 3700, 1, 320), 1, 320);
    sy = constrain((int)map(p.y, 240, 3800, 1, 240), 1, 240);
  }
  return true;
}

static void drawCross(int cx, int cy) {
  tft.fillRect(cx - 8, cy, 17, 1, TFT_WHITE);
  tft.fillRect(cx, cy - 8, 1, 17, TFT_WHITE);
  tft.drawPixel(cx, cy, TFT_RED);
}

static void sortInt(int32_t* a, int n) {
  for (int i = 1; i < n; i++) {
    int32_t v = a[i];
    int j = i - 1;
    while (j >= 0 && a[j] > v) {
      a[j + 1] = a[j];
      j--;
    }
    a[j + 1] = v;
  }
}

// 5-target calibration (4 corners + centre) with median sampling and a
// self-check: the measured points are mapped back and the worst axis error is
// shown; poor passes are retried (up to 3), the best pass is saved, and the
// full summary stays on screen until tapped so it can be photographed
static void runTouchCalibration() {
  static const int TXP[5] = {25, 295, 25, 295, 160};
  static const int TYP[5] = {25, 25, 215, 215, 120};
  TouchCal best;
  int32_t bestRx[5] = {0}, bestRy[5] = {0};
  int bestErr = 0x7fffffff;
  tft.fillScreen(TFT_BLACK);
  tft.setTextColor(TFT_WHITE, TFT_BLACK);
  tft.setTextFont(2);
  tft.setTextDatum(MC_DATUM);
  for (int pass = 0; pass < 3; pass++) {
    int32_t rx[5] = {0}, ry[5] = {0};
    for (int i = 0; i < 5; i++) {
      tft.fillRect(0, 70, 320, 40, TFT_BLACK);
      char msg[28];
      if (i == 4) strcpy(msg, "Touch the centre cross");
      else snprintf(msg, sizeof msg, "Touch the cross %d/4", i + 1);
      tft.drawString(msg, 160, 85);
      drawCross(TXP[i], TYP[i]);
      uint16_t sx, sy;
      while (!getTouchPt(sx, sy)) delay(10);
      delay(40);
      int32_t xs[64], ys[64];
      int n = 0;
      while (touch.touched() && n < 64) {
        TS_Point p = touch.getPoint();
        xs[n] = p.x;
        ys[n] = p.y;
        n++;
        delay(4);
      }
      if (n == 0) {
        TS_Point p = touch.getPoint();
        xs[0] = p.x;
        ys[0] = p.y;
        n = 1;
      }
      sortInt(xs, n);
      sortInt(ys, n);
      rx[i] = xs[n / 2];
      ry[i] = ys[n / 2];
      waitRelease();
      delay(200);
      tft.fillRect(TXP[i] - 8, TYP[i] - 8, 17, 17, TFT_BLACK);
      char stat[40];
      snprintf(stat, sizeof stat, "raw %d: %d,%d", i + 1, (int)rx[i], (int)ry[i]);
      tft.fillRect(0, 185, 320, 24, TFT_BLACK);
      tft.drawString(stat, 160, 197);
    }
    TouchCal c;
    c.magic = TOUCH_CAL_MAGIC;
    c.swap = (abs((int)(ry[1] - ry[0])) > abs((int)(rx[1] - rx[0]))) ? 1 : 0;
    if (c.swap) {
      c.h1 = ry[0];
      c.h2 = ry[1];
      c.v1 = rx[0];
      c.v2 = rx[2];
    } else {
      c.h1 = rx[0];
      c.h2 = rx[1];
      c.v1 = ry[0];
      c.v2 = ry[2];
    }
    if (c.h1 == c.h2) { c.h1 = 200; c.h2 = 3700; }
    if (c.v1 == c.v2) { c.v1 = 240; c.v2 = 3800; }
    int err;
    if (abs((int)(c.h2 - c.h1)) < 800 || abs((int)(c.v2 - c.v1)) < 800) {
      err = 999;
    } else {
      int h = c.swap ? ry[4] : rx[4];
      int v = c.swap ? rx[4] : ry[4];
      int sx = (int)map(h, (long)c.h1, (long)c.h2, 0, 320);
      int sy = (int)map(v, (long)c.v1, (long)c.v2, 0, 240);
      err = max(abs(sx - 160), abs(sy - 120));
    }
    if (err < bestErr) {
      best = c;
      bestErr = err;
      memcpy(bestRx, rx, sizeof rx);
      memcpy(bestRy, ry, sizeof ry);
    }
    if (err <= 40) break;
    if (pass < 2) {
      char msg[36];
      snprintf(msg, sizeof msg, "Poor aim (%dpx), touch to retry", err);
      tft.fillRect(0, 70, 320, 40, TFT_BLACK);
      tft.drawString(msg, 160, 90);
      uint16_t sx, sy;
      while (!getTouchPt(sx, sy)) delay(10);
      waitRelease();
      delay(200);
    }
  }
  nvs.saveTouchCal(best);
  tcal = best;
  tcalValid = true;
  char l1[48], l2[56], l3[40], l4[40];
  snprintf(l1, sizeof l1, "err %dpx swap %d", bestErr, best.swap);
  snprintf(l2, sizeof l2, "h %d..%d  v %d..%d", (int)best.h1, (int)best.h2,
           (int)best.v1, (int)best.v2);
  snprintf(l3, sizeof l3, "raw %d,%d %d,%d %d,%d", (int)bestRx[0],
           (int)bestRy[0], (int)bestRx[1], (int)bestRy[1], (int)bestRx[2],
           (int)bestRy[2]);
  snprintf(l4, sizeof l4, "raw %d,%d %d,%d", (int)bestRx[3], (int)bestRy[3],
           (int)bestRx[4], (int)bestRy[4]);
  tft.fillScreen(TFT_BLACK);
  tft.drawString("Calibrated - touch to continue", 160, 45);
  tft.drawString(l1, 160, 85);
  tft.drawString(l2, 160, 105);
  tft.drawString(l3, 160, 125);
  tft.drawString(l4, 160, 145);
  uint16_t sx, sy;
  while (!getTouchPt(sx, sy)) delay(10);
  waitRelease();
  delay(200);
  tft.setTextDatum(TL_DATUM);
}

static void saveDispRot() {
  DispCfg c;
  c.magic = DISP_CFG_MAGIC;
  c.rot = dispRot;
  nvs.saveDispCfg(c);
}

// first-boot display orientation: tap anywhere to flip the view 180 degrees,
// hold the BOOT button (GPIO0) to accept; touch polarity is irrelevant here,
// so this works before touch calibration
static void chooseRotation() {
  pinMode(0, INPUT_PULLUP);
  uint8_t r = dispRot;
  for (;;) {
    tft.setRotation(r);
    tft.fillScreen(C_PAPER);
    tft.setTextColor(C_INK);
    tft.setTextFont(4);
    tft.setTextDatum(MC_DATUM);
    tft.drawString("Dope Wars", 160, 60);
    tft.setTextFont(2);
    tft.drawString("Tap the screen to flip the view.", 160, 120);
    tft.drawString("When upright, hold BOOT to save.", 160, 140);
    tft.setTextDatum(TL_DATUM);
    for (;;) {
      if (digitalRead(0) == LOW) {
        dispRot = r;
        delay(300);
        while (digitalRead(0) == LOW) delay(10);
        return;
      }
      uint16_t x, y;
      if (getTouchPt(x, y)) {
        waitRelease();
        r = (r == 1) ? 3 : 1;
        delay(300);
        break;
      }
      delay(10);
    }
  }
}

static int hitBtn(uint16_t x, uint16_t y) {
  for (int i = 0; i < nBtns; i++) {
    const Btn& b = btns[i];
    if (x >= b.x && x < b.x + b.w && y >= b.y && y < b.y + b.h) return b.enabled ? b.id : -1;
  }
  return ID_NONE;
}

// blocks for one button press; returns pressed id (ID_NONE if outside buttons)
static int getButton() {
  uint16_t x, y;
  while (!getTouchPt(x, y)) delay(10);
  waitRelease();
  return hitBtn(x, y);
}

// ---------------------------------------------------------------- text utils

static void wrap(const char* s, int maxChars, char lines[][64], int maxLines, int& nLines) {
  nLines = 0;
  const char* p = s;
  while (*p && nLines < maxLines) {
    if (*p == '\n') {
      lines[nLines++][0] = 0;
      p++;
      continue;
    }
    int len = 0;
    const char* start = p;
    const char* cut = nullptr;
    while (*p && *p != '\n' && len < maxChars) {
      if (*p == ' ') cut = p;
      len++;
      p++;
    }
    if (*p && *p != '\n' && cut && cut > start) {
      len = cut - start;
      p = cut + 1;
    }
    while (*p && *p != '\n' && *p == ' ') p++;
    memcpy(lines[nLines], start, len);
    lines[nLines][len] = 0;
    nLines++;
    if (*p == '\n') p++;
  }
}

// "^1"/"^2"/"^3" parameter substitution, as FrmCustomAlert does
static void applyParams(const char* msg, const char* p1, const char* p2, const char* p3, char* out,
                        size_t cap) {
  size_t o = 0;
  for (size_t i = 0; msg[i] && o + 1 < cap; i++) {
    if (msg[i] == '^' && msg[i + 1] >= '1' && msg[i + 1] <= '3') {
      const char* rep = msg[i + 1] == '1' ? p1 : msg[i + 1] == '2' ? p2 : p3;
      for (size_t k = 0; rep && rep[k] && o + 1 < cap; k++) out[o++] = rep[k];
      i++;
    } else {
      out[o++] = msg[i];
    }
  }
  out[o] = 0;
}

// ---------------------------------------------------------------- keyboard

static char kbBuf[24];
static bool kbNumeric;

static void drawKeyboard() {
  tft.fillRect(0, KB_Y, 320, KB_H, C_KB_BG);
  tft.drawFastHLine(0, KB_Y, 320, C_INK);
  resetBtns();
  // header: mode toggle, live buffer display, backspace, ok
  addBtn(2, KB_Y + 3, 56, 22, kbNumeric ? "123" : "abc", 900, true);
  drawBtn(btns[nBtns - 1], C_KB_TOGGLE);
  tft.fillRect(62, KB_Y + 3, 158, 22, C_PAPER);
  tft.drawRect(62, KB_Y + 3, 158, 22, C_INK);
  tft.setTextColor(C_INK);
  tft.setTextFont(2);
  tft.drawString(kbBuf, 68, KB_Y + 8);
  addBtn(224, KB_Y + 3, 34, 22, "<", 901, true);
  drawBtn(btns[nBtns - 1], C_KB_KEY);
  addBtn(262, KB_Y + 3, 56, 22, "Ok", 902, true);
  drawBtn(btns[nBtns - 1], C_KB_OK);
  tft.setTextDatum(TL_DATUM);

  if (kbNumeric) {
    // numerals: 1..5 / 6..0, two wide rows
    const char* r1 = "12345";
    const char* r2 = "67890";
    for (int i = 0; i < 5; i++) {
      char k[2] = {r1[i], 0};
      addBtn(2 + i * 63, KB_Y + 29, 61, 27, k, '0' + r1[i] - '0', true);
      drawBtn(btns[nBtns - 1], C_KB_KEY);
      char k2[2] = {r2[i], 0};
      addBtn(2 + i * 63, KB_Y + 59, 61, 27, k2, '0' + r2[i] - '0', true);
      drawBtn(btns[nBtns - 1], C_KB_KEY);
    }
  } else {
    // letters: QWERTY rows + space
    const char* rows[3] = {"QWERTYUIOP", "ASDFGHJKL", "ZXCVBNM"};
    for (int r = 0; r < 3; r++) {
      int n = strlen(rows[r]);
      int kw = (r == 0 ? 316 : r == 1 ? 316 : 220) / n;
      int x0 = r == 0 ? 2 : r == 1 ? 5 : 2;
      for (int i = 0; i < n; i++) {
        char k[2] = {rows[r][i], 0};
        addBtn(x0 + i * kw, KB_Y + 29 + r * 20, kw - 2, 18, k, rows[r][i], true);
        drawBtn(btns[nBtns - 1], C_KB_KEY);
      }
    }
    addBtn(172, KB_Y + 69, 146, 18, "space", ' ', true);
    drawBtn(btns[nBtns - 1], C_KB_KEY);
  }
}

// returns: 0 key handled (buffer updated), 1 ok, -1 untouched area
static int keyboardTouch(uint16_t x, uint16_t y, int maxLen, bool numericField) {
  int id = hitBtn(x, y);
  if (id == ID_NONE || id == -1) return -1;
  if (id == 900) {
    kbNumeric = !kbNumeric;
    drawKeyboard();
    return 0;
  }
  if (id == 901) {  // backspace
    if (strlen(kbBuf)) kbBuf[strlen(kbBuf) - 1] = 0;
  } else if (id == 902) {  // ok
    return 1;
  } else if (id >= ' ') {
    if ((int)strlen(kbBuf) < maxLen && (!numericField || (id >= '0' && id <= '9'))) {
      int len = strlen(kbBuf);
      kbBuf[len] = (char)id;
      kbBuf[len + 1] = 0;
    }
  }
  // refresh buffer displays
  tft.fillRect(64, KB_Y + 5, 154, 18, C_PAPER);
  tft.setTextColor(C_INK);
  tft.setTextFont(2);
  tft.drawString(kbBuf, 68, KB_Y + 8);
  return 0;
}

// ---------------------------------------------------------------- alert

static int visibleBottom(bool kbUp) { return kbUp ? KB_Y : GAME_H; }

static int showAlert(const dw::Alert& a, const char* p1 = "", const char* p2 = "",
                     const char* p3 = "", bool kbUp = false) {
  char msg[420];
  applyParams(a.message, p1, p2, p3, msg, sizeof msg);
  char lines[12][64];
  int nLines;
  int maxL = kbUp ? 5 : 10;  // keep the box inside the visible area
  wrap(msg, 22, lines, maxL, nLines);
  int boxH = 11 + 3 + nLines * 11 + 4 + 16 + 4;
  int boxW = 140;
  int boxX = (160 - boxW) / 2;
  int boxY = (visibleBottom(kbUp) - PW(boxH)) / 3;
  if (boxY < 2) boxY = 2;

  pPaper(boxX - 2, boxY - 2, boxW + 4, boxH + 4);
  dialogFrame(boxX, boxY, boxW, boxH);
  pInk(boxX, boxY, boxW, 11);
  int tw = textW(a.title) * 2 / 3;
  pTextInv(a.title, boxX + (boxW - tw) / 2, boxY);
  tft.setTextColor(C_INK);
  tft.setTextFont(2);
  for (int i = 0; i < nLines; i++) tft.drawString(lines[i], PX(boxX + 5), PY(boxY + 14 + i * 11) - 1);

  resetBtns();
  int bx = boxX + boxW - 4;
  for (int i = a.nButtons - 1; i >= 0; i--) {
    int bw = (int)(textW(a.buttons[i]) * 2 / 3) + 16;
    bx -= bw;
    pButton(bx, boxY + boxH - 18, bw, 14, a.buttons[i], ID_OK + i);
  }
  return getButton() - ID_OK;
}

static int alert(int id, const char* p1 = "", const char* p2 = "", const char* p3 = "",
                 bool kbUp = false) {
  const dw::Alert* a = dw::alerts::find(id);
  if (!a) return 0;
  return showAlert(*a, p1, p2, p3, kbUp);
}

// ---------------------------------------------------------------- screen + forms

static void drawScreenBg() {
  tft.fillScreen(TFT_BLACK);
  tft.fillRect(GAME_X, GAME_Y, GAME_W, GAME_H, C_PAPER);
}

static void drawScoreRows(int y0) {
  char name[24];
  tft.setTextColor(C_INK);
  tft.setTextFont(2);
  for (int i = 0, y = y0; i < dw::HS_RECORDS; i++, y += 12) {
    if (game->hsScore(i) < 1) continue;
    game->hsName(i, name, sizeof name);
    name[13] = 0;  // 88px clip at 6px/char
    tft.drawString(name, PX(5), PY(y) - 1);
    tft.drawString("$", PX(94), PY(y) - 1);
    char score[16];
    snprintf(score, sizeof score, "%d", (int)dw::dtoi(game->hsScore(i)));
    tft.drawString(score, PX(100), PY(y) - 1);
  }
}

static bool anyScore() {
  for (int i = 0; i < dw::HS_RECORDS; i++)
    if (game->hsScore(i) >= 1) return true;
  return false;
}

// ---- main form (1003) ----

static void drawMain() {
  const dw::State& s = game->state();
  drawScreenBg();
  resetBtns();

  // form background + non-modal title (tap = menu)
  pPaper(2, 2, 156, 156);
  int tw = textW(s.locName) * 2 / 3;
  pInk(2, 2, tw + 4, 11);
  pTextInv(s.locName, 4, 2);
  pInk(2, 13, 156, 2);
  addBtn(PX(2), PY(2), PW(156), PW(11), nullptr, ID_MENU);

  // triggers (frames from the form def)
  for (int i = 0; i < dw::NUM_DRUGS; i++) {
    int y = 20 + i * 13;
    pTrigger(25, y, 40, 12, dw::Game::drugName(i), ID_NONE);
    pTrigger(4, y, 20, 12, nullptr, ID_ROW_BASE + i);   // qty -> sell
    pTrigger(66, y, 40, 12, nullptr, ID_PRICE_BASE + i);  // price -> buy
  }

  // ProcessForm(main) values
  char buf[48];
  tft.setTextColor(C_INK);
  tft.setTextFont(2);
  int total = 0;
  for (int i = 0; i < dw::NUM_DRUGS; i++) {
    int y = 20 + i * 13;
    snprintf(buf, sizeof buf, "%d", s.qty[i]);
    tft.fillRect(PX(6), PY(y), PW(18), PW(11), C_PAPER);
    tft.drawString(buf, PX(7), PY(y) - 1);
    total = dw::i16(total + s.qty[i]);
    tft.fillRect(PX(75), PY(y), PW(30), PW(11), C_PAPER);
    if (s.price[i] > 0) {
      snprintf(buf, sizeof buf, "$%d", (int)s.price[i]);
      tft.drawString(buf, PX(69), PY(y) - 1);
    } else {
      tft.drawString("None", PX(69), PY(y) - 1);
    }
  }
  const double monies[3] = {s.cash, s.debt, s.savings};
  const int mony[3] = {32, 58, 84};
  for (int i = 0; i < 3; i++) {
    char m[24];
    dw::Game::formatMoney(monies[i], m, sizeof m);
    tft.fillRect(PX(115), PY(mony[i]), PW(40), PW(11), C_PAPER);
    tft.drawString(m, PX(115), PY(mony[i]) - 1);
  }
  tft.fillRect(PX(115), PY(110), PW(40), PW(11), C_PAPER);
  snprintf(buf, sizeof buf, "%d/%d", total, (int)s.coat);
  tft.drawString(buf, PX(110), PY(110) - 1);
  tft.fillRect(PX(6), PY(125), PW(150), PW(11), C_PAPER);
  snprintf(buf, sizeof buf, "Time remaining: %d days", (int)s.days);
  tft.drawString(buf, PX(7), PY(126) - 1);
  if (s.gun != 0) {
    if (s.gun == 2) {
      tft.drawString("Shot", PX(122), PY(126) - 1);
      tft.drawString("Gun", PX(123), PY(136) - 1);
    } else {
      tft.drawString("Gun", PX(123), PY(126) - 1);
    }
  }

  // static labels (bold headers + "$")
  pText("Cash", 121, 20, true);
  pText("$", 109, 32);
  pText("Debt", 120, 46, true);
  pText("$", 109, 58);
  pText("Savings", 113, 72, true);
  pText("$", 109, 84);
  pText("Coat", 121, 98, true);

  pButton(5, 140, 26, 12, "Sell", ID_SELL);
  pButton(41, 140, 25, 12, "Jet", ID_JET);
  pButton(77, 140, 28, 12, "Buy", ID_BUY);
}

// ---- jet form (1002) ----

static void drawJet() {
  const dw::State& s = game->state();
  drawScreenBg();
  resetBtns();
  pPaper(2, 2, 156, 156);
  dialogFrame(2, 2, 156, 156);
  pTitle(2, 2, 156, "Jet", true);
  pText("Where to, dude?", 36, 20, true);
  for (int i = 0; i < dw::NUM_LOCS; i++)
    pTrigger(45, 40 + i * 13, 70, 12, dw::Game::locationLabel(i), ID_LOC_BASE + i, i != s.location);

  if (s.location >= 0) {
    int w = strlen(s.locName) * 6 + 70;
    int x = 80 - (w >> 1);
    if (x < 1) x = 1;
    pText("Current location: ", x, 123);
    pText(s.locName, x + 70, 123, true);
    pButton(59, 140, 38, 12, "Cancel", ID_CANCEL);
  }
}

// ---- intro (1000) + start (1001) ----

static void drawIntro() {
  drawScreenBg();
  resetBtns();
  pPaper(2, 2, 156, 156);
  tft.setTextColor(C_INK);
  tft.setTextFont(2);
  pText("DopeWars", 72, 15, true);
  pText("Version 2.4.6", 72, 30);
  pText("Compiled 12/10/2005", 72, 40);
  pText("Created by", 72, 52);
  pText("  Matthew Lee", 72, 62);
  pText("Updated by", 72, 73);
  pText("  Michael Hallett", 72, 83);
  pText("Based on Drug Wars", 72, 94);
  pText("   by John E. Dell", 72, 104);
  pText("Web port by", 72, 115);
  pText("  Jeff Ulicny", 72, 125);
  pText("ESP32 CYD port", 72, 136);
  pButton(72, 148, 24, 12, "Ok", ID_OK);
}

static void drawStart() {
  drawScreenBg();
  resetBtns();
  pPaper(2, 2, 156, 156);
  pButton(48, 143, 60, 12, "Start Game", ID_START);
}

// ---- game over (1007) ----

static void drawGameOver() {
  const dw::State& s = game->state();
  drawScreenBg();
  resetBtns();
  pPaper(2, 2, 156, 156);
  dialogFrame(2, 2, 156, 156);
  pTitle(2, 2, 156, "Game Over", true);
  char cash[24], final[48];
  dw::Game::formatMoney(s.cash, cash, sizeof cash);
  snprintf(final, sizeof final, "Final Cash: $%s", cash);
  pText(final, 5, 20, true);
  const char *l1, *l2;
  if (s.cops == -1) { l1 = "You're dead."; l2 = "Congratulations."; }
  else if (s.cash < 0) { l1 = "The Loan Shark's thugs broke your"; l2 = "legs."; }
  else if (s.cash >= 1e12) { l1 = "You retired filthy rich in the"; l2 = "Carribbean."; }
  else if (s.cash >= 1e9) { l1 = "You retired a billionaire in the"; l2 = "Carribbean."; }
  else if (s.cash >= 1e6) { l1 = "You retired a millionaire in the"; l2 = "Carribbean."; }
  else if (s.cash > 2000) { l1 = "Congratulations!"; l2 = "You didn't do half bad."; }
  else { l1 = "You didn't make any money!"; l2 = "Better luck next time."; }
  pText(l1, 5, 35);
  pText(l2, 5, 46);
  pText("High Scores", 49, 60, true);
  drawScoreRows(75);
  pButton(38, 140, 79, 12, "Start New Game", ID_START);
}

// ---- high scores popup (9111) ----

static void drawHighScores() {
  drawScreenBg();
  resetBtns();
  pPaper(2, 60, 156, 98);
  dialogFrame(2, 60, 156, 98);
  pTitle(2, 60, 156, "High Scores", true);
  drawScoreRows(75);
  if (!anyScore()) pText("There are no high scores.", 16, 100);
  pButton(66, 142, 24, 12, "Ok", ID_BACK);
}

// ---- contact (8000) ----

static void drawAbout() {
  drawScreenBg();
  resetBtns();
  pPaper(2, 2, 156, 156);
  dialogFrame(2, 2, 156, 156);
  pInk(2, 2, 156, 11);
  pTextInv("Contact Information", 2 + (156 - 19 * 6) / 2, 2);
  pText("Michael Hallett", 47, 20);
  pText("DopeWarsSupport@gmail.com", 16, 40);
  pText("http://dopewars.kicks-ass.net", 16, 60);
  pText("AIM: DopeWarsOnAIM", 34, 80);
  pText("ESP32 CYD port of the web remake", 16, 100);
  pButton(65, 120, 25, 12, "OK", ID_BACK);
}

// ---- menu overlay (Palm menu dropdown) ----

static const char* MENU_ITEMS[] = {"New Game", "High Scores", "Verify Scores", "About", "Calibrate Touch", "Display Setup"};

static void drawMenuOverlay() {
  int mw = 80, mx = 4, my = 15;
  int mh = 13 * 6 + 4;
  pPaper(mx, my, mw, mh);
  tft.fillRect(PX(mx), PY(my), PW(mw), PW(mh), C_PAPER);
  dialogFrame(mx, my, mw, mh);
  tft.setTextColor(C_INK);
  tft.setTextFont(2);
  for (int i = 0; i < 6; i++) {
    tft.drawString(MENU_ITEMS[i], PX(mx + 4), PY(my + 3 + i * 13) - 1);
    addBtn(PX(mx), PY(my + i * 13), PW(mw), PW(13), nullptr, ID_NEWGAME + i);
  }
}

// ---------------------------------------------------------------- edit dialogs

// Palm-style modal edit dialog above the keyboard. Button ids: Ok, [maxLabel],
// ["000"], Cancel. Layouts follow forms 1004/1005/1006/9994/9999/9150.
static void drawEditDialog(const char* title, const char* prompt, const char* question,
                           const char* maxLabel, bool has000, const char* entry,
                           int fieldX, int fieldW, bool text) {
  const int fx = 2, fy = 2, fw = 156, fh = 68;
  pPaper(fx, fy, fw, fh);
  dialogFrame(fx, fy, fw, fh);
  pTitle(fx, fy, fw, title, true);

  char lines[2][64];
  int nLines;
  wrap(prompt, 24, lines, 2, nLines);
  for (int i = 0; i < nLines; i++) pText(lines[i], 5, 15 + i * 11);

  if (question[0]) pText(question, 5, 40);
  if (!text) pText("$", fieldX - 6, 40);
  pField(fieldX, 40, fieldW, 20, entry, true);

  if (maxLabel[0] && has000) {  // borrow / repay: "000" beside the field
    pButton(111, 40, 35, 12, "\"000\"", 920);
  }
  if (strcmp(maxLabel, "Max") == 0) {
    pButton(20, 52, 24, 12, "Ok", ID_OK);
    pButton(56, 52, 31, 12, "Max", 910);
    pButton(100, 52, 38, 12, "Cancel", ID_CANCEL);
  } else if (strcmp(maxLabel, "Entire Debt") == 0) {
    pButton(10, 52, 24, 12, "Ok", ID_OK);
    pButton(43, 52, 58, 12, "Entire Debt", 910);
    pButton(111, 52, 38, 12, "Cancel", ID_CANCEL);
  } else if (strcmp(maxLabel, "Max Amount") == 0) {
    pButton(10, 52, 24, 12, "Ok", ID_OK);
    pButton(40, 52, 65, 12, "Max Amount", 910);
    pButton(111, 52, 38, 12, "Cancel", ID_CANCEL);
  } else if (has000) {
    pButton(30, 52, 24, 12, "Ok", ID_OK);
    pButton(60, 52, 35, 12, "\"000\"", 920);
    pButton(100, 52, 38, 12, "Cancel", ID_CANCEL);
  } else {
    pButton(66, 52, 24, 12, "Ok", ID_OK);
  }
}

// returns AMT_OK / AMT_MAX / AMT_CANCEL
static int amountDialog(const char* title, const char* prompt, const char* question,
                        const char* maxLabel, double maxVal, bool has000, double& outValue) {
  kbBuf[0] = 0;
  kbNumeric = true;
  bool qtyField = question[0] != 0;  // buy/sell: 3 chars, field right of question
  int fieldX = qtyField ? 135 : (strcmp(maxLabel, "") == 0 ? 50 : 40);
  int fieldW = qtyField ? 15 : 60;
  int maxChars = qtyField ? 3 : 12;

  auto redraw = [&]() {
    drawScreenBg();
    resetBtns();
    drawEditDialog(title, prompt, question, maxLabel, has000, kbBuf, fieldX, fieldW, false);
    drawKeyboard();
  };
  redraw();
  for (;;) {
    uint16_t x, y;
    while (!getTouchPt(x, y)) delay(10);
    waitRelease();
    if (y >= KB_Y) {
      int r = keyboardTouch(x, y, maxChars, true);
      if (r == 1) {
        outValue = strtod(kbBuf, nullptr);
        return dw::AMT_OK;
      }
      if (r == 0) {
        // refresh the field on the dialog
        tft.fillRect(PX(fieldX), PY(40), PW(fieldW), PW(11), C_PAPER);
        for (int i = fieldX; i < fieldX + fieldW; i += 2) pInk(i, 50, 1, 1);
        tft.setTextColor(C_INK);
        tft.setTextFont(2);
        tft.drawString(kbBuf, PX(fieldX), PY(40) - 1);
      }
      continue;
    }
    int id = hitBtn(x, y);
    if (id == ID_OK) { outValue = strtod(kbBuf, nullptr); return dw::AMT_OK; }
    if (id == ID_CANCEL) return dw::AMT_CANCEL;
    if (id == 910) return dw::AMT_MAX;
    if (id == 920 && strlen(kbBuf) <= 9) { strcat(kbBuf, "000"); redraw(); }
  }
}

// new high score name entry (form 9150); keyboard in abc mode
static bool textDialog(const char* title, const char* prompt, char* out, int maxLen) {
  kbBuf[0] = 0;
  kbNumeric = false;
  auto redraw = [&]() {
    drawScreenBg();
    resetBtns();
    drawEditDialog(title, prompt, "Enter your name:", "", false, kbBuf, 77, 75, true);
    drawKeyboard();
  };
  redraw();
  for (;;) {
    uint16_t x, y;
    while (!getTouchPt(x, y)) delay(10);
    waitRelease();
    if (y >= KB_Y) {
      int r = keyboardTouch(x, y, maxLen, false);
      if (r == 1) {
        strncpy(out, kbBuf, maxLen);
        out[maxLen] = 0;
        return true;
      }
      if (r == 0) {
        tft.fillRect(PX(77), PY(40), PW(75), PW(11), C_PAPER);
        for (int i = 77; i < 77 + 75; i += 2) pInk(i, 50, 1, 1);
        tft.setTextColor(C_INK);
        tft.setTextFont(2);
        tft.drawString(kbBuf, PX(77), PY(40) - 1);
      }
      continue;
    }
    int id = hitBtn(x, y);
    if (id == ID_OK) {
      strncpy(out, kbBuf, maxLen);
      out[maxLen] = 0;
      return true;
    }
  }
}

// ---------------------------------------------------------------- UI adapter

class CydUI : public dw::UI {
 public:
  int alert(const dw::Alert& a, const char* p1 = "", const char* p2 = "",
            const char* p3 = "") override {
    return showAlert(a, p1, p2, p3);
  }
  int amountDialog(const char* title, const char* prompt, const char* question,
                   const char* maxLabel, double maxVal, bool has000,
                   double& outValue) override {
    return ::amountDialog(title, prompt, question, maxLabel, maxVal, has000, outValue);
  }
  bool textDialog(const char* title, const char* prompt, char* out, int maxLen) override {
    return ::textDialog(title, prompt, out, maxLen);
  }
  void drawMain() override { ::drawMain(); }
};

// ---------------------------------------------------------------- flow

static enum Form { F_INTRO, F_START, F_JET, F_MAIN, F_GAMEOVER, F_SCORES, F_ABOUT } form;
static bool menuOpen = false;

static void showJet() {
  form = F_JET;
  drawJet();
}

static void showMain() {
  form = F_MAIN;
  if (!game->arrivedMain()) {
    form = F_GAMEOVER;
    drawGameOver();
  }
}

static void redrawForm() {
  switch (form) {
    case F_INTRO: drawIntro(); break;
    case F_START: drawStart(); break;
    case F_JET: drawJet(); break;
    case F_MAIN: drawMain(); break;
    case F_GAMEOVER: drawGameOver(); break;
    case F_SCORES: drawHighScores(); break;
    case F_ABOUT: drawAbout(); break;
  }
}

// hold BOOT ~1 second at any time to re-run display orientation + touch setup
static void runSetupWizard() {
  menuOpen = false;
  chooseRotation();
  saveDispRot();
  runTouchCalibration();
  redrawForm();
}

static void verifyScores() {
  if (game->hsScore(0) == 0) { alert(9017); return; }
  int i = 0, btn;
  do {
    char name[24], score[16], code[16];
    game->hsName(i, name, sizeof name);
    snprintf(score, sizeof score, "%d", (int)dw::dtoi(game->hsScore(i)));
    game->makeScoreVerificationCode(i, code, sizeof code);
    btn = alert(9112, name, score, code);
    if (btn == 1) {
      do { i--; if (i < 0) i = dw::HS_RECORDS - 1; } while (game->hsScore(i) == 0);
    } else if (btn == 2) {
      do { i++; if (i >= dw::HS_RECORDS) i = 0; } while (game->hsScore(i) == 0);
    }
  } while (btn != 0);
}

static void handleMainTouch(int id) {
  if (id == ID_NONE) return;
  if (id == ID_SELL) { alert(9107); drawMain(); }
  else if (id == ID_BUY) { alert(9106); drawMain(); }
  else if (id == ID_JET) showJet();
  else if (id == ID_MENU) { menuOpen = true; drawMenuOverlay(); }
  else if (id >= ID_ROW_BASE && id < ID_PRICE_BASE) {
    game->sellDrug(id - ID_ROW_BASE);
    drawMain();
  } else if (id >= ID_PRICE_BASE) {
    game->buyDrug(id - ID_PRICE_BASE);
    drawMain();
  }
}

static void handleJetTouch(int id) {
  if (id == ID_NONE) return;
  if (id == ID_CANCEL) { showMain(); return; }
  if (id >= ID_LOC_BASE && id < ID_LOC_BASE + dw::NUM_LOCS) {
    if (game->selectLocation(id - ID_LOC_BASE)) showMain();
    else drawJet();
  }
}

// returns true if the menu item was handled (menu stays open otherwise closes)
static void handleMenuTouch(int id) {
  menuOpen = false;
  switch (id) {
    case ID_NONE: return;
    case ID_NEWGAME:
      if (alert(9109) == 1) { game->startNewGame(); showJet(); }
      else drawMain();
      break;
    case ID_SCORES:
      form = F_SCORES;
      drawHighScores();
      break;
    case ID_VERIFY: verifyScores(); drawMain(); break;
    case ID_ABOUT: form = F_ABOUT; drawAbout(); break;
    case ID_CALIB: runTouchCalibration(); drawMain(); break;
    case ID_DISP:
      chooseRotation();
      saveDispRot();
      runTouchCalibration();
      drawMain();
      break;
  }
}

// ---------------------------------------------------------------- setup/loop

void setup() {
  pinMode(0, INPUT_PULLUP);
  pinMode(TFT_BL, OUTPUT);
  digitalWrite(TFT_BL, HIGH);
  tft.init();
  tft.setRotation(1);
  tft.fillScreen(TFT_BLACK);
  SPI.begin(TOUCH_CLK_PIN, TOUCH_MISO_PIN, TOUCH_MOSI_PIN, TOUCH_CS_PIN);
  touch.begin();
  touch.setRotation(1);

  DispCfg dc;
  if (nvs.loadDispCfg(dc)) {
    dispRot = dc.rot;
    tft.setRotation(dispRot);
  } else {
    chooseRotation();
    saveDispRot();
  }

  tcalValid = nvs.loadTouchCal(tcal);
  if (!tcalValid) runTouchCalibration();

  static CydUI ui;
  static dw::Game g(ui, nvs);
  game = &g;
  game->seedRandom(esp_random() ^ ((uint32_t)analogRead(34) << 16) ^ micros());
  game->begin();

  if (!nvs.hasPrefs()) {
    drawIntro();
    form = F_INTRO;
  } else if (game->hasLocation()) {
    drawMain();
    form = F_MAIN;
  } else {
    drawJet();
    form = F_JET;
  }
}

void loop() {
  if (digitalRead(0) == LOW) {
    uint32_t t0 = millis();
    delay(20);
    while (digitalRead(0) == LOW) delay(10);
    if (millis() - t0 >= 400) {
      runSetupWizard();
      return;
    }
  }
  uint16_t x, y;
  if (!getTouchPt(x, y)) {
    delay(10);
    return;
  }
  waitRelease();
  int id = hitBtn(x, y);
  if (id == ID_NONE || id == -1) {
    if (menuOpen) {
      menuOpen = false;
      drawMain();
    }
    return;
  }
  if (menuOpen) {
    handleMenuTouch(id);
    return;
  }
  switch (form) {
    case F_INTRO:
      if (id == ID_OK) { drawStart(); form = F_START; }
      break;
    case F_START:
      if (id == ID_START) showJet();
      break;
    case F_MAIN: handleMainTouch(id); break;
    case F_JET: handleJetTouch(id); break;
    case F_GAMEOVER:
      if (id == ID_START) { game->startNewGame(); showJet(); }
      break;
    case F_SCORES:
    case F_ABOUT:
      if (id == ID_BACK) showMain();
      break;
  }
}
