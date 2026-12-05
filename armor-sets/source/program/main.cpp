// Armor sets for TotK 1.4.3 and 1.2.1, as an exlaunch plugin (exefs/subsdk9).
//
// In the inventory an armour piece's item window gets "Register to armor set", which turns the same window into a
// paged set picker (Set 1-3 / More sets..., six pages for eighteen sets); the piece is saved to the chosen set under its
// part (head, upper or lower). "Clear all armor sets" empties all eighteen after asking in the same window. While the
// weapon, shield or bow shortcut strip is held open, the R button shows the sets instead (one tile per registered
// set, pictured by its first piece) and pressing it again goes back; releasing on a set puts the whole set on and leaves the
// weapon, shield or bow as it was. Sets are stored by item name in sd:/config/totk-armor-sets/sets.txt, since the
// armour list's order changes with the inventory.
//
// Ported from the TotK PC port's built-in version (runtime/armor_sets.c on branch armor-sets-pr). The picker uses the
// game's own four-row window, so no layout file ships with the mod and any UI mod, screen shape or button style works.
//
// Code sites (main offsets, 1.4.3; the 1.2.1 addresses are in the V121 table):
//   0xb9e5fc   inline: the sead main loop, once a frame between frames; all work that calls the game's data code
//   0x21786d0  bl 0x2113774 (the window's Pattern frame) -> rows_frame: the armour item window gets four rows
//   0x2178708  inline: the armour branch of the item window filler (w21 the item): notes it
//   0x2178c58  inline: after the shared rows (Equip/Remove, Cancel): an armour window gets Register, Clear, Cancel
//   0x2179c28  bl 0x2173d18 (the window's command handler) -> cmd_handler: our commands are 0x40+
//   0x20c716c  inline: the strip's tile filler after it read the strip type (w23, x22 the screen)
//   0x20c71c4  bl 0x2094520 (shield tile) -> strip_tile: a set as the game's armour tile
//   0x2183714  bl 0x21287d8 (tile count) / 0x2183774 bl 0x212882c (first cursor) in the strip filler
//   0x2125db4  inline: the name under the strip, on the `mov x4, xzr` before its bl 0xba1730
//   0x21829d4  bl 0x2128848 (the strip's per-frame cursor read; shows the Drop hint) -> strip_hint
//   0x2183358  bl 0x21266a0 (strip closes: apply the selection) -> strip_apply
//   0x2113530  inline: the item window's B path (x19 the window), which clicks the visible row whose command is 0
//              (Cancel); the picker has none, so its More row gets command 0 for that click
//   0x47afa4.. bl to nn::hid::GetNpadStates (5 styles) in the game's pad reader -> R and X/Y taken while a
//              strip is open
#include "lib.hpp"

#include <atomic>
#include <cstdarg>
#include <cstring>

#include "nn/fs.hpp"

namespace nn::fs { Result DeleteFile(char const *path); Result MountSdCard(char const *mount); }   // the game imports it; exlaunch has no header
#include "text.hpp"

// ---------------------------------------------------------------------------------------------------------------- base
static uintptr_t main_base;
static inline uintptr_t G(uintptr_t off) { return main_base + off; }
template<typename T> static inline T &M(uintptr_t a) { return *reinterpret_cast<T *>(a); }
static inline uint64_t LD64(uintptr_t a) { return M<uint64_t>(a); }
static inline uint32_t LD32(uintptr_t a) { return M<uint32_t>(a); }

// ---------------------------------------------------------------------------------------------------------------- versions
// Every address that differs between game versions, as offsets from the start of main. One table per supported version;
// exl_main picks the one whose patch sites hold the instructions that version has. The comments next to the code below
// name the 1.4.3 addresses (the original port); the 1.2.1 table was re-found in that version's main binary.
// To add a version: fill in one more table and add it to kVersions.
struct Addrs {
    const char *name;
    // patch sites
    uintptr_t loop, rows_frame, rows, rows_tail, cmd, strip_type, strip_tile, strip_count, strip_cursor, strip_label,
              strip_hint, strip_apply;
    uintptr_t pad_call[5];   // the calls to nn::hid::GetNpadStates in the pad reader: FullKey, JoyDual, JoyLeft, JoyRight, Handheld
    uintptr_t pad_stub[5];   // the game's import stubs for those five
    // the instruction each patch site holds in that version's untouched main (12 sites, then the 5 pad calls)
    uint32_t expect[17];
    // globals
    uintptr_t var_player, slot_gamedata;
    // game functions
    uintptr_t f_read, f_worn, f_elem, f_str, f_write, f_equip, f_pane, f_reopen, f_setrow, f_setrow2, f_pattern, f_win_a,
              f_cursor, f_cmd, f_tile, f_itemtile, f_count, f_firstcur, f_hint, f_apply;
    // Sites outside the strip's tile filler (a table with 0 here would still use strip_type and strip_tile inside it).
    // The tile filler is hooked at its entry by Material Columns, and the Recomp then never runs patches inside it.
    uintptr_t screen_site;        // inline, on the `ldr w20, [xN, #0x8c]` (the strip's cursor) in the strip screen's per-frame update (x19 the screen)
    uint32_t screen_expect;       // the instruction that site holds
    uint32_t tile_entry_expect;   // the first instruction of f_tile (hooked at its entry instead of at the call)
    // Optional: where the caption code ends. A tile beyond the strip's real items jumps past the name call to here, so the
    // caption would keep the previous tile's name; the hook here sets the name itself.
    uintptr_t label_tail;         // inline, on the `ldur x8, [x29, #-0x20]` after the name call (x19 the strip)
    uint32_t label_tail_expect;
    uintptr_t f_name, label_id;   // the name call (x0 the strip's pane, x1 the id, x2 the text, w3 1, x4 0) and its id string
    uintptr_t cancel_site;        // inline, the item window's B path (x19 the window)
    uint32_t cancel_expect;
};

