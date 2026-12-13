// UI1 probe, not a feature: checks the menu API facts in docs out/reports/UI1.md at runtime.
// Wraps OpUseMacro evaluation (0x821C4490) and logs "ui1:" lines to the game log.

#include <cstdint>
#include <cstring>
#include <string>
#include <unordered_map>

#include <fmt/format.h>

#include <rex/cvar.h>
#include <rex/hook.h>
#include <rex/logging.h>
#include <rex/memory/utils.h>
#include <rex/ppc/context.h>
#include <rex/ppc/func.h>
#include <rex/system/kernel_state.h>
#include <rex/system/xmemory.h>

REXCVAR_DEFINE_BOOL(ui1_probe, false, "Debug", "Run the UI1 menu probe (log only, adds one test item).");

namespace {

using rex::memory::load_and_swap;
using rex::memory::store_and_swap;

constexpr uint32_t kCurrentMacro = 0x826AE584;  // set by OpUseMacro to the macro it enters
constexpr uint32_t kPoolTable = 0x826F4264;
constexpr uint32_t kVtScriptReference = 0x820DF750;
constexpr uint32_t kVtScriptStructure = 0x820E1038;
constexpr uint32_t kVtStringInfo = 0x820DD548;

uint8_t* g_base = nullptr;
// Walks follow script data that may hold non-pointers; an unmapped read faults forever.
bool Mapped(uint32_t a) {
  static std::unordered_map<uint32_t, bool> pages;  // only positive answers are kept
  const uint32_t page = a & ~0xFFFu;
  if (pages.count(page)) return true;
  auto* mem = rex::system::kernel_state()->memory();
  auto* heap = mem->LookupHeap(page);
  uint32_t protect = 0;
  if (!heap || !heap->QueryProtect(page, &protect) || !(protect & rex::memory::kMemoryProtectRead)) return false;
  pages[page] = true;
  return true;
}
bool Valid(uint32_t a) {
  return ((a >= 0x40000000 && a < 0x50000000) || (a >= 0x80000000 && a < 0xE0000000)) && Mapped(a);
}
uint32_t U32(uint32_t a) { return Valid(a) && (a & 3) == 0 ? load_and_swap<uint32_t>(g_base + a) : 0; }
std::string Str(uint32_t a) {
  if (!Valid(a)) return {};
  const char* p = reinterpret_cast<const char*>(g_base + a);
  return std::string(p, strnlen(p, 96));
}
std::string Name(uint32_t obj) { return obj ? Str(U32(obj + 8)) : std::string(); }
std::string Text16(uint32_t a) {
  std::string s;
  for (int i = 0; Valid(a) && i < 64; ++i) {
    uint16_t c = load_and_swap<uint16_t>(g_base + a + 2 * i);
    if (!c) break;
    s += c < 128 ? char(c) : '?';
  }
  return s;
}

// Members of a ScriptStructure; stored in reverse definition order, so look them up by name.
uint32_t Member(uint32_t s, const char* name) {
  if (!s || U32(s) != kVtScriptStructure) return 0;
  uint32_t list = U32(s + 0x18), n = U32(list + 8), arr = U32(list + 0x14);
  for (uint32_t i = 0; i < n && i < 512; ++i) {
    uint32_t m = U32(arr + 4 * i);
    if (Name(m) == name) return m;
  }
  return 0;
}
uint32_t Target(uint32_t ref) { return ref ? U32(ref + 0x1C) : 0; }
uint32_t SetList(uint32_t set) { return set ? U32(set + 0x18) : 0; }
uint32_t SetCount(uint32_t set) { return U32(SetList(set) + 8); }
uint32_t SetAt(uint32_t set, uint32_t i) { return U32(U32(SetList(set) + 0x14) + 4 * i); }
std::string TitleOf(uint32_t def) { return Name(Target(Member(def, "title"))); }

void Call(PPCContext& ctx, uint8_t* base, uint32_t fn) { rex::runtime::ResolveIndirectFunction(fn)(ctx, base); }

uint32_t g_root = 0;  // the "menu control data" ScriptStructure
uint32_t g_scratch = 0;
std::unordered_map<uint32_t, int> g_op_kind;  // 1 accept, 2 dpad override, 3 back, 0 other
std::unordered_map<uint32_t, bool> g_patched;

uint32_t FindRoot() {
  // ScriptReference "menu control data" in the global package; its target is the live structure.
  for (uint32_t a = 0xA0000000; a < 0xC0000000; a += 4) {
    if ((a & 0xFFF) == 0 && !Mapped(a)) {
      a += 0xFFC;
      continue;
    }
    if (load_and_swap<uint32_t>(g_base + a) != kVtScriptReference) continue;
    uint32_t np = load_and_swap<uint32_t>(g_base + a + 8);
    if (np < 0x80000000 || Str(np) != "menu control data") continue;
    uint32_t t = load_and_swap<uint32_t>(g_base + a + 0x1C);
    if (t && U32(t) == kVtScriptStructure) {
      REXLOG_INFO("ui1: menu control data ref {:08X} -> struct {:08X} ({})", a, t, Name(t));
      return t;
    }
  }
  return 0;
}

std::string VarName(uint32_t obj) {
  std::string s = Name(obj);
  if (s.rfind("create variable", 0) == 0) return Str(U32(obj + 0x1C));
  return s;
}
std::string LastInStack(uint32_t stack) {
  uint32_t n = U32(stack + 0xC), arr = U32(stack + 0x14);
  return n && n < 64 ? VarName(U32(arr + 4 * (n - 1))) : std::string();
}
int Classify(uint32_t op) {
  auto it = g_op_kind.find(op);
  if (it != g_op_kind.end()) return it->second;
  int kind = 0;
  uint32_t stack = U32(op + 0x1C), n = U32(stack + 0xC), arr = U32(stack + 0x14);
  if (n && n < 64) {
    uint32_t first = U32(arr);
    std::string last = Name(first).rfind("for each", 0) == 0 ? LastInStack(U32(first + 0x20)) : LastInStack(stack);
    kind = last == "button action macros" ? 1 : last == "action macros" ? 2 : last == "back actions" ? 3 : 0;
    if (kind) REXLOG_INFO("ui1: op {:08X} kind {} ({})", op, kind, last);
  }
  g_op_kind[op] = kind;
  return kind;
}

uint32_t Clone(PPCContext& ctx, uint8_t* base, uint32_t obj) {
  // Same steps as OpSpawn's non-placement path (sub_821CCA60).
  ctx.r3.u64 = obj;
  Call(ctx, base, U32(U32(obj)));  // vtable slot 0: the object's meta
  uint32_t meta = ctx.r3.u32;
  // OpSpawn takes the pool from the object at 0x826AE590, not from the source.
  const uint32_t owner = U32(0x826AE590);
  const uint32_t idx = U32((owner ? owner : obj) + 4) >> 22;
  ctx.r3.u64 = U32(kPoolTable);
  ctx.r4.u64 = idx;
  Call(ctx, base, 0x82266DB8);
  uint32_t pool = ctx.r3.u32;
  REXLOG_INFO("ui1: clone {:08X} meta {:08X} owner {:08X} pool idx {} pool {:08X}", obj, meta, owner, idx, pool);
  store_and_swap<uint32_t>(base + g_scratch + 0x40, 0);
  ctx.r3.u64 = g_scratch + 0x40;
  ctx.r4.u64 = meta;
  ctx.r5.u64 = pool;
  Call(ctx, base, 0x82273470);
  uint32_t clone = U32(g_scratch + 0x40);  // keeps the reference sub_82273470 handed out
  if (!clone) return 0;
  ctx.r3.u64 = clone;
  ctx.r4.u64 = obj;
  Call(ctx, base, 0x82275F00);
  return clone;
}

void SetRef(PPCContext& ctx, uint8_t* base, uint32_t field, uint32_t obj) {
  ctx.r3.u64 = field;
  ctx.r4.u64 = obj;
  Call(ctx, base, 0x82187250);
}

void Append(PPCContext& ctx, uint8_t* base, uint32_t set, uint32_t item) {
  ctx.r3.u64 = SetList(set);
  ctx.r4.u64 = item;
  Call(ctx, base, 0x822592A0);
}

void TryDirectory(PPCContext& ctx, uint8_t* base, const char* ns, const char* name) {
  // The lookup sub_821C4490 does for ("TFBStreams", "activeLevelList"), at the same frame offsets.
  const uint32_t b = g_scratch + 0x80;
  for (int i = 0; i < 0x40; i += 4) store_and_swap<uint32_t>(base + b + i, 0);
  uint32_t sns = g_scratch + 0x100, sname = g_scratch + 0x180;
  strcpy(reinterpret_cast<char*>(base + sns), ns);
  strcpy(reinterpret_cast<char*>(base + sname), name);
  ctx.r3.u64 = b + 8; ctx.r4.u64 = sname; ctx.r5.u64 = 0; Call(ctx, base, 0x82257048);
  uint32_t r = ctx.r3.u32;
  ctx.r3.u64 = b + 24; ctx.r4.u64 = r; Call(ctx, base, 0x82274E70);
  ctx.r3.u64 = b + 4; ctx.r4.u64 = sns; ctx.r5.u64 = 0; Call(ctx, base, 0x82257048);
  r = ctx.r3.u32;
  ctx.r3.u64 = b + 16; ctx.r4.u64 = r; Call(ctx, base, 0x82274E70);
  ctx.r3.u64 = b + 32; ctx.r4.u64 = b + 16; ctx.r5.u64 = b + 24; Call(ctx, base, 0x82179F40);
  uint32_t handle = ctx.r3.u32;
  Call(ctx, base, 0x8217C128);
  ctx.r4.u64 = handle; Call(ctx, base, 0x82179FC8);
  uint32_t obj = ctx.r3.u32;
  for (uint32_t off : {40u, 32u, 16u, 4u, 24u, 8u}) { ctx.r3.u64 = b + off; Call(ctx, base, 0x82179C98); }
  std::string what;
  if (obj) {
    uint32_t n = U32(obj + 8);
    what = fmt::format("vt {:08X} name '{}' count {}", U32(obj), Name(obj), n);
    for (uint32_t i = 0; i < n && i < 8; ++i) what += " [" + Name(U32(U32(obj + 0x14) + 4 * i)) + "]";
  }
  REXLOG_INFO("ui1: directory ({}, {}) -> {:08X} {}", ns, name, obj, what);
}

void PatchGeneralPage(PPCContext& ctx, uint8_t* base) {
  uint32_t defs = Member(g_root, "menu page definitions");
  for (uint32_t i = 0, n = SetCount(defs); i < n; ++i) {
    uint32_t page = SetAt(defs, i);
    if (TitleOf(page) != "Options_Item_General" || g_patched[page]) continue;
    uint32_t options = Member(page, "menu options");
    if (SetCount(options) < 2) continue;  // wait until the game has added its own items
    g_patched[page] = true;
    uint32_t src = SetAt(options, 1);  // "Adjust Difficulty" button
    uint32_t item = Clone(ctx, base, src);
    uint32_t str = Clone(ctx, base, Target(Member(src, "title")));
    REXLOG_INFO("ui1: page {:08X} clone item {:08X} of {:08X}: members {:08X} vs {:08X}; title member {:08X} vs {:08X}",
                page, item, src, U32(item + 0x18), U32(src + 0x18), Member(item, "title"), Member(src, "title"));
    if (!item || !str || U32(str) != kVtStringInfo) return;
    const char16_t text[] = u"UI1 Probe Item";
    uint32_t buf = g_scratch + 0x200;
    for (size_t k = 0; k < sizeof(text) / 2; ++k) store_and_swap<uint16_t>(base + buf + 2 * k, uint16_t(text[k]));
    store_and_swap<uint32_t>(base + str + 0x18, buf);
    SetRef(ctx, base, Member(item, "title") + 0x1C, str);
    Append(ctx, base, options, item);
    REXLOG_INFO("ui1: appended; options now {}, src title '{}' clone title '{}' ({})", SetCount(options),
                TitleOf(src), TitleOf(item), Text16(U32(Target(Member(item, "title")) + 0x18)));
  }
}

}  // namespace

