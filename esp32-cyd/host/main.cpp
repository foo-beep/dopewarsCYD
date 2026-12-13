// Host-side checks for the CYD port. Compiles the exact firmware game logic
// (src/game.cpp) with a scripted UI so the port can be validated without
// hardware:
//
//   g++ -std=c++17 -I../src ../src/game.cpp main.cpp -o hosttest && ./hosttest
//
// 1. Deterministic parity checks against the JS original (SysRandom,
//    DoubleToString, formatMoney, MakeScoreVerificationCode). The expected
//    values were produced by running the verbatim JS functions in node.
// 2. A seeded bot that plays 300 full games, asserting state invariants.
#include "../src/game.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <cmath>
#include <random>

using namespace dw;

// ------------------------------------------------------------------ mocks

struct NullUI : public UI {
  int alert(const Alert&, const char* = "", const char* = "", const char* = "") override { return 0; }
  int amountDialog(const char*, const char*, const char*, const char*, double, bool, double&) override { return AMT_CANCEL; }
  bool textDialog(const char*, const char*, char*, int) override { return false; }
  void drawMain() override {}
};

struct NullStore : public Store {
  bool loadPrefs(void*, size_t) override { return false; }
  void savePrefs(const void*, size_t) override {}
  void loadHS(uint8_t* hs) override { memset(hs, 0, HS_SIZE); }
  void saveHS(const uint8_t*) override {}
};

struct MockUI : public UI {
  std::mt19937 rng{12345};

  int alert(const Alert& a, const char* = "", const char* = "", const char* = "") override {
    return std::uniform_int_distribution<int>(0, (int)a.nButtons - 1)(rng);
  }
  int amountDialog(const char*, const char*, const char*, const char*, double maxVal, bool,
                   double& out) override {
    int roll = std::uniform_int_distribution<int>(0, 3)(rng);
    if (roll == 0) return AMT_CANCEL;
    if (roll == 1) return AMT_MAX;
    out = maxVal * std::uniform_real_distribution<double>(0.0, 1.0)(rng);
    return AMT_OK;
  }
  bool textDialog(const char*, const char*, char* out, int) override {
    snprintf(out, 21, "Bot");
    return true;
  }
  void drawMain() override {}
};

// ------------------------------------------------------------------ checks

static int g_failures = 0;
#define CHECK(cond, ...)            \
  do {                              \
    if (!(cond)) {                  \
      g_failures++;                 \
      printf("FAIL: " __VA_ARGS__); \
      printf("\n");                 \
    }                               \
  } while (0)

static void testRng() {
  NullUI ui;
  NullStore store;
  Game g(ui, store);
  g.seedRandom(12345);
  const int expect[] = {15301, 24996, 10921, 23577, 19316, 10386, 21959, 16484, 32360, 16814};
  for (int i = 0; i < 10; i++) {
    int got = g.rngNext();
    CHECK(got == expect[i], "rng[%d] got %d want %d", i, got, expect[i]);
  }
}

static void testFormatting() {
  struct Case { double v; int d; const char* want; };
  static const Case dts[] = {
      {0, 0, "0"},          {2000, 0, "2000"},       {1234.567, 2, "1234.56"},
      {1234.567, 0, "1234"},{1e6, 2, "1000000."},    {3.14159, 3, "3.141"},
      {999999999, 0, "999999999"},                   {123456789012.0, 2, "123456789012."},
      {0.5, 3, ".5"},       {1e12, 0, "1000000000000"}, {42, 4, "42."},
      {1e15, 2, "1000000000000000."},
  };
  for (const Case& c : dts) {
    char got[64];
    Game::doubleToString(c.v, c.d, got, sizeof got);
    CHECK(strcmp(got, c.want) == 0, "doubleToString(%g,%d) got '%s' want '%s'", c.v, c.d, got, c.want);
  }
  struct MCase { double v; const char* want; };
  static const MCase fm[] = {
      {0, "0"}, {2000, "2000"}, {5500, "5500"}, {1234567.89, "1234567"},
      {2.5e8, "250. M"}, {3.7e10, "37. B"}, {9.9e13, "99. T"}, {1.2e17, "120. Q"},
      {-5, ""},
  };
  for (const MCase& c : fm) {
    char got[64];
    Game::formatMoney(c.v, got, sizeof got);
    CHECK(strcmp(got, c.want) == 0, "formatMoney(%g) got '%s' want '%s'", c.v, got, c.want);
  }
}