// In both versions strip_label sits on the `mov x4, xzr` right before the name call (1.4.3 main+0x2125db4, 1.2.1 main+0x1acd470),
// not on the bl itself: Quick Weapon Durability owns that bl, and the Recomp allows one patch per site. The hook only changes
// x2 and a stack slot, so it does the same work from one instruction earlier.
static const Addrs V143 = {
    "1.4.3",
    0xb9e5fc, 0x21786d0, 0x2178708, 0x2178c58, 0x2179c28, 0x20c716c, 0x20c71c4, 0x2183714, 0x2183774, 0x2125db4, 0x21829d4, 0x2183358,
    {0x47afa4, 0x47b0a8, 0x47b0c0, 0x47b0d8, 0x47b0f0},
    {0x2bb7e90, 0x2bb7e80, 0x2bb7ea0, 0x2bb7eb0, 0x2bb7ec0},
    {0xaa1303e0, 0x97fe6c29, 0xf940fa80, 0xf940fa80, 0x97ffe83c, 0x71000eff, 0x97ff34d7, 0x97fe9431, 0x97fe942e, 0xaa1f03e4,
     0x97fe979d, 0x97fe8cd2, 0x949cf3bb, 0x949cf376, 0x949cf378, 0x949cf376, 0x949cf374},
    0x3a81678, 0x395dff0,
    0x16fac0, 0x19f9d4, 0x282ed8, 0x6e8e88, 0x16fdcc, 0xc4a5f4, 0x406760, 0x21828c8, 0x2113788, 0x2113874, 0x2113774, 0xd3b420,
    0x21139b4, 0x2173d18, 0x2094520, 0x2094b08, 0x21287d8, 0x212882c, 0x2128848, 0x21266a0,
    0x21829cc, 0xb9408eb4, 0xd10483ff,
    0x2125dbc, 0xf85e03a8, 0xba1730, 0x2cb3214,
    0x2113530, 0xf9401a68,
};

static const Addrs V121 = {
    "1.2.1",
    0x2a27f44, 0x1b16a84, 0x1b16ac0, 0x1b1701c, 0x1b17ef0, 0x1a7f0f4, 0x1a7f14c, 0x1b20170, 0x1b201d0, 0x1acd470, 0x1b1f918, 0x19ad3d4,
    {0x2a26898, 0x2a26a58, 0x2a26a70, 0x2a26a88, 0x2a26aa0},
    {0x2b180a0, 0x2b18100, 0x2b18110, 0x2b18120, 0x2b18130},
    {0xaa1303e0, 0x940004b8, 0xf940fa80, 0xf940fa80, 0x97ffe94b, 0x71000eff, 0x97ff6c06, 0x97febe90, 0x97febe8d, 0xaa1f03e4,
     0x9400014d, 0x94048221, 0x9403c602, 0x9403c5aa, 0x9403c5a8, 0x9403c5a6, 0x9403c5a4},
    0x46cbc98, 0x462e3d8,
    0x80e6c4, 0x882864, 0x942fe8, 0xd44600, 0x80eb0c, 0x117e3dc, 0x7012ec, 0x19caf08, 0x1abd660, 0x1b17d78, 0x1b17d64, 0xd25064,
    0x1abd7f4, 0x1b1241c, 0x1a5a164, 0x1a5a784, 0x1acfbb0, 0x1acfc04, 0x1b1fe4c, 0x1acdc58,
    0x1b1f914, 0xb9408c14, 0xd10483ff,
    0x1acd478, 0xf85e03a8, 0xb519b0, 0x37935f9,
    0x1abd4c8, 0xf9401a68,
};

static const Addrs *const kVersions[] = {&V143, &V121};
static const Addrs *A;   // the table in use; set first thing in exl_main

// A game function by offset, called with integer/pointer arguments.
template<typename T> static inline uint64_t as_u64(T v) {
    if constexpr (__is_pointer(T)) return reinterpret_cast<uint64_t>(v);
    else return static_cast<uint64_t>(v);
}
template<typename... Args> static inline uint64_t call(uintptr_t off, Args... a) {
    using F = uint64_t (*)(decltype(as_u64(a))...);
    return reinterpret_cast<F>(G(off))(as_u64(a)...);
}


// A small formatter (%s, %d, %u, %x): newlib's printf and scanf bring 128-bit float code the port cannot run.
static size_t vfmt(char *out, size_t cap, const char *f, va_list ap) {
    size_t n = 0;
    auto put = [&](char ch) { if (n + 1 < cap) out[n] = ch; n++; };
    for (; *f; f++) {
        if (*f != '%') { put(*f); continue; }
        char k = *++f;
        if (k == 's') {
            for (const char *s = va_arg(ap, const char *); s && *s; s++) put(*s);
        } else if (k == 'd' || k == 'u' || k == 'x') {
            unsigned long v;
            if (k == 'd') {
                long d = va_arg(ap, int);
                if (d < 0) put('-'), d = -d;
                v = static_cast<unsigned long>(d);
            } else {
                v = va_arg(ap, unsigned);
            }
            char tmp[24];
            int t = 0, base = k == 'x' ? 16 : 10;
            do tmp[t++] = "0123456789abcdef"[v % base], v /= base; while (v);
            while (t) put(tmp[--t]);
        } else if (k) {
            put(k);
        } else {
            break;
        }
    }
    if (cap) out[n < cap ? n : cap - 1] = 0;
    return n < cap ? n : cap - 1;
}
static size_t fmt(char *out, size_t cap, const char *f, ...) {
    va_list ap;
    va_start(ap, f);
    size_t n = vfmt(out, cap, f, ap);
    va_end(ap);
    return n;
}

static void log(const char *f, ...);
static void log(const char *f, ...) {
    char line[256];
    size_t n = fmt(line, sizeof line, "armor sets: ");
    va_list ap;
    va_start(ap, f);
    vfmt(line + n, sizeof line - n, f, ap);
    va_end(ap);
    svcOutputDebugString(line, std::strlen(line));
}

static uint64_t now_ms() { return svcGetSystemTick() / 19200; }   // the system tick runs at 19.2 MHz

// ---------------------------------------------------------------------------------------------------------------- text
namespace nn::oe { struct LanguageCode { char s[8]; }; LanguageCode GetDesiredLanguage(); }

static const ArmorText *text() {
    static const ArmorText *t;
    if (!t) {
        nn::oe::LanguageCode lc = nn::oe::GetDesiredLanguage();
        char code[9] = {};
        std::memcpy(code, lc.s, 8);
        t = &kTexts[0];
        for (const ArmorText &e : kTexts)
            for (const char *c : e.code)
                if (c && !std::strcmp(c, code)) t = &e;
    }
    return t;
}

// A message the game's windows take: {char16 *text, u32 length, attributes -1}.
struct Msg { uint64_t text; uint32_t len, pad; uint64_t attr; };

