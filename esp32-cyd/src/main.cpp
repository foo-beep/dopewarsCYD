// DopeWars 2.4.6 for the ESP32 "Cheap Yellow Display" (ESP32-2432S028).
// Native C++ port of the web/Palm OS remake in the repository root; the game
// rules, prices, odds, wording and the original's quirks all match.
//
// Hardware: ILI9341 320x240 display (HSPI), XPT2046 resistive touch (shared
// SPI, TOUCH_CS), NVS-backed saves, no extra libraries beyond TFT_eSPI.
//
// UI: tap a quantity to sell, a price to buy (as in the Palm original),
// Jet to travel. Alerts and amount dialogs reproduce the Palm resource texts.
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

// CYD ESP32-2432S028 touch wiring (separate VSPI bus, not the display bus)
#define TOUCH_CLK_PIN 25
#define TOUCH_MISO_PIN 39
#define TOUCH_MOSI_PIN 32
#define TOUCH_CS_PIN 33
#define TOUCH_IRQ_PIN 36

// ---------------------------------------------------------------- palette

static const uint16_t C_BG = TFT_BLACK;
static const uint16_t C_TITLE_BG = TFT_NAVY;
static const uint16_t C_TITLE_FG = TFT_WHITE;
static const uint16_t C_TEXT = TFT_WHITE;
static const uint16_t C_DIM = TFT_DARKGREY;
static const uint16_t C_BTN = TFT_DARKGREEN;
static const uint16_t C_BTN_OFF = 0x2104;
static const uint16_t C_ROW_ALT = 0x1040;  // subtle stripe
static const uint16_t C_OK = TFT_DARKGREEN;
static const uint16_t C_CANCEL = TFT_MAROON;
static const uint16_t C_MAX = 0x7220;

// ---------------------------------------------------------------- layout

static const int W = 320, H = 240;
static const int TITLE_H = 22;
static const int ROW_H = 20;
static const int TABLE_Y = TITLE_H + 12;             // header + 8 rows
static const int STATS_Y = TABLE_Y + 8 * ROW_H;
static const int BTN_Y = H - 24;

// ---------------------------------------------------------------- buttons

struct Btn {
  int16_t x, y, w, h;
  const char* label;
  int id;
  bool enabled;
};

static Btn btns[32];
static int nBtns;

enum {
  ID_NONE = 0, ID_SELL, ID_JET, ID_BUY, ID_MENU, ID_OK, ID_CANCEL, ID_START,
  ID_NEWGAME, ID_SCORES, ID_VERIFY, ID_ABOUT, ID_BACK, ID_LOC0, ID_KEYB =
  100,  // keyboard keys start at 100
  ID_LOC_BASE = 200,  // + location index
  ID_ROW_BASE = 300,  // + drug index (sell zone)
  ID_PRICE_BASE = 400,  // + drug index (buy zone)
  ID_KEY_BASE = 500,  // + keypad key
};

static void resetBtns() { nBtns = 0; }

static void addBtn(int16_t x, int16_t y, int16_t w, int16_t h, const char* label, int id,
                   bool enabled = true) {
  if (nBtns >= 32) return;
  btns[nBtns++] = {x, y, w, h, label, id, enabled};
}

static void drawBtn(const Btn& b, uint16_t color) {
  tft.fillRect(b.x, b.y, b.w, b.h, b.enabled ? color : C_BTN_OFF);
  tft.drawRect(b.x, b.y, b.w, b.h, TFT_WHITE);
  if (b.label && b.label[0]) {
    tft.setTextColor(TFT_WHITE);
    tft.setTextDatum(MC_DATUM);
    tft.setTextSize(1);
    tft.setTextFont(2);
    tft.drawString(b.label, b.x + b.w / 2, b.y + b.h / 2 + 1);
    tft.setTextDatum(TL_DATUM);
  }
}

static void drawBtns(uint16_t color = C_BTN) {
  for (int i = 0; i < nBtns; i++) drawBtn(btns[i], color);
}

// ---------------------------------------------------------------- touch

static void waitRelease() {
  while (touch.touched()) delay(10);
}

