// DopeWars 2.4.6 game logic, ported from the JS port (web/game.js) of the Palm OS
// 68k code. Platform-agnostic C++: no Arduino types, so it can be unit-tested on
// the host and shipped unchanged in ESP32 firmware.
//
// The JS port is async/Promise-based because Palm OS modal dialogs run nested
// event loops. Here the UI interface is called synchronously and blocks until
// the user answers, which is the natural model on an ESP32.
#pragma once
#include <stdint.h>
#include <stddef.h>

namespace dw {

constexpr int NUM_DRUGS = 8;
constexpr int NUM_LOCS = 6;
constexpr int BRONX = 0;
constexpr int HS_RECORDS = 5;
constexpr int HS_REC_SIZE = 28;   // 20-byte name + 8-byte double score
constexpr int HS_SIZE = HS_RECORDS * HS_REC_SIZE;
constexpr int COAT_START = 100;

struct Alert {
  int id;
  const char* title;
  const char* message;              // may contain ^1 ^2 ^3 and \n
  const char* buttons[3];
  uint8_t nButtons;
};

// Amount dialog buttons, in this order: Ok, [Max], ["000"], Cancel.
enum AmountResult { AMT_OK = 0, AMT_MAX = 1, AMT_CANCEL = -1 };

class UI {
 public:
  virtual ~UI() {}
  // Returns the 0-based index of the pressed button.
  virtual int alert(const Alert& a, const char* p1 = "", const char* p2 = "",
                    const char* p3 = "") = 0;
  // Palm-style amount dialog. question (may be "") is drawn next to the field;
  // maxLabel ("", "Max", "Max Amount", "Entire Debt") enables the max button;
  // has000 adds the "\"000\"" button.
  virtual int amountDialog(const char* title, const char* prompt, const char* question,
                           const char* maxLabel, double maxVal, bool has000,
                           double& outValue) = 0;
  // On-screen text entry. Returns false if cancelled.
  virtual bool textDialog(const char* title, const char* prompt, char* out,
                          int maxLen) = 0;
  virtual void drawMain() = 0;
};

class Store {
 public:
  virtual ~Store() {}
  virtual bool loadPrefs(void* blob, size_t cap) = 0;
  virtual void savePrefs(const void* blob, size_t len) = 0;
  virtual void loadHS(uint8_t* hs) = 0;    // writes HS_SIZE bytes
  virtual void saveHS(const uint8_t* hs) = 0;
};

struct State {
  int16_t qty[NUM_DRUGS];
  int32_t price[NUM_DRUGS];
  double cash, debt, savings;
  int16_t coat, gun, coatUsed, location, days, cops;
  int16_t cheated, reminder, travelled;
  char locName[16];
};

class Game {
 public:
  Game(UI& ui, Store& store) : _ui(ui), _store(store) {}

  void begin();                       // load prefs, or init a fresh game
  void persist();                     // write prefs + HS
  void startNewGame();                // initGame + fresh prices
  void seedRandom(uint32_t s) { _seed = s ? s : 1u; }
  int rngNext() { return rand(); }    // exposed for host tests

  // Called when the main form opens. Draws the form; if a journey was made,
  // rolls fresh prices and runs DoTravel. Returns false once the game is over.
  bool arrivedMain();

  // Jet form. Returns true if the selection starts a journey.
  bool selectLocation(int idx);
  bool hasLocation() const { return _st.location >= 0; }

  void buyDrug(int i);
  void sellDrug(int i);
  void visitShark();
  void visitBank();

  bool gameOver() const { return _gameOver; }
  const State& state() const { return _st; }

  // High score table (140 bytes: 5 x [20-byte name][double score]).
  void initHighScores();
  double hsScore(int i) const;
  const char* hsName(int i, char* buf, size_t cap) const;
  bool qualifiesForHighScore() const { return _st.cash >= hsScore(HS_RECORDS - 1) && !_st.cheated; }
  void insertScore(const char* name, double score);
  void makeScoreVerificationCode(int i, char* out, size_t cap) const;

  // Number formatting, ported from DoubleToString @4224 / formatMoney.
  static void doubleToString(double x, int decimals, char* out, size_t cap);
  static void formatMoney(double v, char* out, size_t cap);

  static const char* drugName(int i) { return DRUG_NAMES[i]; }
  static const char* locationLabel(int i) { return LOC_NAMES[i]; }
  static int32_t basePrice(int drug) { return PRICE_BASE[drug]; }

  static constexpr const char* DRUG_NAMES[NUM_DRUGS] = {
      "Acid", "Cocaine", "Ecstasy", "PCP", "Heroin", "Weed", "Shrooms", "Speed"};
  static constexpr const char* LOC_NAMES[NUM_LOCS] = {
      "Bronx", "Ghetto", "Central Park", "Manhattan", "Coney Island", "Brooklyn"};
  static constexpr int32_t PRICE_BASE[NUM_DRUGS] = {1000, 15000, 10, 1000, 5000, 300, 600, 70};
  static constexpr int32_t PRICE_RANGE[NUM_DRUGS] = {3500, 15000, 50, 2500, 9000, 600, 750, 180};


 private:
  void makeDrugPrices(int remove);
  void finishGame();
  void doTravel();                    // may end the game
  void fuzzEncounter();
  void doRandomStuff();
  void negotiateBuy(int i);
  void negotiateSell(int i);
  void gameOverSequence();
  int  alert(int id, const char* p1 = "", const char* p2 = "", const char* p3 = "");


  UI& _ui;
  Store& _store;
  State _st{};
  bool _gameOver = false;
  bool _borrowed = false;             // one loan per day
  uint8_t _hs[HS_SIZE] = {0};
  uint32_t _seed = 1;
  char _scratch[160] = {0};

  // Palm OS SysRandom: seed = seed * 0x015a4e35 + 1, return (seed >> 16) & 0x7fff.
  int rand() { _seed = _seed * 0x015a4e35u + 1u; return (int)((_seed >> 16) & 0x7fff); }
  int rmod(int n) { return rand() % n; }  // SysRandom is never negative

  friend class GameTestPeer;          // host tests
};

// JS helpers, ported exactly.
inline int16_t i16(int32_t v) { return (int16_t)(v & 0xffff); }
inline int32_t imul(int32_t a, int32_t b) { return (int32_t)((uint32_t)a * (uint32_t)b); }
inline int32_t dtoi(double x) {
  if (x >= 2147483648.0) return 2147483647;
  if (x <= -2147483649.0) return -2147483648;
  return (int32_t)x;
}

}  // namespace dw