static size_t utf8_to_utf16(const char *s, uint16_t *out, size_t cap) {
    size_t n = 0;
    const unsigned char *p = reinterpret_cast<const unsigned char *>(s);
    while (*p && n + 2 < cap) {
        uint32_t c = *p++;
        if (c >= 0xf0) c = (c & 7) << 18 | (p[0] & 0x3f) << 12 | (p[1] & 0x3f) << 6 | (p[2] & 0x3f), p += 3;
        else if (c >= 0xe0) c = (c & 15) << 12 | (p[0] & 0x3f) << 6 | (p[1] & 0x3f), p += 2;
        else if (c >= 0xc0) c = (c & 31) << 6 | (p[0] & 0x3f), p += 1;
        if (c >= 0x10000) c -= 0x10000, out[n++] = 0xd800 | (c >> 10), out[n++] = 0xdc00 | (c & 0x3ff);
        else out[n++] = static_cast<uint16_t>(c);
    }
    out[n] = 0;
    return n;
}

static uint64_t msg_make(uint16_t *buf, size_t cap, Msg *m, const char *utf8) {
    size_t n = utf8_to_utf16(utf8, buf, cap);
    *m = Msg{reinterpret_cast<uint64_t>(buf), static_cast<uint32_t>(n), 0, ~0ULL};
    return reinterpret_cast<uint64_t>(m);
}

// ---------------------------------------------------------------------------------------------------------------- state
#ifndef ARMOR_DEBUG
#define ARMOR_DEBUG 1   // 1 = diagnostic build: logs hook and pad events and writes debug.txt next to the sets file
#endif
static void dbg(const char *f, ...);
static void hit(int id, const char *name);
constexpr int NAME_LEN = 64, LIST_LEN = 150, WAIT_FRAMES = 60, SLOTS = 18, PAGE = 3;
constexpr uint32_t CMD_REGISTER = 0x40, CMD_SLOT = 0x41, CMD_MORE = 0x60, CMD_CLEAR = 0x61, CMD_CLEAR_YES = 0x62;
static_assert(CMD_SLOT + SLOTS <= CMD_MORE, "slot commands run into More");
static const uint32_t part_hash[3] = {0x05777012, 0xedb97ebf, 0xeecbbe92};   // head, upper, lower

static std::atomic<uint64_t> seen_ms;          // the last frame hook
static std::atomic<int> reg_item{-1};          // the item window's armour item, an index into the armour list
static std::atomic<int> reg_slot{-1};          // set chosen for it, for the next frame
static std::atomic<int> clear_req;             // all sets are to be emptied, on the next frame
static std::atomic<uint64_t> strip_screen;     // captured when the strip draws a tile
static std::atomic<int> strip_open;            // a weapon, shield or bow strip is open
static std::atomic<int> strip_req;             // from the pad: 1 show the sets, 2 back
static std::atomic<int> strip_sets;            // the strip shows sets
static std::atomic<int> strip_equip{-1};       // set picked on release, for the next frame
static int strip_n, strip_slot[SLOTS], strip_item[SLOTS];
static std::atomic<uint64_t> clamp_win;        // a window that changed size: its clamp runs again
static std::atomic<int> clamp_frames;
static int pick_page;                          // the picker's page, 0..SLOTS/PAGE-1
static std::atomic<uint64_t> picker_win;       // the item window while it shows the picker

// Versions that keep their patches out of the tile filler (see StripScreenHook) set the strip screen's type to 1 while the sets
// show, so the filler takes the shield path; the real type waits here and goes back when sets mode ends.
static std::atomic<int> type_saved{-1};   // the strip's real type while sets mode has it at 1
static void type_restore() {
    int t = type_saved.exchange(-1);
    uint64_t scr = strip_screen.load();
    if (t >= 0 && scr) M<uint32_t>(scr + 0x1b8) = static_cast<uint32_t>(t);
}

// ---------------------------------------------------------------------------------------------------------------- pads
// nn::hid's Npad states: the same layout for every style.
struct NpadState { int64_t sampling; uint64_t buttons; int32_t lx, ly, rx, ry; uint32_t attr, pad; };
constexpr uint64_t BTN_X = 1ull << 2, BTN_Y = 1ull << 3, BTN_R = 1ull << 7;

// While a weapon, shield or bow strip is open the R button switches between its items and the sets, and the game does not
// see it; while the sets show, X and Y (the strip's Sort and Drop) are taken too. The right stick is left alone.
static void pad_filter(NpadState *s, int n) {
    static std::atomic<int> latch;
    static uint64_t dbg_last;
    if (ARMOR_DEBUG && n > 0) {
        // a line every 5 s, and one at each press or release of R
        static uint64_t prev_buttons;
        bool edge = ((s[0].buttons ^ prev_buttons) & BTN_R) != 0;
        prev_buttons = s[0].buttons;
        if (edge || now_ms() - dbg_last > 5000) {
            dbg_last = now_ms();
            dbg("pad: n %d R %d buttons %x ry %d open %d sets %d age %d", n, (s[0].buttons & BTN_R) ? 1 : 0,
                static_cast<unsigned>(s[0].buttons), s[0].ry, strip_open.load(), strip_sets.load(),
                static_cast<int>(now_ms() - seen_ms.load()));
        }
    }
    if (n <= 0 || !strip_open.load() || now_ms() - seen_ms.load() > 1000) {
        // R held while the strip opens counts as already used: it has to be let go first
        latch.store(n > 0 && (s[0].buttons & BTN_R) ? 1 : 0);
        return;
    }
    if (!latch.load() && (s[0].buttons & BTN_R)) {
        strip_req.store(strip_sets.load() ? 2 : 1);   // 1 show the sets, 2 back
        latch.store(1);
    } else if (!(s[0].buttons & BTN_R)) {
        latch.store(0);
    }
    uint64_t take = BTN_R | (strip_sets.load() ? BTN_X | BTN_Y : 0);
    for (int i = 0; i < n; i++) s[i].buttons &= ~take;
}

template<int I> static uint64_t pad_read(NpadState *s, int count, const uint32_t &id) {
    static const char *const pn[5] = {"pad read: FullKey", "pad read: JoyDual", "pad read: JoyLeft", "pad read: JoyRight", "pad read: Handheld"};
    hit(12 + I, pn[I]);
    uint64_t r = call(A->pad_stub[I], s, count, &id);
    pad_filter(s, count);
    return r;
}