static void testScoreCode() {
  NullUI ui;
  NullStore store;
  Game g(ui, store);
  g.seedRandom(7);
  g.initHighScores();
  g.insertScore("HELLO", 123456.0);
  g.insertScore("Bot", 987.5);
  char code[16], name[24];
  g.makeScoreVerificationCode(0, code, sizeof code);
  CHECK(strcmp(code, "EIHEPKJJ") == 0, "code[0] got %s want EIHEPKJJ", code);
  g.makeScoreVerificationCode(1, code, sizeof code);
  CHECK(strcmp(code, "EOHMJIHL") == 0, "code[1] got %s want EOHMJIHL", code);
  CHECK(strcmp(g.hsName(0, name, sizeof name), "HELLO") == 0, "hsName(0) got %s", name);
  CHECK(g.hsScore(0) == 123456.0 && g.hsScore(1) == 987.5, "hs scores wrong");
}

static void testSim() {
  int finished = 0, inserted = 0;
  static double finalCash[300];
  for (int game = 0; game < 300; game++) {
    MockUI ui;
    ui.rng.seed(1000 + game);
    NullStore store;
    Game g(ui, store);
    g.seedRandom(ui.rng());
    g.startNewGame();
    const State& s = g.state();
    int guard = 0;
    for (;;) {
      CHECK(s.coatUsed <= s.coat, "coat overflow");
      int loc = std::uniform_int_distribution<int>(0, NUM_LOCS - 1)(ui.rng);
      g.selectLocation(loc);
      if (!g.arrivedMain()) break;
      if (s.location == BRONX && std::uniform_int_distribution<int>(0, 9)(ui.rng) == 0) g.visitShark();
      if (s.location == BRONX && std::uniform_int_distribution<int>(0, 9)(ui.rng) == 0) g.visitBank();
      int d = std::uniform_int_distribution<int>(0, NUM_DRUGS - 1)(ui.rng);
      if (std::uniform_int_distribution<int>(0, 1)(ui.rng)) g.buyDrug(d);
      else g.sellDrug(d);
      if (g.gameOver()) break;
      if (++guard > 400) { CHECK(false, "game %d did not finish", game); break; }
    }
    if (g.gameOver()) finished++;
    CHECK(!std::isnan(s.cash), "cash is NaN");
    CHECK(s.cash > -1e12, "implausible cash %f", s.cash);
    for (int i = 0; i < NUM_DRUGS; i++) CHECK(s.qty[i] >= 0, "negative qty");
    finalCash[game] = s.cash;
    if (g.qualifiesForHighScore()) {
      g.insertScore("Bot", s.cash);
      inserted++;
    }
  }
  printf("sim: %d/300 games reached game over, %d high score inserts\n", finished, inserted);
  CHECK(finished >= 290, "too few games finished");

  NullUI ui;
  NullStore store;
  Game g2(ui, store);
  g2.initHighScores();
  for (int i = 0; i < 300; i++) g2.insertScore("Bot", finalCash[i]);
  for (int i = 0; i + 1 < HS_RECORDS; i++)
    CHECK(g2.hsScore(i) >= g2.hsScore(i + 1), "high scores not sorted");
  printf("top score: %f\n", g2.hsScore(0));
}

int main() {
  testRng();
  testFormatting();
  testScoreCode();
  testSim();
  printf(g_failures ? "FAILURES: %d\n" : "ALL CHECKS PASSED (%d failures)\n", g_failures);
  return g_failures ? 1 : 0;
}
