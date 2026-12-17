// Proxy Menu - story-mode money (wallet "Bargeld" and BuckMe bank) through the game's own inventory code.
//
// Port of Kerosene's src/wallet.cpp (MIT License, Copyright (c) 2026 ACDevkit and the Kerosene contributors), which
// credits KillianG/gta6-mod-sdk (MIT), letilav0/VISE (MIT), worldsmith (method), woxa99 (#20), realKarasu (#98) and
// Storm (#125). Changes for Proxy Menu: the game image is found by its PE header (ScriptHook VI has no "game base"),
// and the two payments only start the transaction; the caller polls the balance on its own frames, so the menu keeps
// drawing while the game books the money.
//
// Only for game build 1.0.2.1 (PE timestamp 0x6AF783D4): every game function's first bytes are compared before
// anything is called, every call and raw read runs under SEH, and one fault switches money off for the session.
#pragma once
#include <cstdint>
#include <string>

#include <shvi/shvi.h>

namespace proxy::wallet {

enum class Result { Ok, Unsupported, NoPlayer, NotReady, NoCashItem, Invalid, AtLimit, Faulted, NoOwnWallet, Refused, AccountFull, WouldLower };
enum class Bucket { Wallet = 0, Bank = 1, Stash = 2 };

constexpr std::int64_t kWalletCap = 20000;      // the game caps pocket cash at $20,000 per character
constexpr std::int64_t kBankCap = 999999999;    // the most Proxy puts in BuckMe; the game's own account limit applies first

using LogFn = void (*)(const char*);
void SetLog(LogFn fn);

// Whether the build and the game's code match (checked once). why: the reason when not.
bool Supported(std::string* why = nullptr);
bool PaySupported();      // the wallet payment route (works from $0)
bool BankPaySupported();  // the BuckMe deposit route

// The game's own balances: [0] cash on the story character, [1] bank (BuckMe), [2] stash, [3] total.
Result Balances(std::int64_t out[4]);

// Writes the wallet's cash stack: add `v` (absolute false) or make it exactly `v`. Needs a cash item (at least $1).
Result WriteWallet(bool absolute, std::int64_t v, std::int64_t* before, std::int64_t* after);

// The cash of the ped you control (its own inventory).
Result CashOf(const shvi_entity_ref& me, std::int64_t* cash);

// Starts a payment of `amount` into the wallet of the ped you control (up to the cap). Ok: the game took the
// transaction; poll CashOf until it rises. *paid: what was asked for after the cap.
Result PayWallet(const shvi_entity_ref& me, std::int64_t amount, std::int64_t* before, std::int64_t* paid);

// Starts a BuckMe deposit. Ok: the game took it; poll Balances()[1] until it rises. *fits: what the account had room for.
Result PayBank(std::int64_t amount, std::int64_t* before, std::int64_t* fits);

// The HUD's "wallet updated" message (as the game posts it after a purchase).
void PostHud();

const char* Text(Result r, bool german);

}  // namespace proxy::wallet