// ---------------------------------------------------------------------------------------------------------------- sets
static char sets[SLOTS][3][NAME_LEN];   // "" leaves that part alone
static bool loaded, sd_ok;
static const char *const SETS_DIR = "sd:/config/totk-armor-sets";
static const char *const SD_FILE = "sd:/config/totk-armor-sets/sets.txt";
// Without SD card access (emulators, a Switch: the game's permissions have none) the sets go into the game's cache
// storage, which it keeps mounted as "savc" and which needs no commit (the save data would, and a commit would also
// commit the game's own unfinished writes).
static const char *const CACHE_FILE = "savc:/armor-sets.txt";
static const char *sets_file;
static uint8_t scratch[0x80] __attribute__((aligned(16)));

static const char *pick_file() {
    if (!sets_file) {
        sd_ok = R_SUCCEEDED(nn::fs::MountSdCard("sd"));
        sets_file = sd_ok ? SD_FILE : CACHE_FILE;
        log("sets are kept in %s", sets_file);
    }
    return sets_file;
}

static void sets_load() {
    if (loaded) return;
    loaded = true;
    const char *file = pick_file();
    nn::fs::FileHandle h;
    if (R_FAILED(nn::fs::OpenFile(&h, file, nn::fs::OpenMode_Read))) {
        log("no sets yet (%s)", file);
        return;
    }
    static char buf[SLOTS * 4 * (NAME_LEN + 2) + 64];
    long size = 0;
    nn::fs::GetFileSize(&size, h);
    if (size > static_cast<long>(sizeof buf) - 1) size = sizeof buf - 1;
    nn::fs::ReadFile(h, 0, buf, size);
    nn::fs::CloseFile(h);
    buf[size] = 0;
    int n = 0;
    for (char *line = buf; *line;) {
        char *end = line;
        while (*end && *end != '\n') end++;
        char *next = *end ? end + 1 : end;
        *end = 0;
        // "<slot> <head> <upper> <lower>", "." for a part left alone
        char *tok[4];
        int k = 0;
        for (char *q = line; *q && k < 4;) {
            while (*q == ' ' || *q == '\t' || *q == '\r') *q++ = 0;
            if (!*q) break;
            tok[k++] = q;
            while (*q && *q != ' ' && *q != '\t' && *q != '\r') q++;
        }
        line = next;
        if (k != 4) continue;
        int d = 0;
        for (const char *q = tok[0]; *q >= '0' && *q <= '9'; q++) d = d * 10 + (*q - '0');
        d -= 1;
        if (d < 0 || d >= SLOTS) continue;
        for (int s = 0; s < 3; s++) fmt(sets[d][s], NAME_LEN, "%s", std::strcmp(tok[s + 1], ".") ? tok[s + 1] : "");
        n++;
    }
    log("%d sets read from %s", n, file);
}

static void sets_store() {
    const char *file = pick_file();
    static char buf[SLOTS * 4 * (NAME_LEN + 2) + 64];
    size_t len = 0;
    for (int d = 0; d < SLOTS; d++) {
        char (*p)[NAME_LEN] = sets[d];
        if (p[0][0] || p[1][0] || p[2][0])
            len += fmt(buf + len, sizeof buf - len, "%d %s %s %s\n", d + 1, p[0][0] ? p[0] : ".",
                                 p[1][0] ? p[1] : ".", p[2][0] ? p[2] : ".");
    }
    if (sd_ok) {
        nn::fs::CreateDirectory("sd:/config");
        nn::fs::CreateDirectory(SETS_DIR);
    }
    nn::fs::DeleteFile(file);
    nn::fs::FileHandle h;
    if (R_FAILED(nn::fs::CreateFile(file, len)) || R_FAILED(nn::fs::OpenFile(&h, file, nn::fs::OpenMode_Write))) {
        log("cannot write %s", file);
        return;
    }
    nn::fs::WriteFile(h, 0, buf, len, nn::fs::WriteOption::CreateOption(nn::fs::WriteOptionFlag_Flush));
    nn::fs::CloseFile(h);
}

// ---------------------------------------------------------------------------------------------------------------- diagnostics
// With ARMOR_DEBUG the events go to the log and, as the whole text so far, to debug.txt beside the sets file.
static char dbg_buf[6144];
static size_t dbg_len;
static void dbg(const char *f, ...) {
    if (!ARMOR_DEBUG) return;
    char line[200];
    va_list ap;
    va_start(ap, f);
    size_t n = vfmt(line, sizeof line, f, ap);
    va_end(ap);
    log("%s", line);
    if (dbg_len + n + 2 >= sizeof dbg_buf) return;
    std::memcpy(dbg_buf + dbg_len, line, n);
    dbg_len += n;
    dbg_buf[dbg_len++] = '\n';
    pick_file();
    const char *file = sd_ok ? "sd:/config/totk-armor-sets/debug.txt" : "savc:/armor-debug.txt";
    if (sd_ok) {
        nn::fs::CreateDirectory("sd:/config");
        nn::fs::CreateDirectory(SETS_DIR);
    }
    nn::fs::DeleteFile(file);
    nn::fs::FileHandle h;
    if (R_FAILED(nn::fs::CreateFile(file, dbg_len)) || R_FAILED(nn::fs::OpenFile(&h, file, nn::fs::OpenMode_Write))) return;
    nn::fs::WriteFile(h, 0, dbg_buf, dbg_len, nn::fs::WriteOption::CreateOption(nn::fs::WriteOptionFlag_Flush));
    nn::fs::CloseFile(h);
}

// The first time each hook runs.
static void hit(int id, const char *name) {
    static bool seen[24];
    if (!ARMOR_DEBUG || id < 0 || id >= 24 || seen[id]) return;
    seen[id] = true;
    dbg("hook runs: %s", name);
}

// ---------------------------------------------------------------------------------------------------------------- game data
struct Ctx { uint64_t mgr, top, eu; };

static bool ctx_get(Ctx *x) {
    uint64_t p = LD64(G(A->var_player)), g = LD64(G(A->slot_gamedata));
    if (!p || !g) return false;
    x->mgr = LD64(g);
    x->eu = LD64(p + 0x480);
    uint32_t pouch = LD32(p + 0x188);
    x->top = p + 8 + (pouch < 2 ? pouch * 0xc0 : 0) + 0x40;
    if (!x->mgr || !x->eu) return false;
    std::memset(scratch, 0, 16);
    return call(A->f_read, x->mgr, scratch, x->top, 0x07d8b094u) & 1;
}

