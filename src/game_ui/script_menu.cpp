#include "game_ui/script_menu.h"

#include <cstring>
#include <map>
#include <unordered_set>

#include <fmt/format.h>
#include <rex/logging.h>
#include <rex/memory/utils.h>
#include <rex/ppc/func.h>
#include <rex/system/kernel_state.h>
#include <rex/system/xmemory.h>

namespace giantsrecomp::game_ui {
namespace {

using rex::memory::load_and_swap;
using rex::memory::store_and_swap;

constexpr uint32_t kFnGetMeta = 0;  // vtable slot 0
constexpr uint32_t kFnCreate = 0x82273470;     // (out, meta, pool): new object of meta
constexpr uint32_t kFnCopyFields = 0x82275F00;  // (dst, src)
constexpr uint32_t kFnSetRef = 0x82187250;      // (field, obj)
constexpr uint32_t kFnListAppend = 0x822592A0;  // (list, obj)
constexpr uint32_t kFnListRemove = 0x822593D0;  // (list, index)
constexpr uint32_t kFnRelease = 0x82275078;     // (obj)

uint8_t* Base() { return rex::system::kernel_state()->memory()->virtual_membase(); }

bool Mapped(uint32_t a) {
  static std::unordered_set<uint32_t> pages;  // only readable pages are cached; heaps don't shrink below them
  const uint32_t page = a & ~0xFFFu;
  if (pages.count(page)) return true;
  auto* heap = rex::system::kernel_state()->memory()->LookupHeap(page);
  uint32_t protect = 0;
  if (!heap || !heap->QueryProtect(page, &protect) || !(protect & rex::memory::kMemoryProtectRead)) return false;
  pages.insert(page);
  return true;
}

bool Valid(uint32_t a) {
  // SystemHeapAlloc returns addresses below 0x40000000; rejecting them made UI1's clone read 0.
  return a >= 0x10000 && Mapped(a);
}

uint32_t Scratch() {
  static uint32_t scratch = rex::system::kernel_state()->memory()->SystemHeapAlloc(0x40);
  return scratch;
}

}  // namespace

uint32_t U32(uint32_t a) { return Valid(a) && (a & 3) == 0 ? load_and_swap<uint32_t>(Base() + a) : 0; }

void W32(uint32_t a, uint32_t v) {
  if (Valid(a) && (a & 3) == 0) store_and_swap<uint32_t>(Base() + a, v);
}

std::string CStr(uint32_t a) {
  if (!Valid(a)) return {};
  const char* p = reinterpret_cast<const char*>(Base() + a);
  return std::string(p, strnlen(p, 96));
}

std::string Name(uint32_t obj) { return obj ? CStr(U32(obj + 8)) : std::string(); }

uint32_t Member(uint32_t s, const char* name) {
  if (!s || U32(s) != kVtScriptStructure) return 0;
  const uint32_t list = U32(s + 0x18), n = U32(list + 8), arr = U32(list + 0x14);
  for (uint32_t i = 0; i < n && i < 512; ++i) {
    const uint32_t m = U32(arr + 4 * i);
    if (Name(m) == name) return m;
  }
  return 0;
}

uint32_t Path(uint32_t s, std::initializer_list<const char*> names) {
  uint32_t cur = s, m = 0;
  for (const char* n : names) {
    m = Member(cur, n);
    cur = Target(m);
  }
  return cur;
}

uint32_t SetCount(uint32_t set) { return set ? U32(U32(set + 0x18) + 8) : 0; }
uint32_t SetAt(uint32_t set, uint32_t i) { return U32(U32(U32(set + 0x18) + 0x14) + 4 * i); }

std::u16string StringText(uint32_t string_info) {
  std::u16string text;
  const uint32_t buf = U32(string_info + 0x18);
  for (uint32_t i = 0; buf && Valid(buf + 2 * i) && i < 64; ++i) {
    const char16_t c = char16_t(load_and_swap<uint16_t>(Base() + buf + 2 * i));
    if (!c) break;
    text += c;
  }
  return text;
}

uint32_t FindNamed(uint32_t vtable, std::string_view name) {
  uint8_t* base = Base();
  for (uint32_t a = 0xA0000000; a < 0xC0000000; a += 4) {
    if ((a & 0xFFF) == 0 && !Mapped(a)) {
      a += 0xFFC;
      continue;
    }
    if (load_and_swap<uint32_t>(base + a) != vtable) continue;
    const uint32_t np = load_and_swap<uint32_t>(base + a + 8);
    if (np >= 0x80000000 && CStr(np) == name) return a;
  }
  return 0;
}

uint32_t MenuRoot(bool scan) {
  static uint32_t root = 0;
  if (root && U32(root) == kVtScriptStructure) return root;
  root = 0;
  if (!scan) return 0;
  uint8_t* base = Base();
  // The global package (Menus.ai) holds a ScriptReference named "menu control data"; script
  // variables are not in the object directory, so it is found by its vtable and name.
  for (uint32_t a = 0xA0000000; a < 0xC0000000; a += 4) {
    if ((a & 0xFFF) == 0 && !Mapped(a)) {
      a += 0xFFC;
      continue;
    }
    if (load_and_swap<uint32_t>(base + a) != kVtScriptReference) continue;
    const uint32_t np = load_and_swap<uint32_t>(base + a + 8);
    if (np < 0x80000000 || CStr(np) != "menu control data") continue;
    const uint32_t t = load_and_swap<uint32_t>(base + a + 0x1C);
    if (t && U32(t) == kVtScriptStructure) {
      REXLOG_INFO("game_ui: menu control data {:08X} -> {:08X}", a, t);
      return root = t;
    }
  }
  return 0;
}

GuestCalls::GuestCalls(PPCContext& ctx, uint8_t* base) : ctx_(ctx), saved_(ctx), base_(base) {
  ctx_.r1.u64 = ctx_.r1.u32 - 0x400;  // own frame; callees only write below r1
}

GuestCalls::~GuestCalls() { ctx_ = saved_; }

uint32_t GuestCalls::Call(uint32_t fn, uint64_t r3, uint64_t r4, uint64_t r5) {
  ctx_.r3.u64 = r3;
  ctx_.r4.u64 = r4;
  ctx_.r5.u64 = r5;
  rex::runtime::ResolveIndirectFunction(fn)(ctx_, base_);
  return ctx_.r3.u32;
}

uint32_t GuestCalls::Clone(uint32_t obj) {
  const uint32_t meta = Call(U32(U32(obj) + kFnGetMeta), obj);
  W32(Scratch(), 0);
  // Pool 0 lets the allocator pick the meta's own pool.
  Call(kFnCreate, Scratch(), meta, 0);
  const uint32_t clone = U32(Scratch());
  if (!clone) {
    REXLOG_WARN("game_ui: clone of {:08X} ({}) failed, meta {:08X}", obj, Name(obj), meta);
    return 0;
  }
  Call(kFnCopyFields, clone, obj);
  return clone;  // a new object holds one reference (measured), which the caller owns
}

void GuestCalls::Release(uint32_t obj) { Call(kFnRelease, obj); }

void GuestCalls::RemoveAt(uint32_t set, uint32_t index) { Call(kFnListRemove, U32(set + 0x18), index); }

void GuestCalls::SetRef(uint32_t ref, uint32_t obj) { Call(kFnSetRef, ref + 0x1C, obj); }

void GuestCalls::Append(uint32_t set, uint32_t obj) { Call(kFnListAppend, U32(set + 0x18), obj); }

void SetStringText(uint32_t string_info, const char16_t* text) {
  static std::map<const char16_t*, uint32_t> buffers;
  uint32_t& buf = buffers[text];
  if (!buf) {
    size_t n = 0;
    while (text[n]) ++n;
    buf = rex::system::kernel_state()->memory()->SystemHeapAlloc(uint32_t(2 * (n + 1)));
    for (size_t i = 0; i <= n; ++i) store_and_swap<uint16_t>(Base() + buf + 2 * i, uint16_t(text[i]));
  }
  W32(string_info + 0x18, buf);
}

}  // namespace giantsrecomp::game_ui