static bool getTouchPt(uint16_t& sx, uint16_t& sy) {
  if (!touch.tirqTouched() || !touch.touched()) return false;
  TS_Point p = touch.getPoint();
  // raw ~0..4095; adjust the two map() pairs if your unit is offset
  sx = constrain((int)map(p.x, 200, 3700, 1, W), 1, W);
  sy = constrain((int)map(p.y, 240, 3800, 1, H), 1, H);
  return true;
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
    if (len == maxChars && *p && *p != ' ' && *p != '\n') { /* mid-word cut, fine */ }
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

// ---------------------------------------------------------------- alert

static int showAlert(const dw::Alert& a, const char* p1 = "", const char* p2 = "",
                     const char* p3 = "") {
  char msg[420];
  applyParams(a.message, p1, p2, p3, msg, sizeof msg);
  char lines[12][64];
  int nLines;
  wrap(msg, 48, lines, 12, nLines);
  int boxH = 14 + 10 + nLines * 10 + 8 + 26;
  int boxY = (H - boxH) / 2;
  int boxW = 300, boxX = (W - boxW) / 2;
  tft.fillRect(boxX, boxY, boxW, boxH, 0x528A);  // dark slate
  tft.drawRect(boxX, boxY, boxW, boxH, TFT_WHITE);
  tft.fillRect(boxX + 1, boxY + 1, boxW - 2, 12, C_TITLE_BG);
  tft.setTextColor(TFT_WHITE);
  tft.setTextSize(1);
  tft.setTextFont(1);
  tft.drawString(a.title, boxX + 4, boxY + 3);
  for (int i = 0; i < nLines; i++) tft.drawString(lines[i], boxX + 6, boxY + 24 + i * 10);
  resetBtns();
  int bw = boxW / a.nButtons;
  for (int i = 0; i < a.nButtons; i++)
    addBtn(boxX + i * bw + 2, boxY + boxH - 26, bw - 4, 22, a.buttons[i], ID_OK + i);
  drawBtns(TFT_OLIVE);
  for (;;) {
    uint16_t x, y;
    while (!getTouchPt(x, y)) delay(10);
    waitRelease();
    for (int i = 0; i < nBtns; i++) {
      const Btn& b = btns[i];
      if (x >= b.x && x < b.x + b.w && y >= b.y && y < b.y + b.h) {
        drawBtn(b, TFT_YELLOW);
        delay(80);
        return b.id - ID_OK;
      }
    }
  }
}

static int alert(int id, const char* p1 = "", const char* p2 = "", const char* p3 = "") {
  const dw::Alert* a = dw::alerts::find(id);
  if (!a) return 0;
  return showAlert(*a, p1, p2, p3);
}

// ---------------------------------------------------------------- forms

static void drawTitleBar(const char* title, bool withMenu) {
  tft.fillRect(0, 0, W, TITLE_H, C_TITLE_BG);
  tft.setTextColor(C_TITLE_FG);
  tft.setTextSize(1);
  tft.setTextFont(2);
  tft.drawString(title, 4, 4);
  if (withMenu) {
    addBtn(W - 30, 0, 30, TITLE_H, nullptr, ID_MENU);
    tft.fillRect(W - 32, 4, 4, 3, C_TITLE_FG);
    tft.fillRect(W - 32, 10, 4, 3, C_TITLE_FG);
    tft.fillRect(W - 32, 16, 4, 3, C_TITLE_FG);
  }
}

// ---- keypad dialog (amount entry) ----

static int amountDialog(const char* title, const char* prompt, bool hasMax, double maxVal,
                        bool has000, double& outValue) {
  tft.fillScreen(C_BG);
  drawTitleBar(title, false);
  char lines[4][64];
  int nLines;
  wrap(prompt, 52, lines, 4, nLines);
  tft.setTextColor(TFT_LIGHTGREY);
  tft.setTextFont(1);
  for (int i = 0; i < nLines; i++) tft.drawString(lines[i], 6, TITLE_H + 4 + i * 10);

  char entry[14] = "";
  int valY = TITLE_H + 40;
  auto drawEntry = [&]() {
    tft.fillRect(6, valY, W - 12, 20, TFT_BLACK);
    tft.drawRect(6, valY, W - 12, 20, TFT_LIGHTGREY);
    char shown[20];
    snprintf(shown, sizeof shown, "$%s", entry);
    tft.setTextColor(TFT_YELLOW);
    tft.setTextFont(2);
    tft.setTextDatum(TR_DATUM);
    tft.drawString(shown, W - 12, valY + 3);
    tft.setTextDatum(TL_DATUM);
  };
  drawEntry();

  resetBtns();
  const int kY = valY + 24;
  const int kw = W / 4 - 4, kh = 33, gx = 4, gy = 3;
  const char* kLabels[4][4] = {{"1", "2", "3", "<"}, {"4", "5", "6", "C"},
                               {"7", "8", "9", "000"}, {"Max", "0", "Ok", "Cancel"}};
  const int kIds[4][4] = {
      {ID_KEY_BASE + 1, ID_KEY_BASE + 2, ID_KEY_BASE + 3, ID_KEY_BASE + 10},
      {ID_KEY_BASE + 4, ID_KEY_BASE + 5, ID_KEY_BASE + 6, ID_KEY_BASE + 11},
      {ID_KEY_BASE + 7, ID_KEY_BASE + 8, ID_KEY_BASE + 9, ID_KEY_BASE + 12},
      {ID_KEY_BASE + 20, ID_KEY_BASE + 0, ID_KEY_BASE + 30, ID_KEY_BASE + 31}};
  for (int r = 0; r < 4; r++)
    for (int c = 0; c < 4; c++) {
      bool enabled = true;
      if (c == 3 && r == 2 && !has000) enabled = false;
      if (c == 0 && r == 3 && !hasMax) enabled = false;
      addBtn(c * (kw + gx) + 2, kY + r * (kh + gy), kw, kh, kLabels[r][c], kIds[r][c], enabled);
    }
  // draw with per-key colors
  for (int i = 0; i < nBtns; i++) {
    const Btn& b = btns[i];
    uint16_t col = 0x2124;  // dark grey keys
    if (b.id == ID_KEY_BASE + 30) col = C_OK;
    else if (b.id == ID_KEY_BASE + 31) col = C_CANCEL;
    else if (b.id == ID_KEY_BASE + 20) col = C_MAX;
    drawBtn(b, col);
  }

  for (;;) {
    uint16_t x, y;
    while (!getTouchPt(x, y)) delay(10);
    int hit = -1;
    for (int i = 0; i < nBtns; i++) {
      const Btn& b = btns[i];
      if (x >= b.x && x < b.x + b.w && y >= b.y && y < b.y + b.h) hit = i;
    }
    if (hit < 0) { waitRelease(); continue; }
    int k = btns[hit].id - ID_KEY_BASE;
    drawBtn(btns[hit], TFT_YELLOW);
    waitRelease();
    drawBtn(btns[hit], btns[hit].id == ID_KEY_BASE + 30 ? C_OK
             : btns[hit].id == ID_KEY_BASE + 31         ? C_CANCEL
             : btns[hit].id == ID_KEY_BASE + 20         ? C_MAX
                                                        : 0x2124);
    if (k >= 0 && k <= 9 && strlen(entry) < 12) {
      int len = strlen(entry);
      entry[len] = (char)('0' + k);
      entry[len + 1] = 0;
    } else if (k == 10) {  // backspace
      entry[strlen(entry) > 0 ? strlen(entry) - 1 : 0] = 0;
    } else if (k == 11) {  // clear
      entry[0] = 0;
    } else if (k == 12 && has000 && strlen(entry) <= 9) {  // x1000
      strcat(entry, "000");
    } else if (k == 20 && hasMax) {
      outValue = maxVal;
      return dw::AMT_MAX;
    } else if (k == 30) {
      outValue = strtod(entry, nullptr);
      return dw::AMT_OK;
    } else if (k == 31) {
      return dw::AMT_CANCEL;
    }
    drawEntry();
  }
}

// ---- keyboard dialog (high score name) ----

static bool textDialog(const char* title, const char* prompt, char* out, int maxLen) {
  tft.fillScreen(C_BG);
  drawTitleBar(title, false);
  char lines[3][64];
  int nLines;
  wrap(prompt, 52, lines, 3, nLines);
  tft.setTextColor(TFT_LIGHTGREY);
  tft.setTextFont(1);
  for (int i = 0; i < nLines; i++) tft.drawString(lines[i], 6, TITLE_H + 4 + i * 10);

  int textY = TITLE_H + 36;
  char buf[24];
  buf[0] = 0;
  auto drawText = [&]() {
    tft.fillRect(6, textY, W - 12, 20, TFT_BLACK);
    tft.drawRect(6, textY, W - 12, 20, TFT_LIGHTGREY);
    tft.setTextColor(TFT_YELLOW);
    tft.setTextFont(2);
    tft.drawString(buf, 10, textY + 3);
  };
  drawText();

  resetBtns();
  static const char* row1 = "QWERTYUIOP";
  static const char* row2 = "ASDFGHJKL";
  static const char* row3 = "ZXCVBNM";
  const int kY = textY + 24;
  const int kw = 29, kh = 30, gx = 1, gy = 4;
  static char keyLabel[26][2];
  static int keyId[26];
  int ki = 0;
  for (int c = 0; c < 10; c++) {
    keyLabel[ki][0] = row1[c]; keyLabel[ki][1] = 0; keyId[ki] = row1[c];
    addBtn(c * (kw + gx) + 4, kY, kw, kh, keyLabel[ki], ID_KEYB + ki);
    ki++;
  }
  for (int c = 0; c < 9; c++) {
    keyLabel[ki][0] = row2[c]; keyLabel[ki][1] = 0; keyId[ki] = row2[c];
    addBtn(c * (kw + gx) + 9, kY + (kh + gy), kw, kh, keyLabel[ki], ID_KEYB + ki);
    ki++;
  }
  for (int c = 0; c < 7; c++) {
    keyLabel[ki][0] = row3[c]; keyLabel[ki][1] = 0; keyId[ki] = row3[c];
    addBtn(c * (kw + gx) + 33, kY + 2 * (kh + gy), kw, kh, keyLabel[ki], ID_KEYB + ki);
    ki++;
  }
  addBtn(4, kY + 3 * (kh + gy), 70, kh, "<", ID_KEYB + 90);
  addBtn(78, kY + 3 * (kh + gy), 110, kh, "-", ID_KEYB + 91);  // space
  addBtn(192, kY + 3 * (kh + gy), 124, kh, "Ok", ID_KEYB + 92);
  drawBtns(0x2124);

  for (;;) {
    uint16_t x, y;
    while (!getTouchPt(x, y)) delay(10);
    int hit = -1;
    for (int i = 0; i < nBtns; i++) {
      const Btn& b = btns[i];
      if (x >= b.x && x < b.x + b.w && y >= b.y && y < b.y + b.h) hit = i;
    }
    if (hit < 0) { waitRelease(); continue; }
    int k = btns[hit].id - ID_KEYB;
    drawBtn(btns[hit], TFT_YELLOW);
    waitRelease();
    drawBtn(btns[hit], 0x2124);
    if (k < 26) {
      if ((int)strlen(buf) < maxLen && (int)strlen(buf) < 22) {
        int len = strlen(buf);
        buf[len] = (char)keyId[k];
        buf[len + 1] = 0;
      }
    } else if (k == 90) {
      if (strlen(buf)) buf[strlen(buf) - 1] = 0;
    } else if (k == 91) {
      if ((int)strlen(buf) < maxLen && (int)strlen(buf) < 22) {
        int len = strlen(buf);
        buf[len] = ' ';
        buf[len + 1] = 0;
      }
    } else if (k == 92) {
      strncpy(out, buf, maxLen);
      out[maxLen] = 0;
      return true;
    }
    drawText();
  }
}

// ---- main form ----

static void drawMain() {
  const dw::State& s = game->state();
  tft.fillScreen(C_BG);
  char title[24];
  snprintf(title, sizeof title, "%s", s.locName);
  resetBtns();
  drawTitleBar(title, true);
  char daysTxt[16];
  snprintf(daysTxt, sizeof daysTxt, "T:%dd", s.days);
  tft.setTextColor(TFT_CYAN);
  tft.setTextFont(2);
  tft.setTextDatum(TR_DATUM);
  tft.drawString(daysTxt, W - 34, 4);
  tft.setTextDatum(TL_DATUM);

  // header
  tft.setTextColor(C_DIM);
  tft.setTextFont(1);
  tft.drawString("OWN", 4, TITLE_H + 1);
  tft.drawString("ITEM", 52, TITLE_H + 1);
  tft.drawString("PRICE", W - 34, TITLE_H + 1);

  for (int i = 0; i < dw::NUM_DRUGS; i++) {
    int y = TABLE_Y + i * ROW_H;
    if (i & 1) tft.fillRect(0, y, W, ROW_H - 1, C_ROW_ALT);
    tft.setTextColor(TFT_WHITE);
    tft.setTextFont(2);
    tft.setTextDatum(TR_DATUM);
    char q[8];
    snprintf(q, sizeof q, "%d", s.qty[i]);
    tft.drawString(q, 42, y + 2);
    tft.setTextDatum(TL_DATUM);
    tft.drawString(dw::Game::drugName(i), 52, y + 2);
    if (s.price[i] > 0) {
      char p[12];
      snprintf(p, sizeof p, "$%d", (int)s.price[i]);
      tft.setTextColor(TFT_GREENYELLOW);
      tft.setTextDatum(TR_DATUM);
      tft.drawString(p, W - 6, y + 2);
      tft.setTextDatum(TL_DATUM);
    } else {
      tft.setTextColor(C_DIM);
      tft.drawString("None", 246, y + 2);
    }
    addBtn(0, y, 48, ROW_H - 1, nullptr, ID_ROW_BASE + i);
    addBtn(200, y, 120, ROW_H - 1, nullptr, ID_PRICE_BASE + i);
  }

  // stats
  tft.fillRect(0, STATS_Y, W, BTN_Y - STATS_Y - 1, 0x0841);  // very dark blue
  char money[24], stats[80];
  char c[16], d[16], b[16];
  dw::Game::formatMoney(s.cash, c, sizeof c);
  dw::Game::formatMoney(s.debt, d, sizeof d);
  dw::Game::formatMoney(s.savings, b, sizeof b);
  if (s.gun == 2) strcpy(money, "SG ");
  else if (s.gun == 1) strcpy(money, "G ");
  else money[0] = 0;
  snprintf(stats, sizeof stats, "%sC:%s D:%s B:%s P:%d/%d", money, c, d, b, (int)s.coatUsed,
           (int)s.coat);
  tft.setTextColor(TFT_LIGHTGREY);
  tft.setTextFont(1);
  tft.drawString(stats, 4, STATS_Y + 4);

  addBtn(0, BTN_Y, 106, 24, "Sell", ID_SELL);
  addBtn(107, BTN_Y, 106, 24, "Jet", ID_JET);
  addBtn(214, BTN_Y, 106, 24, "Buy", ID_BUY);
  drawBtns();
}

// ---- jet form ----

static void drawJet() {
  const dw::State& s = game->state();
  tft.fillScreen(C_BG);
  resetBtns();
  drawTitleBar("Where to, dude?", false);
  const int bw = 152, bh = 42;
  for (int i = 0; i < dw::NUM_LOCS; i++) {
    int r = i / 2, c = i % 2;
    addBtn(c * (bw + 4) + 3, TITLE_H + 8 + r * (bh + 6), bw, bh, dw::Game::locationLabel(i),
           ID_LOC_BASE + i, i != s.location);
  }
  if (game->hasLocation())
    addBtn((W - 120) / 2, H - 30, 120, 26, "Cancel", ID_CANCEL);
  drawBtns();
}

// ---- high scores ----

static void drawScoreRow(int i, int y) {
  char name[24];
  game->hsName(i, name, sizeof name);
  tft.setTextColor(TFT_WHITE);
  tft.setTextFont(2);
  tft.drawString(name, 10, y);
  char score[20];
  snprintf(score, sizeof score, "$%d", dw::dtoi(game->hsScore(i)));
  tft.setTextColor(TFT_YELLOW);
  tft.setTextDatum(TR_DATUM);
  tft.drawString(score, W - 10, y);
  tft.setTextDatum(TL_DATUM);
}

static void drawHighScores(const char* title) {
  tft.fillScreen(C_BG);
  resetBtns();
  drawTitleBar(title, false);
  bool any = false;
  for (int i = 0, y = TITLE_H + 10; i < dw::HS_RECORDS; i++) {
    if (game->hsScore(i) < 1) continue;
    any = true;
    drawScoreRow(i, y);
    y += 22;
  }
  if (!any) {
    tft.setTextColor(C_DIM);
    tft.setTextFont(2);
    tft.drawString("There are no high scores.", 20, TITLE_H + 20);
  }
  addBtn((W - 120) / 2, H - 34, 120, 28, "Ok", ID_BACK);
  drawBtns();
}

// ---- game over ----

static void drawGameOver() {
  const dw::State& s = game->state();
  tft.fillScreen(C_BG);
  resetBtns();
  drawTitleBar("Game Over", false);
  char cash[24], final[40];
  dw::Game::formatMoney(s.cash, cash, sizeof cash);
  snprintf(final, sizeof final, "Final Cash: $%s", cash);
  tft.setTextColor(TFT_YELLOW);
  tft.setTextFont(2);
  tft.drawString(final, 10, TITLE_H + 6);
  const char *l1, *l2;
  if (s.cops == -1) { l1 = "You're dead."; l2 = "Congratulations."; }
  else if (s.cash < 0) { l1 = "The Loan Shark's thugs broke your"; l2 = "legs."; }
  else if (s.cash >= 1e12) { l1 = "You retired filthy rich in the"; l2 = "Carribbean."; }
  else if (s.cash >= 1e9) { l1 = "You retired a billionaire in the"; l2 = "Carribbean."; }
  else if (s.cash >= 1e6) { l1 = "You retired a millionaire in the"; l2 = "Carribbean."; }
  else if (s.cash > 2000) { l1 = "Congratulations!"; l2 = "You didn't do half bad."; }
  else { l1 = "You didn't make any money!"; l2 = "Better luck next time."; }
  tft.setTextColor(TFT_WHITE);
  tft.drawString(l1, 10, TITLE_H + 30);
  tft.drawString(l2, 10, TITLE_H + 48);
  tft.setTextColor(TFT_CYAN);
  tft.drawString("High Scores", 100, TITLE_H + 70);
  for (int i = 0, y = TITLE_H + 92; i < dw::HS_RECORDS; i++) {
    if (game->hsScore(i) < 1) continue;
    drawScoreRow(i, y);
    y += 20;
  }
  addBtn(60, H - 30, 200, 26, "Start New Game", ID_START);
  drawBtns();
}

// ---- menu / about ----

static void drawMenu() {
  tft.fillScreen(C_BG);
  resetBtns();
  drawTitleBar("Menu", false);
  const int bw = 220, bh = 30;
  addBtn((W - bw) / 2, TITLE_H + 10, bw, bh, "New Game", ID_NEWGAME);
  addBtn((W - bw) / 2, TITLE_H + 10 + (bh + 6), bw, bh, "High Scores", ID_SCORES);
  addBtn((W - bw) / 2, TITLE_H + 10 + 2 * (bh + 6), bw, bh, "Verify Scores", ID_VERIFY);
  addBtn((W - bw) / 2, TITLE_H + 10 + 3 * (bh + 6), bw, bh, "About", ID_ABOUT);
  addBtn((W - bw) / 2, TITLE_H + 10 + 4 * (bh + 6), bw, bh, "Back", ID_BACK);
  drawBtns();
}

static void drawAbout() {
  tft.fillScreen(C_BG);
  resetBtns();
  drawTitleBar("About", false);
  tft.setTextColor(TFT_WHITE);
  tft.setTextFont(2);
  tft.drawString("DopeWars 2.4.6", 10, TITLE_H + 8);
  tft.setTextColor(C_DIM);
  tft.setTextFont(1);
  tft.drawString("Palm OS original: Matthew Lee / Michael Hallett", 10, TITLE_H + 30);
  tft.drawString("Concept: Drug Wars by John E. Dell", 10, TITLE_H + 42);
  tft.drawString("Web port: Jeff Ulicny", 10, TITLE_H + 54);
  tft.drawString("ESP32 CYD port: this repository", 10, TITLE_H + 66);
  tft.drawString("DopeWarsSupport@gmail.com", 10, TITLE_H + 86);
  addBtn((W - 120) / 2, H - 34, 120, 28, "Ok", ID_BACK);
  drawBtns();
}

// ---- intro ----

static void drawIntro() {
  tft.fillScreen(C_BG);
  resetBtns();
  tft.setTextColor(TFT_GREENYELLOW);
  tft.setTextFont(4);
  tft.setTextDatum(MC_DATUM);
  tft.drawString("DopeWars", W / 2, 60);
  tft.setTextColor(TFT_WHITE);
  tft.setTextFont(2);
  tft.drawString("Version 2.4.6", W / 2, 100);
  tft.setTextColor(C_DIM);
  tft.setTextFont(1);
  tft.drawString("Palm OS remake - ESP32 CYD port", W / 2, 122);
  tft.setTextDatum(TL_DATUM);
  addBtn((W - 160) / 2, H - 60, 160, 36, "Start Game", ID_START);
  drawBtns();
}

// ---------------------------------------------------------------- UI adapter

class CydUI : public dw::UI {
 public:
  int alert(const dw::Alert& a, const char* p1 = "", const char* p2 = "",
            const char* p3 = "") override {
    return showAlert(a, p1, p2, p3);
  }
  int amountDialog(const char* title, const char* prompt, bool hasMax, double maxVal, bool has000,
                   double& outValue) override {
    return ::amountDialog(title, prompt, hasMax, maxVal, has000, outValue);
  }
  bool textDialog(const char* title, const char* prompt, char* out, int maxLen) override {
    return ::textDialog(title, prompt, out, maxLen);
  }
  void drawMain() override { ::drawMain(); }
};

// ---------------------------------------------------------------- flow

static enum Form { F_INTRO, F_JET, F_MAIN, F_GAMEOVER, F_SCORES, F_ABOUT, F_MENU } form;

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
  else if (id == ID_MENU) { form = F_MENU; drawMenu(); }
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

static void handleMenuTouch(int id) {
  switch (id) {
    case ID_NONE: return;
    case ID_BACK: showMain(); break;
    case ID_NEWGAME:
      if (alert(9109) == 1) { game->startNewGame(); showJet(); }
      else drawMenu();
      break;
    case ID_SCORES:
      form = F_SCORES;
      drawHighScores("High Scores");
      break;
    case ID_VERIFY: drawMenu(); verifyScores(); break;
    case ID_ABOUT: form = F_ABOUT; drawAbout(); break;
  }
}

// ---------------------------------------------------------------- setup/loop

void setup() {
  pinMode(TFT_BL, OUTPUT);
  digitalWrite(TFT_BL, HIGH);
  tft.init();
  tft.setRotation(1);
  tft.fillScreen(C_BG);
  SPI.begin(TOUCH_CLK_PIN, TOUCH_MISO_PIN, TOUCH_MOSI_PIN, TOUCH_CS_PIN);
  touch.begin();
  touch.setRotation(1);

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
  uint16_t x, y;
  if (!getTouchPt(x, y)) {
    delay(10);
    return;
  }
  waitRelease();
  int id = ID_NONE;
  for (int i = 0; i < nBtns; i++) {
    const Btn& b = btns[i];
    if (x >= b.x && x < b.x + b.w && y >= b.y && y < b.y + b.h) {
      if (b.enabled) id = b.id;
      break;
    }
  }
  if (id == ID_NONE) return;
  switch (form) {
    case F_INTRO:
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
    case F_MENU: handleMenuTouch(id); break;
  }
}
