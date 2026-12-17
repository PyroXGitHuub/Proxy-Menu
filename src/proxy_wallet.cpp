// Proxy Menu - story-mode money. See proxy_wallet.h for what this is and where it comes from.
//
// Kerosene (https://github.com/ACDevkit/Kerosene), src/wallet.cpp - MIT License
// Copyright (c) 2026 ACDevkit and the Kerosene contributors
// Permission is hereby granted, free of charge, to any person obtaining a copy of this software and associated
// documentation files (the "Software"), to deal in the Software without restriction, including without limitation the
// rights to use, copy, modify, merge, publish, distribute, sublicense, and/or sell copies of the Software, and to permit
// persons to whom the Software is furnished to do so, subject to the following conditions: The above copyright notice
// and this permission notice shall be included in all copies or substantial portions of the Software.
// THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE
// WARRANTIES OF MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR
// COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR
// OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.
#include "proxy_wallet.h"

#include <windows.h>

#include <algorithm>
#include <cstdarg>
#include <iterator>
#include <cstddef>
#include <cstdio>
#include <cstring>

namespace proxy::wallet {
namespace {

LogFn g_log = nullptr;
void Log(const char* fmt, ...) {
    if (!g_log) return;
    char b[384];
    va_list ap;
    va_start(ap, fmt);
    std::vsnprintf(b, sizeof(b), fmt, ap);
    va_end(ap);
    char line[400];
    std::snprintf(line, sizeof(line), "proxy: wallet: %s", b);
    g_log(line);
}

constexpr std::uint32_t kGameBuild = 0x6AF783D4u;  // 1794606036, Xbox Series 1.0.2.1
constexpr std::uint32_t kImageSize = 0x0B06D000u;
constexpr std::uint32_t kMoneyItem = 0x7C407083u;  // joaat("currency_cash")
constexpr std::uint32_t kBucketHash[3] = {0x96F2DE61u, 0x545AA73Au, 0xA1768710u};  // wallet, bank, stash
constexpr std::uint64_t kQtyOff = 0x18, kDefOff = 0x38, kDefHashOff = 0x08;
constexpr std::uint64_t kInfoRva = 0x0AB56E38, kPedHandleOff = 0x9C;
constexpr std::uint64_t kEntityFromHandleRva = 0x050AB0D0;
constexpr std::uint64_t kBankRva = 0x00B7C910, kStashRva = 0x00B7C990, kCashRva = 0x00B7C9E0, kTotalRva = 0x00B7CA30;
constexpr std::uint64_t kReadyRva = 0x00129270;
constexpr std::uint64_t kCurrencyDefRva = 0x03338D40;
constexpr std::uint64_t kForEachRva = 0x02EB7360;
constexpr std::uint64_t kItemLookupRva = 0x02EB6CA0;
constexpr std::uint64_t kCopy16Rva = 0x008D04C0, kNoopRva = 0x00004380;
constexpr std::uint64_t kHudRva = 0x00B7CA60;
constexpr std::int64_t kMaxCash = 2000000000LL;

struct Sig { std::uint32_t rva; std::uint8_t b[12]; };
const Sig kSigs[] = {
    {std::uint32_t(kHudRva), {0x48, 0x83, 0xEC, 0x48, 0x48, 0x8D, 0x44, 0x24, 0x40, 0x4C, 0x8D, 0x5C}},
    {std::uint32_t(kBankRva), {0x48, 0x83, 0xEC, 0x28, 0x48, 0x8B, 0x05, 0x1D, 0xA5, 0xFD, 0x09, 0x48}},
    {std::uint32_t(kStashRva), {0x48, 0x83, 0xEC, 0x28, 0x48, 0x8B, 0x05, 0x9D, 0xA4, 0xFD, 0x09, 0x48}},
    {std::uint32_t(kCashRva), {0x48, 0x83, 0xEC, 0x28, 0x48, 0x8B, 0x05, 0x4D, 0xA4, 0xFD, 0x09, 0x48}},
    {std::uint32_t(kTotalRva), {0x48, 0x83, 0xEC, 0x28, 0x48, 0x8B, 0x05, 0xFD, 0xA3, 0xFD, 0x09, 0x48}},
    {std::uint32_t(kReadyRva), {0x48, 0x89, 0xD0, 0x48, 0x85, 0xD2, 0x74, 0x0A, 0x89, 0xCA, 0x48, 0x89}},
    {std::uint32_t(kCurrencyDefRva), {0x56, 0x48, 0x8B, 0x05, 0x58, 0xE8, 0x87, 0x07, 0x48, 0x85, 0xC0, 0x74}},
    {std::uint32_t(kForEachRva), {0x41, 0x56, 0x56, 0x57, 0x53, 0x48, 0x81, 0xEC, 0xF8, 0x00, 0x00, 0x00}},
    {std::uint32_t(kItemLookupRva), {0x56, 0x57, 0x66, 0x85, 0xD2, 0x74, 0x6D, 0x0F, 0xB7, 0xD2, 0xC1, 0xE2}},
    {std::uint32_t(kCopy16Rva), {0x48, 0x85, 0xC9, 0x74, 0x08, 0xC5, 0xF8, 0x10, 0x02, 0xC5, 0xF8, 0x11}},
    {std::uint32_t(kNoopRva), {0xC3, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC}},
    {std::uint32_t(kEntityFromHandleRva), {0x48, 0x83, 0xEC, 0x28, 0xE8, 0x17, 0x00, 0x00, 0x00, 0x48, 0x85, 0xC0}},
};

// Paying a character's own inventory (Kerosene 0.10.1: method from worldsmith, addresses from woxa99 #20).
constexpr std::uint64_t kPedEntityRva = 0x0526E340;
constexpr std::uint64_t kInventoryCashRva = 0x00B7CA10;
constexpr std::uint64_t kPayRva = 0x011FC930;
constexpr std::uint64_t kNoTransactionRva = 0x0AB3CD80;
constexpr std::uint64_t kQueryOff = 0x198;
constexpr std::uint32_t kPayReason = 0xBC9403C8u;
const Sig kPaySigs[] = {
    {std::uint32_t(kPedEntityRva), {0x56, 0x48, 0x83, 0xEC, 0x20, 0xE8, 0x86, 0x8F, 0x1C, 0xFB, 0x48, 0x85}},
    {std::uint32_t(kInventoryCashRva), {0x48, 0x85, 0xC9, 0x74, 0x10, 0xBA, 0x83, 0x70, 0x40, 0x7C, 0x41, 0xB8}},
    {std::uint32_t(kPayRva), {0x4D, 0x85, 0xC9, 0x0F, 0x8F, 0xA7, 0x7E, 0xCC, 0x01, 0x8B, 0x05, 0x41}},
};
using PedEntityFn = std::uint64_t(__fastcall*)(const shvi_entity_ref* ref);
using InventoryCashFn = std::int64_t(__fastcall*)(std::uint64_t inventory);
using PayFn = void(__fastcall*)(std::uint64_t query, std::uint32_t* transaction, std::uint32_t item, std::int64_t amount, std::uint32_t reason,
                                const std::uint8_t* flags);

// BuckMe deposit (Kerosene 0.12.0: realKarasu #98, call details from Storm #125).
constexpr std::uint64_t kNewTransactionRva = 0x02EC2410;
constexpr std::uint64_t kFindSlotsRva = 0x008F8C70;
constexpr std::uint64_t kMakeChangeRva = 0x02EBA520;
constexpr std::uint64_t kAddChangeRva = 0x015A4F20;
constexpr std::uint64_t kFreeChangeRva = 0x00BFE920;
constexpr std::uint64_t kCommitRva = 0x00DAABA0;
constexpr std::uint64_t kFreeRva = 0x04D9C130;
constexpr std::uint64_t kNoItemIdRva = 0x0ABB6900;
constexpr std::uint64_t kTxChangesOff = 0x16C;
const Sig kBankPaySigs[] = {
    {std::uint32_t(kNewTransactionRva), {0x48, 0x83, 0xEC, 0x28, 0x89, 0xD0, 0x48, 0x8D, 0x54, 0x24, 0x27, 0x44}},
    {std::uint32_t(kFindSlotsRva), {0x41, 0x57, 0x41, 0x56, 0x41, 0x54, 0x56, 0x57, 0x55, 0x53, 0x48, 0x81}},
    {std::uint32_t(kMakeChangeRva), {0x41, 0x57, 0x41, 0x56, 0x56, 0x57, 0x55, 0x53, 0x48, 0x81, 0xEC, 0x48}},
    {std::uint32_t(kAddChangeRva), {0x41, 0x56, 0x56, 0x57, 0x53, 0x48, 0x81, 0xEC, 0x18, 0x02, 0x00, 0x00}},
    {std::uint32_t(kFreeChangeRva), {0x41, 0x57, 0x41, 0x56, 0x56, 0x57, 0x53, 0x48, 0x83, 0xEC, 0x20, 0x48}},
    {std::uint32_t(kCommitRva), {0x56, 0x57, 0x53, 0x48, 0x83, 0xEC, 0x20, 0x48, 0x89, 0xD6, 0x49, 0x8B}},
    {std::uint32_t(kFreeRva), {0xE9, 0x1B, 0x00, 0x00, 0x00, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC}},
};
constexpr std::uint32_t kSlotSize = 0x38;
struct alignas(16) SlotList {
    std::uint32_t capacity, count;
    std::uint8_t* data;
    std::uint8_t own[4 * kSlotSize];
};
static_assert(offsetof(SlotList, data) == 0x08 && offsetof(SlotList, own) == 0x10, "slot list layout");
using NewTransactionFn = std::uint64_t(__fastcall*)(std::uint64_t query, std::uint32_t reason, std::uint8_t flags, std::uint32_t zero);
using FindSlotsFn = std::uint8_t(__fastcall*)(std::uint64_t query, std::uint32_t item, std::int64_t amount, SlotList* out, void* definition, void* snapshot);
using MakeChangeFn = void(__fastcall*)(void* change, std::uint32_t item, std::int64_t amount, const std::uint8_t* slot, std::uint32_t slotId, std::uint8_t,
                                       std::uint32_t reason, const std::uint8_t* id, std::uint64_t, std::uint8_t);
using AddChangeFn = void(__fastcall*)(std::uint64_t tx, void* change, std::uint8_t flags);
using FreeChangeFn = void(__fastcall*)(void* change);
using CommitFn = void(__fastcall*)(std::uint64_t query, std::uint32_t* transaction, std::uint64_t* tx);
using FreeFn = void(__fastcall*)(void* p);
using DeleteTransactionFn = void(__fastcall*)(std::uint64_t tx, std::uint32_t freeIt);

struct Purse {
    std::uint64_t inventory = 0, storage = 0, query = 0;
    std::uint32_t id = 0;
};

using BalanceFn = std::int64_t(__fastcall*)();
using ReadyFn = std::uint32_t(__fastcall*)(std::uint32_t id, std::uint64_t storage);
using CurrencyDefFn = void*(__fastcall*)(std::uint32_t hash);
using ForEachFn = void(__fastcall*)(std::uint64_t owner, void* definition, void* callback);
using ItemLookupFn = std::uint64_t(__fastcall*)(std::uint64_t items, std::uint16_t count, std::uint32_t type, std::uint32_t variant);
using HudFn = void(__fastcall*)(std::int64_t total, std::int64_t cash, std::int64_t stash, std::int64_t bank);
using EntityFn = std::uint64_t(__fastcall*)(std::uint32_t handle);

struct alignas(16) Callback {
    void* payload[10];
    void* invoke;
    void* copy;
    void* destroy;
};
static_assert(offsetof(Callback, invoke) == 0x50, "callback layout");
static_assert(offsetof(Callback, destroy) == 0x60, "callback layout");

struct Scan {
    ItemLookupFn lookup;
    std::uint32_t count;
    std::uint64_t items[8];
};

std::uint64_t g_base = 0;
int g_state = 0, g_payState = 0, g_bankState = 0;  // 0 not checked, 1 usable, -1 not usable
bool g_faulted = false;
std::string g_why;

bool Readable(std::uint64_t p, std::size_t n) {
    if (p < 0x10000 || p + n < p) return false;
    MEMORY_BASIC_INFORMATION mi;
    for (std::uint64_t q = p & ~0xFFFull; q < p + n; q += 0x1000)
        if (!VirtualQuery(reinterpret_cast<void*>(q), &mi, sizeof(mi)) || mi.State != MEM_COMMIT || (mi.Protect & (PAGE_GUARD | PAGE_NOACCESS)) ||
            !(mi.Protect & 0xEE))
            return false;
    return true;
}
bool Writable(std::uint64_t p, std::size_t n) {
    if (p < 0x10000 || p + n < p) return false;
    MEMORY_BASIC_INFORMATION mi;
    for (std::uint64_t q = p & ~0xFFFull; q < p + n; q += 0x1000)
        if (!VirtualQuery(reinterpret_cast<void*>(q), &mi, sizeof(mi)) || mi.State != MEM_COMMIT || (mi.Protect & (PAGE_GUARD | PAGE_NOACCESS)) ||
            !(mi.Protect & (PAGE_READWRITE | PAGE_WRITECOPY | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY)))
            return false;
    return true;
}
bool SafeCopy(void* out, std::uint64_t p, std::size_t n) {
    __try {
        std::memcpy(out, reinterpret_cast<const void*>(p), n);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}
bool Peek(std::uint64_t p, void* out, std::size_t n) { return Readable(p, n) && SafeCopy(out, p, n); }

// The game image: Vodka maps it somewhere in this process. Walk the allocations and take the one whose PE header has this
// build's timestamp and image size (the same test ScriptHook VI's core runs on the game before it loads plugins).
std::uint64_t FindGameImage() {
    SYSTEM_INFO si{};
    GetSystemInfo(&si);
    std::uint64_t p = reinterpret_cast<std::uint64_t>(si.lpMinimumApplicationAddress);
    const std::uint64_t end = reinterpret_cast<std::uint64_t>(si.lpMaximumApplicationAddress);
    MEMORY_BASIC_INFORMATION mi{};
    while (p < end && VirtualQuery(reinterpret_cast<void*>(p), &mi, sizeof(mi)) == sizeof(mi)) {
        const std::uint64_t base = reinterpret_cast<std::uint64_t>(mi.BaseAddress);
        if (mi.RegionSize == 0) break;
        if (mi.State == MEM_COMMIT && base == reinterpret_cast<std::uint64_t>(mi.AllocationBase)) {
            std::uint16_t mz = 0;
            std::uint32_t pe = 0, sig = 0, stamp = 0, size = 0;
            if (Peek(base, &mz, 2) && mz == 0x5A4D && Peek(base + 0x3C, &pe, 4) && pe >= 0x40 && pe <= 0x1000 && Peek(base + pe, &sig, 4) &&
                sig == 0x00004550 && Peek(base + pe + 8, &stamp, 4) && Peek(base + pe + 0x18 + 0x38, &size, 4) && stamp == kGameBuild &&
                size == kImageSize)
                return base;
        }
        p = base + mi.RegionSize;
    }
    return 0;
}

bool SigsMatch(const Sig* sigs, std::size_t n, const char* what) {
    for (std::size_t i = 0; i < n; ++i) {
        std::uint8_t now[12] = {};
        if (!Peek(g_base + sigs[i].rva, now, 12) || std::memcmp(now, sigs[i].b, 12) != 0) {
            Log("%s is off: the bytes at RVA %08X don't match", what, sigs[i].rva);
            return false;
        }
    }
    return true;
}

bool Check() {
    if (g_state) return g_state > 0;
    g_state = -1;
    g_base = FindGameImage();
    if (!g_base) {
        g_why = "game build 1.0.2.1 not found in memory";
        Log("no game image with timestamp %08X and size %08X", kGameBuild, kImageSize);
        return false;
    }
    if (!SigsMatch(kSigs, std::size(kSigs), "money")) {
        g_why = "the game's code is not the expected one";
        return false;
    }
    g_state = 1;
    Log("bound (image %llX)", static_cast<unsigned long long>(g_base));
    return true;
}

// ---- guarded calls into the game. No C++ objects with destructors live in these functions (SEH rules). ----
bool GuardedBalance(std::uint64_t rva, std::int64_t* out) {
    __try {
        *out = reinterpret_cast<BalanceFn>(g_base + rva)();
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}
bool GuardedHud(std::int64_t total, std::int64_t cash, std::int64_t stash, std::int64_t bank) {
    __try {
        reinterpret_cast<HudFn>(g_base + kHudRva)(total, cash, stash, bank);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}
bool GuardedPed(std::uint64_t* out) {
    *out = 0;
    __try {
        const std::uint64_t info = *reinterpret_cast<const std::uint64_t*>(g_base + kInfoRva);
        if (!info) return false;
        const std::uint32_t handle = *reinterpret_cast<const std::uint32_t*>(info + kPedHandleOff);
        if (!handle) return false;
        *out = reinterpret_cast<EntityFn>(g_base + kEntityFromHandleRva)(handle);
        return *out != 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        *out = 0;
        return false;
    }
}
std::uint32_t __fastcall CollectItem(void* payload, std::uint64_t element, std::uint32_t variant) {
    Scan* scan = *static_cast<Scan**>(payload);
    const std::uint64_t list = *reinterpret_cast<const std::uint64_t*>(element + 0x08);
    const std::uint16_t count = *reinterpret_cast<const std::uint16_t*>(element + 0x10);
    const std::uint64_t item = scan->lookup(list, count, kMoneyItem, variant);
    if (item && scan->count < 8) scan->items[scan->count++] = item;
    return 1;
}
// 0 ok, 1 inventory not ready, 2 currency unknown, 3 fault.
int GuardedCollect(std::uint64_t ped, std::uint32_t bucketHash, Scan* scan) {
    __try {
        const std::uint32_t id = *reinterpret_cast<const std::uint32_t*>(ped + 0x0C);
        const std::uint64_t storage = *reinterpret_cast<const std::uint64_t*>(ped + 0x10);
        if (!reinterpret_cast<ReadyFn>(g_base + kReadyRva)(id, storage)) return 1;
        void* def = reinterpret_cast<CurrencyDefFn>(g_base + kCurrencyDefRva)(bucketHash);
        if (!def) return 2;
        Callback cb{};
        cb.payload[0] = scan;
        cb.invoke = reinterpret_cast<void*>(&CollectItem);
        cb.copy = reinterpret_cast<void*>(g_base + kCopy16Rva);
        cb.destroy = reinterpret_cast<void*>(g_base + kNoopRva);
        reinterpret_cast<ForEachFn>(g_base + kForEachRva)(ped, def, &cb);
        return 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 3;
    }
}
bool GuardedWrite64(std::uint64_t address, std::int64_t value) {
    __try {
        *reinterpret_cast<volatile std::int64_t*>(address) = value;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}
bool GuardedPurse(const shvi_entity_ref& who, Purse* out) {
    *out = Purse{};
    alignas(16) const shvi_entity_ref ref = who;
    __try {
        const std::uint64_t entity = reinterpret_cast<PedEntityFn>(g_base + kPedEntityRva)(&ref);
        if (!entity) return true;
        const std::uint32_t handle = *reinterpret_cast<const std::uint32_t*>(entity + kPedHandleOff);
        if (!handle) return true;
        const std::uint64_t inv = reinterpret_cast<EntityFn>(g_base + kEntityFromHandleRva)(handle);
        if (!inv) return true;
        out->inventory = inv;
        out->id = *reinterpret_cast<const std::uint32_t*>(inv + 0x0C);
        out->storage = *reinterpret_cast<const std::uint64_t*>(inv + 0x10);
        out->query = *reinterpret_cast<const std::uint64_t*>(inv + kQueryOff);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        *out = Purse{};
        return false;
    }
}
bool GuardedInventoryCash(std::uint64_t inventory, std::int64_t* out) {
    __try {
        *out = reinterpret_cast<InventoryCashFn>(g_base + kInventoryCashRva)(inventory);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}
// 0 taken, 1 inventory not ready, 2 refused, 3 fault.
int GuardedPay(const Purse& p, std::int64_t amount) {
    __try {
        if (!reinterpret_cast<ReadyFn>(g_base + kReadyRva)(p.id, p.storage)) return 1;
        const std::uint32_t none = *reinterpret_cast<const std::uint32_t*>(g_base + kNoTransactionRva);
        std::uint32_t transaction = none;
        const std::uint8_t flags = 0;
        reinterpret_cast<PayFn>(g_base + kPayRva)(p.query, &transaction, kMoneyItem, amount, kPayReason, &flags);
        return transaction != none ? 0 : 2;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 3;
    }
}
// The BuckMe deposit. *fits: how much of `amount` the account has room for. 4 = full.
int GuardedBankPay(const Purse& p, std::int64_t amount, std::int64_t* fits) {
    *fits = 0;
    __try {
        if (!reinterpret_cast<ReadyFn>(g_base + kReadyRva)(p.id, p.storage)) return 1;
        void* def = reinterpret_cast<CurrencyDefFn>(g_base + kCurrencyDefRva)(kBucketHash[int(Bucket::Bank)]);
        if (!def) return 2;
        const std::uint32_t none = *reinterpret_cast<const std::uint32_t*>(g_base + kNoTransactionRva);
        std::uint32_t transaction = none;
        std::uint64_t tx = reinterpret_cast<NewTransactionFn>(g_base + kNewTransactionRva)(p.query, kPayReason, 0, 0);
        if (!tx) return 2;
        SlotList slots;
        slots.capacity = 4;
        slots.count = 0;
        slots.data = slots.own;
        const bool found = reinterpret_cast<FindSlotsFn>(g_base + kFindSlotsRva)(p.query, kMoneyItem, amount, &slots, def, nullptr) != 0;
        for (std::uint32_t k = 0; found && slots.data && k < slots.count && k < 64; ++k) {
            const std::uint8_t* slot = slots.data + k * kSlotSize;
            const std::uint32_t slotId = *reinterpret_cast<const std::uint32_t*>(slot + 0x30);
            const std::int64_t part = *reinterpret_cast<const std::int64_t*>(slot + 0x20);
            if (!slotId || !*reinterpret_cast<const std::uint64_t*>(slot) || !*reinterpret_cast<const std::uint64_t*>(slot + 8) || part <= 0) continue;
            alignas(16) std::uint8_t change[0x200] = {};
            alignas(16) std::uint8_t id[16];
            std::memcpy(id, reinterpret_cast<const void*>(g_base + kNoItemIdRva), 16);
            reinterpret_cast<MakeChangeFn>(g_base + kMakeChangeRva)(change, kMoneyItem, part, slot, slotId, 0, kPayReason, id, 0, 1);
            reinterpret_cast<AddChangeFn>(g_base + kAddChangeRva)(tx, change, 0);
            reinterpret_cast<FreeChangeFn>(g_base + kFreeChangeRva)(change);
            *fits += part;
        }
        if (*reinterpret_cast<const std::uint32_t*>(tx + kTxChangesOff))
            reinterpret_cast<CommitFn>(g_base + kCommitRva)(p.query, &transaction, &tx);
        else
            (*reinterpret_cast<DeleteTransactionFn**>(tx))[3](tx, 1);
        if (slots.data && slots.data != slots.own) reinterpret_cast<FreeFn>(g_base + kFreeRva)(slots.data);
        if (transaction != none) return 0;
        return found && slots.count && !*fits ? 4 : 2;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 3;
    }
}

Result Faulted(const char* where) {
    g_faulted = true;
    Log("%s faulted; money is off for this session", where);
    return Result::Faulted;
}

}  // namespace

void SetLog(LogFn fn) { g_log = fn; }

bool Supported(std::string* why) {
    if (g_faulted) {
        if (why) *why = "switched off after a fault";
        return false;
    }
    const bool ok = Check();
    if (!ok && why) *why = g_why;
    return ok;
}

bool PaySupported() {
    if (!Supported()) return false;
    if (!g_payState) g_payState = SigsMatch(kPaySigs, std::size(kPaySigs), "wallet payment") ? 1 : -1;
    return g_payState > 0;
}

bool BankPaySupported() {
    if (!PaySupported()) return false;
    if (!g_bankState) g_bankState = SigsMatch(kBankPaySigs, std::size(kBankPaySigs), "BuckMe deposit") ? 1 : -1;
    return g_bankState > 0;
}

Result Balances(std::int64_t out[4]) {
    if (g_faulted) return Result::Faulted;
    if (!Check()) return Result::Unsupported;
    std::uint64_t ped = 0;
    if (!GuardedPed(&ped)) return Result::NoPlayer;
    static const std::uint64_t kRvas[4] = {kCashRva, kBankRva, kStashRva, kTotalRva};
    for (int i = 0; i < 4; ++i) {
        out[i] = 0;
        if (!GuardedBalance(kRvas[i], &out[i])) return Faulted("the balance getter");
    }
    return Result::Ok;
}

void PostHud() {
    if (g_faulted || !Check()) return;
    std::int64_t cash = 0, bank = 0, stash = 0, total = 0;
    if (GuardedBalance(kCashRva, &cash) && GuardedBalance(kBankRva, &bank) && GuardedBalance(kStashRva, &stash) && GuardedBalance(kTotalRva, &total))
        GuardedHud(total, cash, stash, bank);
}

Result WriteWallet(bool absolute, std::int64_t v, std::int64_t* beforeOut, std::int64_t* afterOut) {
    if (g_faulted) return Result::Faulted;
    if (!Check()) return Result::Unsupported;
    if (v < 1) return Result::Invalid;  // never 0: the game may delete an emptied item
    if (absolute && v > kWalletCap) v = kWalletCap;

    std::uint64_t ped = 0;
    if (!GuardedPed(&ped)) return Result::NoPlayer;
    Scan scan{};
    scan.lookup = reinterpret_cast<ItemLookupFn>(g_base + kItemLookupRva);
    const int walked = GuardedCollect(ped, kBucketHash[int(Bucket::Wallet)], &scan);
    if (walked == 3) return Faulted("the inventory walk");
    if (walked != 0) return Result::NotReady;
    if (scan.count == 0) return Result::NoCashItem;

    std::int64_t q[8] = {};
    for (std::uint32_t k = 0; k < scan.count; ++k) {
        std::uint64_t def = 0;
        std::uint32_t type = 0;
        if (!Peek(scan.items[k] + kDefOff, &def, 8) || !def || !Peek(def + kDefHashOff, &type, 4) || type != kMoneyItem ||
            !Peek(scan.items[k] + kQtyOff, &q[k], 8) || q[k] < 0 || q[k] > 1000000000000LL) {
            Log("blocked: a cash item failed its checks (type %08X)", type);
            return Result::Invalid;
        }
    }
    std::int64_t now = q[0];
    if (!GuardedBalance(kCashRva, &now)) return Faulted("the balance getter");
    if (beforeOut) *beforeOut = now;
    if (!absolute && now >= kWalletCap) return Result::AtLimit;
    std::int64_t target = absolute ? v : now + v;
    if (target > kWalletCap) target = kWalletCap;
    const std::int64_t newQty = q[0] + (target - now);
    if (newQty < 1) return Result::Invalid;
    if (newQty != q[0]) {
        if (!Writable(scan.items[0] + kQtyOff, 8) || !GuardedWrite64(scan.items[0] + kQtyOff, newQty)) return Faulted("the balance write");
    }
    std::int64_t after = newQty, cash = -1, bank = 0, stash = 0, total = 0;
    bool hud = false;
    if (GuardedBalance(kCashRva, &cash) && GuardedBalance(kBankRva, &bank) && GuardedBalance(kStashRva, &stash) && GuardedBalance(kTotalRva, &total)) {
        after = cash;
        hud = GuardedHud(total, cash, stash, bank);
    }
    if (afterOut) *afterOut = after;
    Log("wallet %s %lld: %u item(s), stack %lld -> %lld; game cash %lld bank %lld; HUD %s", absolute ? "set" : "add", static_cast<long long>(v),
        scan.count, static_cast<long long>(q[0]), static_cast<long long>(newQty), static_cast<long long>(cash), static_cast<long long>(bank),
        hud ? "posted" : "not posted");
    return Result::Ok;
}

Result CashOf(const shvi_entity_ref& me, std::int64_t* cash) {
    if (g_faulted) return Result::Faulted;
    if (!PaySupported()) return Result::Unsupported;
    Purse p;
    if (!GuardedPurse(me, &p)) return Faulted("finding the character's inventory");
    if (!p.inventory) return Result::NoOwnWallet;
    std::int64_t v = 0;
    if (!GuardedInventoryCash(p.inventory, &v)) return Faulted("the character's cash getter");
    if (v < 0 || v > kMaxCash) return Result::Invalid;
    if (cash) *cash = v;
    return Result::Ok;
}

Result PayWallet(const shvi_entity_ref& me, std::int64_t amount, std::int64_t* beforeOut, std::int64_t* paidOut) {
    if (g_faulted) return Result::Faulted;
    if (!PaySupported()) return Result::Unsupported;
    if (amount < 1) return Result::Invalid;
    Purse p;
    if (!GuardedPurse(me, &p)) return Faulted("finding the character's inventory");
    if (!p.inventory || !Readable(p.query, 8)) return Result::NoOwnWallet;
    std::int64_t before = 0;
    if (!GuardedInventoryCash(p.inventory, &before)) return Faulted("the character's cash getter");
    if (before < 0 || before > kMaxCash) return Result::Invalid;
    if (beforeOut) *beforeOut = before;
    if (before >= kWalletCap) return Result::AtLimit;
    const std::int64_t pay = std::min(amount, kWalletCap - before);
    if (paidOut) *paidOut = pay;
    const int paid = GuardedPay(p, pay);
    Log("pay %lld into the wallet (%lld before): %s", static_cast<long long>(pay), static_cast<long long>(before),
        paid == 0 ? "taken" : paid == 1 ? "not ready" : paid == 2 ? "refused" : "fault");
    if (paid == 3) return Faulted("the payment call");
    if (paid == 1) return Result::NotReady;
    if (paid == 2) return Result::Refused;
    return Result::Ok;
}

Result PayBank(std::int64_t amount, std::int64_t* beforeOut, std::int64_t* fitsOut) {
    if (g_faulted) return Result::Faulted;
    if (!BankPaySupported()) return Result::Unsupported;
    if (amount < 1) return Result::Invalid;
    Purse p;
    std::uint64_t inv = 0;
    if (!GuardedPed(&inv)) return Result::NoPlayer;
    p.inventory = inv;
    if (!Peek(inv + 0x0C, &p.id, 4) || !Peek(inv + 0x10, &p.storage, 8) || !Peek(inv + kQueryOff, &p.query, 8) || !Readable(p.query, 8))
        return Result::NotReady;
    std::int64_t before = 0, fits = 0;
    if (!GuardedBalance(kBankRva, &before)) return Faulted("the balance getter");
    if (beforeOut) *beforeOut = before;
    if (before >= kBankCap) return Result::AtLimit;
    const std::int64_t pay = std::min(amount, kBankCap - before);
    const int paid = GuardedBankPay(p, pay, &fits);
    if (fitsOut) *fitsOut = fits;
    Log("BuckMe %lld: paying in %lld, the account takes %lld: %s", static_cast<long long>(before), static_cast<long long>(pay), static_cast<long long>(fits),
        paid == 0 ? "taken" : paid == 1 ? "not ready" : paid == 2 ? "refused" : paid == 3 ? "fault" : "full");
    if (paid == 3) return Faulted("the BuckMe payment");
    if (paid == 1) return Result::NotReady;
    if (paid == 2) return Result::Refused;
    if (paid == 4) return Result::AccountFull;
    return Result::Ok;
}

const char* Text(Result r, bool de) {
    switch (r) {
        case Result::Ok: return "ok";
        case Result::Unsupported: return de ? "Nur mit GTA VI 1.0.2.1 verfügbar" : "only on GTA VI 1.0.2.1";
        case Result::NoPlayer: return de ? "Gerade kein Spielercharakter" : "no player character right now";
        case Result::NotReady: return de ? "Inventar noch nicht bereit" : "inventory not ready yet";
        case Result::NoCashItem: return de ? "Kein Bargeld-Eintrag ($0): erst \"Hinzufügen\" nutzen" : "no cash item ($0): use Add first";
        case Result::Invalid: return de ? "Betrag nicht möglich (mind. $1 muss bleiben)" : "amount not possible (at least $1 must stay)";
        case Result::AtLimit: return de ? "Schon voll (Bargeld max. $20.000)" : "already full (cash max $20,000)";
        case Result::Faulted: return de ? "Spielcode-Fehler: Geld bis zum Neustart aus" : "game code fault: money off until restart";
        case Result::NoOwnWallet: return de ? "Dieser Charakter hat kein eigenes Konto" : "this character has no account of its own";
        case Result::Refused: return de ? "Das Spiel hat die Zahlung abgelehnt" : "the game refused the payment";
        case Result::AccountFull: return de ? "Konto ist voll (Limit wächst mit der Story)" : "account full (limit grows with the story)";
        case Result::WouldLower: return de ? "BuckMe kann das Menü nur erhöhen (Geld geht dort nur durch Ausgeben weg)" : "the menu can only raise BuckMe (money leaves it only by spending)";
    }
    return "?";
}

}  // namespace proxy::wallet
