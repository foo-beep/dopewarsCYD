// Alert resources extracted from DopeWars2.4.6.prc (web/data.js). ^1 ^2 ^3 are
// the custom-alert parameter slots; the web port fills unused slots with " ".
#pragma once
#include "game.h"

namespace dw {
namespace alerts {

inline const Alert* find(int id) {
  switch (id) {
    case 1000:
    {
      static const Alert a1000 = {1000, "Not-So-Friendly-Reminder",
          "The Loan Shark's thugs reminded you that you owe a sizeable debt,and that you should settle it soon at the Loan Shark in the Bronx.",
          {"Ouch!"}, 1};
      return &a1000;
    }
    case 1001:
    {
      static const Alert a1001 = {1001, "Buy a ShotGun",
          "Would you like to buy a shotgun for $800?", {"No", "Yes"}, 2};
      return &a1001;
    }
    case 1002:
    {
      static const Alert a1002 = {1002, "Police",
          "You are now armed and dangerous. Officer Hardass has hired two more deputies.",
          {"Ok"}, 1};
      return &a1002;
    }
    case 1003:
    {
      static const Alert a1003 = {1003, "Police", "You shot and killed two of the cops.", {"Ok"}, 1};
      return &a1003;
    }
    case 1004:
    {
      static const Alert a1004 = {1004, "Police",
          "You killed Officer Hardass...  The cops will no longer bother you.", {"Ok"}, 1};
      return &a1004;
    }
    case 9003:
    {
      static const Alert a9003 = {9003, "Buy Drugs", "Nobody is selling that drug here.", {"Ok"}, 1};
      return &a9003;
    }
    case 9004:
    {
      static const Alert a9004 = {9004, "Sell Drugs", "Nobody wants to buy that drug here.", {"Ok"}, 1};
      return &a9004;
    }
    case 9005:
    {
      static const Alert a9005 = {9005, "Buy Drugs", "You cannot afford any of that drug.", {"Ok"}, 1};
      return &a9005;
    }
    case 9006:
    {
      static const Alert a9006 = {9006, "Sell Drugs", "You do not have any of that drug to sell.", {"Ok"}, 1};
      return &a9006;
    }
    case 9007:
    {
      static const Alert a9007 = {9007, "Buy Drugs",
          "You do not have enough room in your trenchcoat.", {"Ok"}, 1};
      return &a9007;
    }
    case 9008:
    {
      static const Alert a9008 = {9008, "Sell Drugs",
          "You don't have that much of that drug to sell.", {"Ok"}, 1};
      return &a9008;
    }
    case 9009:
    {
      static const Alert a9009 = {9009, "Money", "You do not have that much money.", {"Ok"}, 1};
      return &a9009;
    }
    case 9010:
    {
      static const Alert a9010 = {9010, "Money", "You should not overpay the Loan Shark.", {"Ok"}, 1};
      return &a9010;
    }
    case 9011:
    {
      static const Alert a9011 = {9011, "Money", "You do not have that much money in the bank.", {"Ok"}, 1};
      return &a9011;
    }
    case 9012:
    {
      static const Alert a9012 = {9012, "Money", "You do not have any debt.", {"Ok"}, 1};
      return &a9012;
    }
    case 9014:
    {
      static const Alert a9014 = {9014, "Gun", "You do not have a gun.", {"Ok"}, 1};
      return &a9014;
    }
    case 9015:
    {
      static const Alert a9015 = {9015, "Credit Risk",
          "The Loan Shark is unwilling to loan you that much money.  He will loan you a maximum of $^1.^2^3",
          {"Ok"}, 1};
      return &a9015;
    }
    case 9016:
    {
      static const Alert a9016 = {9016, "Loan Shark",
          "The Loan Shark will not loan you any more money today.", {"Ok"}, 1};
      return &a9016;
    }
    case 9017:
    {
      static const Alert a9017 = {9017, "High Score Verification", "There are no high scores.", {"Ok"}, 1};
      return &a9017;
    }
    case 9020:
    {
      static const Alert a9020 = {9020, "Police", "You lost them in the alleys.", {"Ok"}, 1};
      return &a9020;
    }
    case 9021:
    {
      static const Alert a9021 = {9021, "Police", "You shot at the cops, but missed.", {"Ok"}, 1};
      return &a9021;
    }
    case 9022:
    {
      static const Alert a9022 = {9022, "Police", "You shot and killed one of the cops.", {"Ok"}, 1};
      return &a9022;
    }
    case 9023:
    {
      static const Alert a9023 = {9023, "Police", "The cops shot you.  You died.", {"Ok"}, 1};
      return &a9023;
    }
    case 9024:
    {
      static const Alert a9024 = {9024, "Police",
          "Officer Hardass ^1^2still chasing you!  What do you do?^3", {"Run", "Fight"}, 2};
      return &a9024;
    }
    case 9025:
    {
      static const Alert a9025 = {9025, "Police", "The cops shot at you, but missed.", {"Ok"}, 1};
      return &a9025;
    }
    case 9026:
    {
      static const Alert a9026 = {9026, "Police",
          "You ran into a dead end, and the cops found you.", {"Ok"}, 1};
      return &a9026;
    }
    case 9027:
    {
      static const Alert a9027 = {9027, "Busted!",
          "The cops seized all your dope and half your cash.", {"Ok"}, 1};
      return &a9027;
    }
    case 9028:
    {
      static const Alert a9028 = {9028, "Police", "The cops shot you, and you are wounded.", {"Ok"}, 1};
      return &a9028;
    }
    case 9100:
    {
      static const Alert a9100 = {9100, "Loan Shark", "Would you like to visit the Loan Shark?",
          {"No", "Yes"}, 2};
      return &a9100;
    }
    case 9101:
    {
      static const Alert a9101 = {9101, "Bank", "Would you like to visit the Bank?", {"No", "Yes"}, 2};
      return &a9101;
    }
    case 9102:
    {
      static const Alert a9102 = {9102, "Buy a Gun", "Would you like to buy a gun for $400?",
          {"No", "Yes"}, 2};
      return &a9102;
    }
    case 9103:
    {
      static const Alert a9103 = {9103, "Buy a Bigger Coat",
          "Would you like to buy a trenchcoat with more pockets for $200?", {"No", "Yes"}, 2};
      return &a9103;
    }
    case 9104:
    {
      static const Alert a9104 = {9104, "Bank Options", "What would you like to do at the Bank?",
          {"Done", "Withdraw", "Deposit"}, 3};
      return &a9104;
    }
    case 9105:
    {
      static const Alert a9105 = {9105, "Loan Shark Options", "What would you like to do?",
          {"Done", "Repay Debt", "Borrow"}, 3};
      return &a9105;
    }
    case 9106:
    {
      static const Alert a9106 = {9106, "Buy",
          "Tap the entries in the prices column (3rd column) to buy drugs.", {"Ok"}, 1};
      return &a9106;
    }
    case 9107:
    {
      static const Alert a9107 = {9107, "Sell",
          "Tap the entries in the quantity column (1st column) to sell drugs.", {"Ok"}, 1};
      return &a9107;
    }
    case 9108:
    {
      static const Alert a9108 = {9108, "Police",
          "Officer Hardass ^1^2chasing you!  What do you do?^3", {"Run", "Fight"}, 2};
      return &a9108;
    }
    case 9109:
    {
      static const Alert a9109 = {9109, "New Game",
          "Are you sure you want to start a new game?", {"No", "Yes"}, 2};
      return &a9109;
    }
    case 9110:
    {
      static const Alert a9110 = {9110, "Clear High Scores",
          "Are you sure you want to clear the high scores list?", {"No", "Yes"}, 2};
      return &a9110;
    }
    case 9112:
    {
      static const Alert a9112 = {9112, "High Score Verification",
          "Name: ^1\nScore: $^2\nCode: ^3", {"Ok", "<< Prev", "Next >>"}, 3};
      return &a9112;
    }
    case 9200:
    {
      static const Alert a9200 = {9200, "News Flash", "^1^2^3", {"Ok"}, 1};
      return &a9200;
    }
    default:
      return nullptr;
  }
}

struct RandomEvent {
  int odds;
  int drug;
  int mul;
  int div;
  int free;
  const char* msg;
};

// web/data.js PRC.events, in order.
inline const RandomEvent EVENTS[17] = {
    {13, 5, 4, 0, 0, "The cops just did a big Weed bust!  Prices are sky-high!"},
    {20, 3, 4, 0, 0, "The cops just did a big PCP bust!  Prices are sky-high!"},
    {25, 4, 4, 0, 0, "The cops just did a big Heroin bust!  Prices are sky-high!"},
    {13, 2, 4, 0, 0, "The cops just did a big Ecstasy bust!  Prices are sky-high!"},
    {35, 1, 4, 0, 0, "The cops just did a big Cocaine bust!  Prices are sky-high!"},
    {15, 7, 4, 0, 0, "The cops just did a big Speed bust!  Prices are sky-high!"},
    {25, 4, 8, 0, 0, "Addicts are buying Heroin at outrageous prices!"},
    {20, 7, 8, 0, 0, "Addicts are buying Speed at outrageous prices!"},
    {20, 3, 8, 0, 0, "Addicts are buying PCP at outrageous prices!"},
    {17, 6, 8, 0, 0, "Addicts are buying Shrooms at outrageous prices!"},
    {35, 1, 8, 0, 0, "Addicts are buying Cocaine at outrageous prices!"},
    {17, 0, 0, 8, 0, "The market has been flooded with cheap home-made Acid!"},
    {10, 5, 0, 4, 0, "A Columbian freighter dusted the Coast Guard!  Weed prices have bottomed out!"},
    {11, 2, 0, 8, 0, "A gang raided a local pharmacy and are selling cheap Ecstasy!"},
    {55, 1, 0, 0, 3, "You found some Cocaine on a dead dude in the subway!"},
    {45, 0, 0, 0, 6, "You found some Acid on a dead dude in the subway!"},
    {35, 3, 0, 0, 4, "You found some PCP on a dead dude in the subway!"},
};

}  // namespace alerts
}  // namespace dw