static bool worn_get(const Ctx *x, int part, int32_t *out) {
    uintptr_t m = reinterpret_cast<uintptr_t>(scratch);
    M<uint32_t>(m + 0x20) = 0xffffffff;
    if (!(call(A->f_worn, x->mgr, m + 0x20, m, part_hash[part]) & 1)) return false;
    *out = static_cast<int32_t>(LD32(m + 0x20));
    return true;
}

static bool item_name(const Ctx *x, int i, char *out) {
    uintptr_t m = reinterpret_cast<uintptr_t>(scratch);
    std::memset(scratch + 0x40, 0, 0x30);
    if (!(call(A->f_elem, x->mgr, m + 0x40, x->top, 0x4290322eu, static_cast<uint32_t>(i)) & 1)) return false;
    if (!(call(A->f_str, x->mgr, m + 0x60, m + 0x40, 0x25efa387u) & 1)) return false;
    const char *s = reinterpret_cast<const char *>(LD64(m + 0x60));
    if (!s || !*s) return false;
    fmt(out, NAME_LEN, "%s", s);
    return true;
}

static int item_find(const Ctx *x, const char *name) {
    char n[NAME_LEN];
    for (int i = 0; i < LIST_LEN; i++)
        if (item_name(x, i, n) && !std::strcmp(n, name)) return i;
    return -1;
}

static struct { int active, frames, want[3], need[3]; } job;

static void set_equip(const Ctx *x, int d) {
    int change = 0;
    for (int s = 0; s < 3; s++) {
        job.need[s] = 0;
        int32_t cur;
        if (!sets[d][s][0] || !worn_get(x, s, &cur)) continue;
        int want = item_find(x, sets[d][s]);
        if (want < 0) {
            log("%s is not in the inventory; that part stays", sets[d][s]);
        } else if (want != cur) {
            call(A->f_write, x->mgr, static_cast<uint32_t>(want), scratch, part_hash[s]);   // queued GameData write
            job.need[s] = 1, job.want[s] = want, change = 1;
        }
    }
    job.active = change, job.frames = 0;
    log("set %d %s", d + 1, change ? "put on" : "already worn");
}

// Each queued write is applied once the game took it: the player's EquipmentUser re-reads that slot.
static void job_step(const Ctx *x) {
    int left = 0;
    for (int s = 0; s < 3; s++) {
        int32_t cur;
        if (!job.need[s]) continue;
        if (worn_get(x, s, &cur) && cur == job.want[s]) {
            call(A->f_equip, x->eu, static_cast<uint32_t>(9 + s));
            job.need[s] = 0;
        } else {
            left = 1;
        }
    }
    if (left && ++job.frames > WAIT_FRAMES) {
        log("the game did not take the change in time");
        left = 0;
    }
    job.active = left;
}

// A piece goes to the part its name ends with.
static void set_register(const Ctx *x, int d, int item) {
    static const char *const part[3] = {"_Head", "_Upper", "_Lower"};
    char n[NAME_LEN];
    if (item < 0 || !item_name(x, item, n)) return;
    size_t len = std::strlen(n);
    for (int s = 0; s < 3; s++) {
        size_t l = std::strlen(part[s]);
        if (len > l && !std::strcmp(n + len - l, part[s])) {
            fmt(sets[d][s], NAME_LEN, "%s", n);
            sets_store();
            log("set %d %s = %s", d + 1, part[s] + 1, n);
            return;
        }
    }
    log("%s is not a head, upper or lower piece", n);
}

// ---------------------------------------------------------------------------------------------------------------- strip
// The strip's Sort hint and sort box mean nothing for sets: hidden while the sets show (bit 0 of +0x58 is a pane's
// visibility) and put back as they were.
static uint64_t hint_pane[2];
static uint8_t hint_shown[2];
static int hints_hidden;

static void hints_find(uint64_t scr) {
    static const char *const name[2] = {"Pa_Guide_01", "Pa_SortWindow_00"};
    for (int i = 0; i < 2; i++) {
        hint_pane[i] = call(A->f_pane, LD64(scr + 0x28), name[i]);   // pane by name
        if (hint_pane[i]) hint_shown[i] = M<uint8_t>(hint_pane[i] + 0x58) & 1;
    }
    hints_hidden = 1;
}

static void hints_update() {
    if (!hints_hidden) return;
    int on = strip_sets.load();
    for (int i = 0; i < 2; i++) {
        if (!hint_pane[i]) continue;
        uint8_t &f = M<uint8_t>(hint_pane[i] + 0x58);
        f = static_cast<uint8_t>((f & 0xfe) | (on ? 0 : hint_shown[i]));
    }
    hints_hidden = on;
}

static void strip_switch(const Ctx *x, uint64_t scr, bool to_sets) {
    if (to_sets) {
        strip_n = 0;
        for (int d = 0; d < SLOTS; d++) {
            int item = -1;
            for (int s = 0; s < 3 && item < 0; s++)
                if (sets[d][s][0]) item = item_find(x, sets[d][s]);
            if (item >= 0) strip_slot[strip_n] = d, strip_item[strip_n] = item, strip_n++;
        }
        // The strip's list keeps its old tile count when asked for more than it holds ([list+0x68]); tile 0 is the
        // empty one.
        int cap = static_cast<int>(LD32(LD64(LD64(scr + 0x1a8) + 0x50) + 0x68)) - 1;
        if (strip_n > cap) log("the strip holds %d sets; %d registered", cap, strip_n), strip_n = cap > 0 ? cap : 0;
        if (!strip_n) return;
        hints_find(scr);
    }
    // The reopen writes its type argument into the screen and sets the strip up for that type (what it counts, how its tiles
    // draw), so it runs with the real type; the type is turned to 1 only once it has returned. Turning it back goes first.
    if (A->screen_site && !to_sets) type_restore();
    strip_sets.store(to_sets);
    uint32_t type = LD32(scr + 0x1b8);
    call(A->f_reopen, scr, type);   // the strip opens again with the new tiles
    if (A->screen_site && to_sets) {
        type_saved.store(static_cast<int>(type));
        M<uint32_t>(scr + 0x1b8) = 1;   // from here the tile filler takes the shield path, as the old strip_type hook forced
    }
}