REX_EXTERN(__imp__UiOpUseMacro);
REX_HOOK_RAW(UiOpUseMacro) {
  const uint32_t op = ctx.r3.u32;
  __imp__UiOpUseMacro(ctx, base);
  if (!REXCVAR_GET(ui1_probe)) return;
  g_base = base;
  static uint32_t last = 0;
  const uint32_t cur = load_and_swap<uint32_t>(base + kCurrentMacro);
  if (cur == last) return;
  last = cur;

  PPCContext saved = ctx;
  ctx.r1.u64 = ctx.r1.u32 - 0x400;  // own frame; callees only write below r1
  if (!g_scratch) g_scratch = rex::system::kernel_state()->memory()->SystemHeapAlloc(0x400);

  const int kind = Classify(op);
  const std::string cur_name = Name(cur);
  if (kind) {
    uint32_t info = Target(Member(g_root, "item info scratch"));
    uint32_t sel = Target(Member(Target(Member(g_root, "input scratch")), "selection cur"));
    uint32_t def = Target(Member(kind == 2 ? sel : info, "item def"));
    uint32_t title = Target(Member(def, "title"));
    REXLOG_INFO("ui1: dispatch kind {} op {:08X} -> macro {:08X} '{}' item def {:08X} title '{}' text '{}'", kind, op, cur,
                cur_name, def, Name(title), Text16(U32(title + 0x18)));
  }
  if (cur_name == "Menu - Control Menus" || cur_name == "Menu - Show Menu Page") {
    if (!g_root) {
      g_root = FindRoot();
      TryDirectory(ctx, base, "TFBStreams", "activeLevelList");
      TryDirectory(ctx, base, "global", "menu control data");
      TryDirectory(ctx, base, "global.bld", "menu control data");
    }
    if (g_root) PatchGeneralPage(ctx, base);
  }
  ctx = saved;
}
