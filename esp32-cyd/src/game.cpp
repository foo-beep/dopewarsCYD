#include "game.h"
#include "alerts.h"
#include <stdio.h>
#include <string.h>
#include <math.h>
#include <algorithm>

namespace dw {

constexpr const char* Game::DRUG_NAMES[NUM_DRUGS];
constexpr const char* Game::LOC_NAMES[NUM_LOCS];
constexpr int32_t Game::PRICE_BASE[NUM_DRUGS];
constexpr int32_t Game::PRICE_RANGE[NUM_DRUGS];

// ---------------------------------------------------------------- persistence

// Pref blob layout saved through Store (version 4, CYD port).
struct PrefsBlob {
  uint32_t version;
  State st;
};

void Game::persist() {
  PrefsBlob p{};
  p.version = 4;
  p.st = _st;
  _store.savePrefs(&p, sizeof p);
  _store.saveHS(_hs);
}

void Game::begin() {
  seedRandom(0x1234abcd);  // replaced by the firmware with a hw entropy seed
  PrefsBlob p{};
  bool have = _store.loadPrefs(&p, sizeof p) && p.version == 4;
  if (have) {
    _st = p.st;
    _store.loadHS(_hs);
  } else {
    initHighScores();
    startNewGame();
    return;
  }
  _gameOver = false;
  _borrowed = false;
}

void Game::initHighScores() {
  memset(_hs, 0, HS_SIZE);
  for (int i = 0; i < HS_RECORDS; i++) _hs[i * HS_REC_SIZE] = ' ';
}

double Game::hsScore(int i) const {
  double v;
  memcpy(&v, _hs + i * HS_REC_SIZE + 20, 8);
  return v;
}

const char* Game::hsName(int i, char* buf, size_t cap) const {
  size_t k = 0;
  const uint8_t* p = _hs + i * HS_REC_SIZE;
  while (k < cap - 1 && k < 20 && p[k]) {
    buf[k] = (char)p[k];
    k++;
  }
  buf[k] = 0;
  return buf;
}

// InsertScore @0780
void Game::insertScore(const char* name, double score) {
  for (int i = 0; i < HS_RECORDS; i++) {
    if (score >= hsScore(i)) {
      for (int j = HS_RECORDS - 1; j > i; j--) {
        memcpy(_hs + j * HS_REC_SIZE + 20, _hs + (j - 1) * HS_REC_SIZE + 20, 8);
        memcpy(_hs + j * HS_REC_SIZE, _hs + (j - 1) * HS_REC_SIZE, 20);
      }
      memcpy(_hs + i * HS_REC_SIZE + 20, &score, 8);
      memset(_hs + i * HS_REC_SIZE, 0, 20);
      for (int k = 0; k < 20 && name[k]; k++) _hs[i * HS_REC_SIZE + k] = (uint8_t)name[k];
      return;
    }
  }
}

// MakeScoreVerificationCode @04d4
void Game::makeScoreVerificationCode(int i, char* out, size_t cap) const {
  char num[16];
  snprintf(num, sizeof num, "%d", (int)dtoi(hsScore(i)));
  char name[21];
  hsName(i, name, sizeof name);
  uint8_t buf[40];
  memset(buf, 0, sizeof buf);
  size_t len = 0;
  for (const char* s = num; *s && len < 40; s++) buf[len++] = (uint8_t)*s;
  for (const char* s = name; *s && len < 40; s++) buf[len++] = (uint8_t)*s;
  for (size_t k = len; k <= 39; k++) buf[k] = (uint8_t)(k % 242);
  buf[39] = 0;
  int a = 0, b = 14, d = 0;
  do {
    uint8_t t = buf[a]; buf[a] = buf[b]; buf[b] = t;
    d += 0x53; a = (a + d) % 20;
    d += 0x57; b = (b + d) % 20;
    d -= 0xa9;
  } while (d <= 39);
  static const uint8_t K[8] = {0xf2, 0xe6, 0x9a, 0x53, 0xaa, 0xf4, 0x21, 0xd4};
  for (int k = 0; k <= 39; k++) buf[k] = (uint8_t)(buf[k] + K[k % 8]);
  snprintf(out, cap, "%c%c%c%c%c%c%c%c", (buf[0] & 0x0f) + 0x41, (buf[1] & 0x0f) + 0x41,
           (buf[2] & 0x0f) + 0x41, (buf[3] & 0x0f) + 0x41, (buf[4] & 0x0f) + 0x41,
           (buf[5] & 0x0f) + 0x41, (buf[6] & 0x0f) + 0x41, (buf[7] & 0x0f) + 0x41);
}

// ---------------------------------------------------------------- formatting

// DoubleToString @4224: truncating, at most 17 integer digits.
// Faithful port, including the quirk that negative values with decimals>0
// produce garbage bytes and decimals==0 returns "" (unreachable in practice:
// formatMoney only passes positive values).
void Game::doubleToString(double x, int decimals, char* out, size_t cap) {
  if (x == 0) { snprintf(out, cap, "0"); return; }
  double ip = trunc(x);
  double frac = x - ip;
  char rev[24];
  int rl = 0;
  int n = 0;
  while (ip >= 1 && n <= 16) {
    double q = trunc(ip / 10);
    int d = dtoi(ip - q * 10);
    rev[rl++] = (char)(0x30 + d);
    n++;
    ip = q;
  }
  char s[64];
  size_t sl = 0;
  for (int i = rl - 1; i >= 0; i--) s[sl++] = rev[i];
  if (decimals > 0) {
    s[sl++] = '.';
    int k = 0;
    do {
      k++;
      if (!(frac > 1e-15)) break;
      frac *= 10;
      int digit = (int)trunc(frac);
      s[sl++] = (char)(0x30 + (digit & 0xff));
      frac -= digit;
    } while (k < decimals);
  }
  s[sl] = 0;
  snprintf(out, cap, "%s", s);
}

// The money block inside ProcessForm (main form, @1732...)
void Game::formatMoney(double x, char* out, size_t cap) {
  auto scaled = [cap](double v, const char* suffix, bool allowFour, char* o) {
    char num[48];
    doubleToString(v, v > 1000 ? 2 : (v > 100 || !allowFour) ? 3 : 4, num, sizeof num);
    snprintf(o, cap, "%s %s", num, suffix);
  };
  if (x > 1e16) return scaled(x / 1e15, "Q", true, out);
  if (x > 1e13) return scaled(x / 1e12, "T", true, out);
  if (x > 1e10) return scaled(x / 1e9, "B", true, out);
  if (x > 1e8) return scaled(x / 1e6, "M", false, out);
  doubleToString(x, 0, out, cap);
}

// ---------------------------------------------------------------- game flow

// makeDrugPrices @0b2e
void Game::makeDrugPrices(int remove) {
  for (int i = 0; i < NUM_DRUGS; i++)
    _st.price[i] = PRICE_BASE[i] + rmod(PRICE_RANGE[i]);
  for (int n = remove; n > 0; n--) _st.price[rand() & 7] = 0;
}

// initGame @0ee4
void Game::startNewGame() {
  memset(&_st, 0, sizeof _st);
  _st.cash = 2000;
  _st.debt = 5500;
  _st.savings = 0;
  _st.coat = COAT_START;
  _st.gun = 0;
  _st.coatUsed = 0;
  _st.location = -1;  // the JS port stores the Palm control id; 0 meant "unset"
  _st.days = 31;
  _st.cops = 3;
  _st.cheated = 0;
  strcpy(_st.locName, "No Name");
  makeDrugPrices(3);
  _st.travelled = 0;
  _st.reminder = 0;
  _gameOver = false;
  _borrowed = false;
  persist();
}

// finishGame @10e8: liquidate everything at fresh prices
void Game::finishGame() {
  makeDrugPrices(0);
  _st.cash = _st.cash + (_st.savings - _st.debt);
  _st.savings = 0;
  _st.debt = _st.savings;
  for (int i = 0; i < NUM_DRUGS; i++) {
    _st.cash = _st.cash + imul(_st.qty[i], _st.price[i]);
    _st.qty[i] = 0;
  }
}

int Game::alert(int id, const char* p1, const char* p2, const char* p3) {
  const Alert* a = alerts::find(id);
  return a ? _ui.alert(*a, p1, p2, p3) : 0;
}

// openForm: draw, then if a journey was made roll prices and run DoTravel.
bool Game::arrivedMain() {
  if (_gameOver) return false;
  if (_st.travelled) makeDrugPrices(3);
  _ui.drawMain();
  if (_st.travelled) {
    doTravel();
    persist();
    if (_gameOver) return false;
  }
  return true;
}

// getLocationName @292e
bool Game::selectLocation(int idx) {
  if (idx == _st.location) return false;
  snprintf(_st.locName, sizeof _st.locName, "%s", LOC_NAMES[idx]);
  _st.location = (int16_t)idx;
  _st.travelled = 1;
  return true;
}

// NegotiateBuy @2446
void Game::negotiateBuy(int i) {
  char title[32], prompt[96], affordTxt[24];
  snprintf(title, sizeof title, "Buy %s", DRUG_NAMES[i]);
  int afford = dtoi(_st.cash / _st.price[i]);
  if (afford <= 999) snprintf(affordTxt, sizeof affordTxt, "%d.", afford);
  else strcpy(affordTxt, "a lot.");
  snprintf(prompt, sizeof prompt, "At $%d each, you can afford %s",
           (int)_st.price[i], affordTxt);
  for (;;) {
    double v;
    int btn = _ui.amountDialog(title, prompt, "How many do you want to buy?", "Max", afford, false, v);
    if (btn == AMT_CANCEL) return;
    int n = btn == AMT_MAX ? afford : dtoi(v);
    if (imul(n, _st.price[i]) > _st.cash) {
      alert(9009);
      continue;
    }
    if (_st.coat < _st.coatUsed + n) n = _st.coat - _st.coatUsed;  // silently capped to free space
    _st.cash = _st.cash - imul(n, _st.price[i]);
    _st.qty[i] = i16((int32_t)(_st.qty[i] + n));
    return;
  }
}

// NegotiateSell @26da
void Game::negotiateSell(int i) {
  char title[32], prompt[96];
  snprintf(title, sizeof title, "Sell %s", DRUG_NAMES[i]);
  snprintf(prompt, sizeof prompt, "You can sell up to %d at $%d each.",
           (int)_st.qty[i], (int)_st.price[i]);
  int have = _st.qty[i];
  for (;;) {
    double v;
    int btn = _ui.amountDialog(title, prompt, "How many do you want to sell?", "Max", have, false, v);
    if (btn == AMT_CANCEL) return;
    int n = btn == AMT_MAX ? have : dtoi(v);
    if (_st.qty[i] - n < 0) {
      alert(9008);
      continue;
    }
    _st.cash = _st.cash + imul(n, _st.price[i]);
    _st.qty[i] = i16((int32_t)(_st.qty[i] - n));
    return;
  }
}

// BuyDrugs @28a8
void Game::buyDrug(int i) {
  if (_st.price[i] == 0) { alert(9003); return; }
  if (_st.price[i] > _st.cash) { alert(9005); return; }
  if (_st.coatUsed + 1 > _st.coat) { alert(9007); return; }
  negotiateBuy(i);
  persist();
}

// SellDrugs @2992
void Game::sellDrug(int i) {
  if (!(_st.qty[i] > 0)) { alert(9006); return; }
  if (_st.price[i] == 0) { alert(9004); return; }
  negotiateSell(i);
  persist();
}

// Loan Shark @2a2c
void Game::visitShark() {
  int borrowed = 0;
  int choice;
  do {
    choice = alert(9105);
    if (choice == 1) {
      // repay
      if (_st.debt < 1) { alert(9012); continue; }
      double v = 0;
      for (;;) {
        double val;
        int btn = _ui.amountDialog("Enter Amount", "How much would you like to repay?", "",
                                   "Entire Debt", _st.debt, true, val);
        if (btn == AMT_CANCEL) { v = 0; }
        else if (btn == AMT_MAX) {
          if (_st.cash < _st.debt) { alert(9009); continue; }
          v = _st.debt;
        }
        else if (btn == AMT_OK) {
          v = val;
          if (v < 0) continue;
          if (_st.cash - v < 0) { alert(9009); continue; }
          if (_st.debt - v < 0) { alert(9010); continue; }
          break;
        }
        break;
      }
      _st.debt = _st.debt - v;
      _st.cash = _st.cash - v;
      _ui.drawMain();
    } else if (choice == 2) {
      // borrow
      if (borrowed == 1) { alert(9016); continue; }
      double max = _st.cash * 30;
      if (max < 5500) max = 5500;
      if (max > 1e9) max = 1e9;
      double v = 0;
      for (;;) {
        double val;
        int btn = _ui.amountDialog("Enter Amount", "How much would you like to borrow?", "",
                                   "Max Amount", max, true, val);
        if (btn == AMT_CANCEL) { v = 0; }
        else if (btn == AMT_MAX) { v = max; }
        else if (btn == AMT_OK) {
          v = val;
          if (v < 0) continue;
          if (v > max) {
            char num[16];
            snprintf(num, sizeof num, "%d", (int)dtoi(max));
            alert(9015, num, " ", " ");
            continue;
          }
        }
        break;
      }
      _st.debt = _st.debt + v;
      _st.cash = _st.cash + v;
      borrowed = 1;  // any way out of the dialog uses up today's loan
      _ui.drawMain();
    }
  } while (choice != 0);
  persist();
}

// Bank @2ecc
void Game::visitBank() {
  int choice;
  do {
    choice = alert(9104);
    if (choice != 1 && choice != 2) break;
    bool withdraw = choice == 1;
    double v = 0;
    for (;;) {
      double val;
      int btn = _ui.amountDialog("Enter Amount",
                                 withdraw ? "How much would you like to withdraw?"
                                          : "How much would you like to deposit?",
                                 "", "", 0, true, val);
      if (btn == AMT_CANCEL) { v = 0; }
      else if (btn == AMT_OK) {
        v = val;
        if (v < 0) continue;
        if (withdraw && _st.savings - v < 0) { alert(9011); continue; }
        if (!withdraw && v > _st.cash) { alert(9009); continue; }
      }
      break;
    }
    if (withdraw) { _st.savings = _st.savings - v; _st.cash = _st.cash + v; }
    else { _st.savings = _st.savings + v; _st.cash = _st.cash - v; }
    _ui.drawMain();
  } while (choice != 0);
  persist();
}

// police @32e4
void Game::fuzzEncounter() {
  int alertId = 9108;
  int outcome = 0;  // 0 still chasing, 1 over, 2 busted
  if (_st.cops <= 0) return;
  static const char* DEPUTIES[5] = {"", "and one of his deputies ", "and two of his deputies ",
                                    "and three of his deputies ", "and four of his deputies "};
  while (outcome == 0) {
    const char* s1 = "";
    const char* s2 = "is ";
    if (_st.cops >= 2 && _st.cops <= 5) {
      s1 = DEPUTIES[_st.cops - 1];
      s2 = "are ";
    }
    int btn = alert(alertId, s1, s2, "");
    if (btn == 0) {  // Run
      if (rmod(3) != 0) { outcome = 1; alert(9020); }
      else if (rmod(5) == 0) { outcome = 2; alert(9026); }
      else { outcome = 0; alertId = 9024; }
    } else if (btn == 1) {  // Fight
      if (_st.gun == 0) { alert(9014); continue; }
      if ((rand() & 3) == 0) {
        if (_st.gun == 2) {
          if (_st.cops <= 1) { alert(1004); _st.cops = 0; }
          else { alert(1003); _st.cops = i16(_st.cops - 2); }
        } else {
          alert(9022);
          _st.cops = i16(_st.cops - 1);
        }
        if (_st.cops <= 0) { outcome = 1; break; }
        alertId = 9024;
      } else {
        alert(9021);
        alertId = 9024;
      }
      // the cops shoot back
      if (rmod(5) == 0) {
        if (rmod(5) == 0) {
          alert(9023);
          _st.days = 0;
          _st.cops = -1;
          outcome = 1;
        } else {
          alert(9028);
          outcome = 2;
        }
      } else {
        alert(9025);
      }
    }
  }
  if (outcome == 2) {
    alert(9027);
    for (int i = 0; i < NUM_DRUGS; i++) _st.qty[i] = 0;
    _st.cash = _st.cash * 0.5;
    _ui.drawMain();
  }
}

// random events @3550
void Game::doRandomStuff() {
  int weedBust = 5;    // cleared when event 0 fires: then event 13 is skipped (sic)
  int ecstasyBust = 5; // set to 3 when event 3 fires: then event 14 is skipped (sic)
  for (int i = 0; i <= 16; i++) {
    const alerts::RandomEvent& e = alerts::EVENTS[i];
    if (rmod(e.odds) != 0) continue;
    if (weedBust == 0 && i == 13) continue;
    if (ecstasyBust == 3 && i == 14) continue;
    if (_st.price[e.drug] == 0) continue;
    alert(9200, e.msg, " ", " ");
    if (e.mul > 0) _st.price[e.drug] = imul(_st.price[e.drug], e.mul);
    if (e.div > 0) _st.price[e.drug] = (int32_t)trunc((double)_st.price[e.drug] / e.div);
    int freeQty = e.free;
    if (_st.coat < freeQty + _st.coatUsed) freeQty = _st.coat - _st.coatUsed;
    _st.qty[e.drug] = i16((int32_t)(_st.qty[e.drug] + freeQty));
    _ui.drawMain();
    if (i == 0) weedBust = 0;
    if (i == 3) ecstasyBust = 3;
  }
}

// DoTravel @3682
void Game::doTravel() {
  if (_st.days <= 30 || (_st.days <= 364 && _st.cheated != 0))
    _st.debt = _st.debt + _st.debt * 0.125;
  _st.savings = _st.savings + _st.savings * 0.0625;
  _st.days = i16(_st.days - 1);
  _ui.drawMain();
  if (rmod(7) == 0 && _st.days != 0 && _st.coatUsed != 0) fuzzEncounter();
  if (_st.days == 0) {
    finishGame();
    _st.travelled = 0;
    gameOverSequence();
    return;
  }
  if ((rand() & 7) == 0 && alert(9103) == 1) {
    if (_st.cash < 200) alert(9009);
    else { _st.cash = _st.cash - 200; _st.coat = i16(_st.coat + 40); _ui.drawMain(); }
  }
  if (_st.gun == 0 && rmod(5) == 0 && alert(9102) == 1) {
    if (_st.cash < 400) alert(9009);
    else { _st.cash = _st.cash - 400; _st.gun = 1; _ui.drawMain(); }
  }
  if (_st.gun == 1 && rmod(6) == 0 && alert(1001) == 1) {
    if (_st.cash < 800) alert(9009);
    else {
      _st.cash = _st.cash - 800;
      _st.gun = 2;
      _st.cops = i16(_st.cops + 2);
      alert(1002);
      _ui.drawMain();
    }
  }
  doRandomStuff();
  if (_st.debt > 100000) {
    if (_st.reminder == 2) { alert(1000); _st.reminder = 0; }
    else _st.reminder++;
  }
  if (_st.location == BRONX) {
    if (alert(9100) == 1) visitShark();
    if (alert(9101) == 1) visitBank();
  }
  _st.travelled = 0;
}

// finishGame + high score + game over form
void Game::gameOverSequence() {
  _gameOver = true;
  _st.travelled = 0;
  if (_st.cash >= hsScore(HS_RECORDS - 1) && _st.cheated == 0) {
    char name[24];
    strcpy(name, "-- No Name --");
    _ui.textDialog("New High Score",
                   "You have achieved a new high score!Enter your name:", name, 20);
    insertScore(name, _st.cash);
  }
  persist();
}

}  // namespace dw