// ---------------------------------------------------------------------------------------------------------------- hooks
HOOK_DEFINE_INLINE(FrameHook) {
    static void Callback(exl::hook::InlineCtx *) {
        hit(0, "frame (main loop)");
        seen_ms.store(now_ms());
        int clamp = clamp_frames.load();
        if (clamp > 0) {
            clamp_frames.store(clamp - 1);
            if (clamp == 1) M<uint8_t>(clamp_win.load() + 0x80) = 1;
        }
        uint64_t scr = strip_screen.load();
        int open = 0;
        if (scr) {
            open = M<uint8_t>(scr + 0x16e) == 2 && LD32(scr + 0x1b8) <= 2;
            if (M<uint8_t>(scr + 0x1d8)) strip_sets.store(0);   // closed: the next one opens normally
            if (!strip_sets.load()) type_restore();
            else if (A->screen_site && type_saved.load() >= 0) M<uint32_t>(scr + 0x1b8) = 1;   // nothing but the reopen changes it
        }
        if (ARMOR_DEBUG) {
            static int last_open = -1;
            if (open != last_open) {
                last_open = open;
                dbg("strip open %d (screen %s, state %d, type %d)", open, scr ? "set" : "none",
                    scr ? static_cast<int>(M<uint8_t>(scr + 0x16e)) : -1, scr ? static_cast<int>(LD32(scr + 0x1b8)) : -1);
            }
        }
        strip_open.store(open);
        hints_update();
        int req = strip_req.exchange(0), pick = strip_equip.exchange(-1);
        int reg = reg_slot.exchange(-1), clear = clear_req.exchange(0);
        if (!open || req == 2 - strip_sets.load()) req = 0;   // 1 to the sets, 2 back: dropped when already there
        if (!req && pick < 0 && reg < 0 && !clear && !job.active) return;
        Ctx x;
        if (!ctx_get(&x)) return;
        sets_load();
        if (clear) {
            std::memset(sets, 0, sizeof sets);
            sets_store();
            log("all sets cleared");
        }
        if (reg >= 0) set_register(&x, reg, reg_item.load());
        if (req) strip_switch(&x, scr, req == 1);
        if (pick >= 0) set_equip(&x, pick);
        if (job.active) job_step(&x);
    }
};

// The item window's rows. setButton(win, row, command, text) labels a row (text 0: the game's own label for the
// command); the second call enables it.
static uint16_t row_text[4][48];
static Msg row_msg[4];

static void row_set(uint64_t win, int row, uint32_t command, uint64_t text) {
    call(A->f_setrow, win, static_cast<uint32_t>(row), command, text);
    call(A->f_setrow2, win, static_cast<uint32_t>(row), 1u);
}

static void picker_fill(uint64_t win) {
    for (int i = 0; i < PAGE; i++) {
        char t[64];
        int d = pick_page * PAGE + i;
        fmt(t, sizeof t, text()->set_fmt, d + 1);
        row_set(win, i, CMD_SLOT + d, msg_make(row_text[i], 48, &row_msg[i], t));
    }
    row_set(win, PAGE, CMD_MORE, msg_make(row_text[PAGE], 48, &row_msg[PAGE], text()->more));
}

// main+0x21786d0, the armour branch's setPattern(win, 0): the four-row frame (2) when the layout has four rows.
static void rows_frame(uint64_t win, uint32_t frame) {
    hit(1, "rows_frame");
    call(A->f_pattern, win, LD32(win + 0x48) >= 4 ? 2u : frame);   // else the game's two rows stay
}

// main+0x2178708: the armour branch of the item window filler (x20 the screen, w21 the item); only notes it. The
// game then sets its shared rows (Equip/Remove, Cancel) and arrives at 0x2178c58, where RowsTailHook relabels them.
static std::atomic<int> armour_rows;
HOOK_DEFINE_INLINE(RowsHook) {
    static void Callback(exl::hook::InlineCtx *ctx) {
        hit(2, "rows (armour item window)");
        reg_item.store(static_cast<int>(ctx->W[21]));
        armour_rows.store(1);
    }
};

HOOK_DEFINE_INLINE(RowsTailHook) {   // main+0x2178c58, every category's tail (x20 the screen, w24 the category)
    static void Callback(exl::hook::InlineCtx *ctx) {
        hit(3, "rows_tail");
        // Only an armour window (category 4, the filler's jump table index, kept in w24 from its x2): the flag alone
        // let the rows reach a weapon window.
        picker_win.store(0);
        if (!armour_rows.exchange(0) || ctx->W[24] != 4) return;
        uint64_t win = LD64(ctx->X[20] + 0x1f0);
        // [win+0x48] is the number of button rows the window's layout has (setButton caps the row with it).
        if (LD32(win + 0x48) < 4) {
            static bool told;
            if (!told) log("the item window has %u rows: no Register row", LD32(win + 0x48)), told = true;
            return;
        }
        row_set(win, 1, CMD_REGISTER, msg_make(row_text[0], 48, &row_msg[0], text()->reg));
        row_set(win, 2, CMD_CLEAR, msg_make(row_text[1], 48, &row_msg[1], text()->clear));
        row_set(win, 3, 0, 0);   // Cancel
    }
};

// main+0x2179c28: the window's command handler (x0 the screen, w1 the command); returning 1 closes the window.
static uint64_t cmd_handler(uint64_t screen, uint32_t cmd) {
    hit(4, "cmd (item window command)");
    uint64_t win = LD64(screen + 0x1f0);
    picker_win.store(0);
    if (cmd == CMD_REGISTER || cmd == CMD_MORE) {
        pick_page = cmd == CMD_MORE ? (pick_page + 1) % (SLOTS / PAGE) : 0;
        picker_fill(win);
        picker_win.store(win);
        call(A->f_win_a, win, 0u);
        call(A->f_cursor, win, cmd == CMD_MORE ? static_cast<uint32_t>(PAGE) : 0u);   // cursor: More stays on More
        return 0;
    }
    if (cmd == CMD_CLEAR) {   // asks first, with the cursor on Cancel
        call(A->f_pattern, win, 0u);   // the two-row frame
        row_set(win, 0, CMD_CLEAR_YES, msg_make(row_text[0], 48, &row_msg[0], text()->clear_yes));
        row_set(win, 1, 0, 0);
        call(A->f_win_a, win, 0u);
        call(A->f_cursor, win, 1u);
        clamp_win.store(win);
        clamp_frames.store(3);
        return 0;
    }
    if (cmd == CMD_CLEAR_YES) {
        clear_req.store(1);
        return 1;
    }
    if (cmd >= CMD_SLOT && cmd < CMD_SLOT + SLOTS) {
        reg_slot.store(static_cast<int>(cmd - CMD_SLOT));
        return 1;
    }
    return call(A->f_cmd, screen, cmd);
}

HOOK_DEFINE_INLINE(StripTypeHook) {   // main+0x20c716c `cmp w23, #3`: w23 the strip type, x22 the screen
    static void Callback(exl::hook::InlineCtx *ctx) {
        hit(5, "strip_type (strip screen seen)");
        strip_screen.store(ctx->X[22]);
        if (strip_sets.load()) ctx->W[23] = 1;   // the shield path draws the tiles
    }
};

// main+0x20c71c4: a shield tile; in sets mode an armour tile picturing set i (-1: the empty tile).
static void strip_tile(uint64_t a0, uint64_t a1, int32_t i, uint64_t a3) {
    hit(6, "strip_tile");
    if (!strip_sets.load()) {
        call(A->f_tile, a0, a1, static_cast<uint32_t>(i), a3);
        return;
    }
    int item = i >= 0 && i < strip_n ? strip_item[i] : -1;
    M<uint8_t>(a3) = 0;
    call(A->f_itemtile, a0, a1, static_cast<uint32_t>(item), a3);
}

// Both versions keep their patches out of the tile filler: they leave screen_site set, and do not patch inside the tile filler at all, since Material Columns hooks its entry.
// The screen comes from the strip screen's per-frame update instead, the shield tile function is hooked at its entry, and
// sets mode makes the filler take the shield path by setting the screen's type to 1 for as long as the sets show.
HOOK_DEFINE_INLINE(StripScreenHook) {   // x19 the strip screen; runs each frame a strip is open
    static void Callback(exl::hook::InlineCtx *ctx) {
        hit(5, "strip_screen (strip screen seen)");
        strip_screen.store(ctx->X[19]);
    }
};

HOOK_DEFINE_TRAMPOLINE(StripTileEntryHook) {   // entry of the shield tile function (same arguments as strip_tile)
    static uint64_t Callback(uint64_t a0, uint64_t a1, int32_t i, uint64_t a3) {
        if (!strip_sets.load() || !strip_open.load()) return Orig(a0, a1, i, a3);
        hit(6, "strip_tile (entry)");
        int item = i >= 0 && i < strip_n ? strip_item[i] : -1;
        M<uint8_t>(a3) = 0;
        return call(A->f_itemtile, a0, a1, static_cast<uint32_t>(item), a3);
    }
};

static void strip_count(uint64_t a0, uint32_t n) {
    hit(7, "strip_count");
#if ARMOR_DEBUG
    {   // the strip's list: its capacity (+0x68) decides whether a count above it is taken (+0x88 is the count it keeps)
        uint64_t list = LD64(a0 + 0x50);
        dbg("strip count: game %u, sets %d (%d on), list capacity %u, kept %u", n, strip_sets.load() ? 1 : 0, strip_n, LD32(list + 0x68),
            LD32(list + 0x88));
    }
#endif
    call(A->f_count, a0, strip_sets.load() ? static_cast<uint32_t>(strip_n + 1) : n);
#if ARMOR_DEBUG
    dbg("strip count after: list capacity %u, kept %u", LD32(LD64(a0 + 0x50) + 0x68), LD32(LD64(a0 + 0x50) + 0x88));
#endif
}
static void strip_cursor(uint64_t a0, uint32_t t) { hit(8, "strip_cursor"); call(A->f_firstcur, a0, strip_sets.load() ? 1u : t); }

// main+0x21829d4: the strip's per-frame cursor read shows the Drop hint on an item tile; in sets mode it reads the
// empty tile, so the game hides the hint itself.
static uint64_t strip_hint(uint64_t strip) { hit(9, "strip_hint"); return strip_sets.load() ? 0 : call(A->f_hint, strip); }

// main+0x2183358: the strip closing applies its selection; in sets mode the set under the cursor goes on by the next
// frame instead, and the weapon, shield or bow stays.
static void strip_apply(uint64_t strip, uint32_t flag) {
    hit(10, "strip_apply");
    if (!strip_sets.exchange(0)) {
        type_restore();
        call(A->f_apply, strip, flag);
        return;
    }
    type_restore();
    uint32_t tile = LD32(LD64(strip + 0x50) + 0x8c);
    if (tile >= 1 && static_cast<int>(tile) <= strip_n) strip_equip.store(strip_slot[tile - 1]);
}

// B in the item window (main+0x2113530 on 1.4.3). The game disables the visible rows and clicks the one whose command is 0
// (Cancel); the picker's rows are three sets and More, so nothing was clicked and the window stayed open with every
// row off (soft-lock). For the picker the More row (row PAGE) carries command 0 into that click: the handler then
// gets the game's Cancel and the window closes as usual.
HOOK_DEFINE_INLINE(WindowCancelHook) {
    static void Callback(exl::hook::InlineCtx *ctx) {
        uint64_t win = ctx->X[19];
        if (!win || win != picker_win.load() || LD32(win + 0x48) <= PAGE) return;
        uint64_t rows = LD64(win + 0x50);
        for (int r = 0; r <= PAGE; r++)
            if (LD32(rows + r * 16) == 0) return;   // a Cancel row is there after all
        if (LD32(rows + PAGE * 16) != CMD_MORE) return;
        M<uint32_t>(rows + PAGE * 16) = 0;
        picker_win.store(0);
    }
};

static uint16_t label_text[64];
static Msg label_msg;
HOOK_DEFINE_INLINE(StripLabelHook) {   // on the `mov x4, xzr` before the name call (x19 the strip, x2 the name)
    static void Callback(exl::hook::InlineCtx *ctx) {
        hit(11, "strip_label");
        uint64_t scr = strip_screen.load();
        if (!strip_sets.load() || !scr || ctx->X[19] != LD64(scr + 0x1a8)) return;
        static const char none[1] = {0};
        int tile = static_cast<int32_t>(LD32(LD64(ctx->X[19] + 0x50) + 0x8c));
        // The line under the name (Pa_GripEssence_00) comes from the game's item behind the tile; empty hides it.
        M<uint64_t>(ctx->X[29] - 0x20) = reinterpret_cast<uint64_t>(none);
        if (tile >= 1 && tile <= strip_n) {
            char t[64];
            fmt(t, sizeof t, text()->strip_fmt, strip_slot[tile - 1] + 1);
            ctx->X[2] = msg_make(label_text, 64, &label_msg, t);
        }
    }
};

HOOK_DEFINE_INLINE(StripLabelTailHook) {   // after the name call; x19 the strip. Tiles past the real items skip the call.
    static void Callback(exl::hook::InlineCtx *ctx) {
        hit(12, "strip_label (tail)");
        uint64_t scr = strip_screen.load();
        if (!strip_sets.load() || !scr || ctx->X[19] != LD64(scr + 0x1a8)) return;
        int tile = static_cast<int32_t>(LD32(LD64(ctx->X[19] + 0x50) + 0x8c));
        if (tile < 1 || tile > strip_n) return;
        static const char none[1] = {0};
        M<uint64_t>(ctx->X[29] - 0x20) = reinterpret_cast<uint64_t>(none);
        char t[64];
        fmt(t, sizeof t, text()->strip_fmt, strip_slot[tile - 1] + 1);
        uint64_t msg = msg_make(label_text, 64, &label_msg, t);
        call(A->f_name, LD64(ctx->X[19] + 0x20), G(A->label_id), msg, 1u, 0ull);
    }
};

static void bl_to(uintptr_t off, void *fn) {
    exl::patch::CodePatcher p(off);
    p.BranchLinkInst(fn);
}


// The sites of one table, in the order of its expect[] words.
static void table_sites(const Addrs &t, uintptr_t (&o)[17]) {
    const uintptr_t h[12] = {t.loop, t.rows_frame, t.rows, t.rows_tail, t.cmd, t.strip_type, t.strip_tile, t.strip_count,
                             t.strip_cursor, t.strip_label, t.strip_hint, t.strip_apply};
    for (int i = 0; i < 12; i++) o[i] = h[i];
    for (int i = 0; i < 5; i++) o[12 + i] = t.pad_call[i];
}

static bool site_ok(const Addrs &t, int i, uintptr_t off) {
    return M<uint32_t>(G(off)) == t.expect[i];
}

static bool extra_ok(const Addrs &t) {
    if (!t.screen_site) return true;
    return M<uint32_t>(G(t.screen_site)) == t.screen_expect && M<uint32_t>(G(t.f_tile)) == t.tile_entry_expect &&
           (!t.label_tail || M<uint32_t>(G(t.label_tail)) == t.label_tail_expect) &&
           (!t.cancel_site || M<uint32_t>(G(t.cancel_site)) == t.cancel_expect);
}

static const char *const site_name[17] = {"loop", "rows_frame", "rows", "rows_tail", "cmd", "strip_type", "strip_tile",
    "strip_count", "strip_cursor", "strip_label", "strip_hint", "strip_apply",
    "pad FullKey", "pad JoyDual", "pad JoyLeft", "pad JoyRight", "pad Handheld"};

// Picks the version whose patch sites all hold the instructions that version has. Nothing matching means another game
// version or another mod patching the same spot: the mod then installs nothing instead of crashing the game.
static const Addrs *detect() {
    for (const Addrs *t : kVersions) {
        uintptr_t o[17];
        table_sites(*t, o);
        bool ok = true;
        for (int i = 0; i < 17 && ok; i++) ok = site_ok(*t, i, o[i]);
        if (ok && extra_ok(*t)) return t;
    }
    // log the mismatches against each table, to tell which sites differ
    for (const Addrs *t : kVersions) {
        uintptr_t o[17];
        table_sites(*t, o);
        int bad = 0;
        for (int i = 0; i < 17; i++) bad += !site_ok(*t, i, o[i]);
        bad += !extra_ok(*t);
        log("not TotK %s: %d of 17 patch sites differ", t->name, bad);
        if (bad > 3) continue;   // a table that is clearly the wrong version stays quiet
        for (int i = 0; i < 17; i++) {
            if (!site_ok(*t, i, o[i]))
                log("  %s at main+%x: expected %x, found %x", site_name[i], static_cast<unsigned>(o[i]), t->expect[i],
                    M<uint32_t>(G(o[i])));
        }
    }
    log("no supported game version found; nothing installed");
    return nullptr;
}

extern "C" void exl_main(void *, void *) {
    exl::hook::Initialize();
    main_base = exl::util::modules::GetTargetStart();
    A = detect();
    if (!A) return;

    FrameHook::InstallAtOffset(A->loop);
    bl_to(A->rows_frame, reinterpret_cast<void *>(rows_frame));                         // the four-row frame
    RowsHook::InstallAtOffset(A->rows);
    RowsTailHook::InstallAtOffset(A->rows_tail);
    if (A->cancel_site) WindowCancelHook::InstallAtOffset(A->cancel_site);
    bl_to(A->cmd, reinterpret_cast<void *>(cmd_handler));
    if (A->label_tail) StripLabelTailHook::InstallAtOffset(A->label_tail);
    if (A->screen_site) {
        StripScreenHook::InstallAtOffset(A->screen_site);
        StripTileEntryHook::InstallAtOffset(A->f_tile);
    } else {
        StripTypeHook::InstallAtOffset(A->strip_type);
        bl_to(A->strip_tile, reinterpret_cast<void *>(strip_tile));
    }
    bl_to(A->strip_count, reinterpret_cast<void *>(strip_count));
    bl_to(A->strip_cursor, reinterpret_cast<void *>(strip_cursor));
    StripLabelHook::InstallAtOffset(A->strip_label);
    bl_to(A->strip_hint, reinterpret_cast<void *>(strip_hint));
    bl_to(A->strip_apply, reinterpret_cast<void *>(strip_apply));
    bl_to(A->pad_call[0], reinterpret_cast<void *>(pad_read<0>));
    bl_to(A->pad_call[1], reinterpret_cast<void *>(pad_read<1>));
    bl_to(A->pad_call[2], reinterpret_cast<void *>(pad_read<2>));
    bl_to(A->pad_call[3], reinterpret_cast<void *>(pad_read<3>));
    bl_to(A->pad_call[4], reinterpret_cast<void *>(pad_read<4>));
    log("plugin ready for TotK %s (game language %s)", A->name, "set at first use");
}

extern "C" NORETURN void exl_exception_entry() { EXL_ABORT("Default exception handler called!"); }
