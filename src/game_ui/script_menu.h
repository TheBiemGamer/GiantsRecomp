// Native access to the game's script menu data (Menus.ai): ScriptStructure members by name,
// sets, StringInfo text and the game's own clone. Layouts: out/reports/UI1.md.

#pragma once

#include <cstdint>
#include <string>
#include <string_view>

#include <rex/ppc/context.h>

namespace giantsrecomp::game_ui {

constexpr uint32_t kVtScriptStructure = 0x820E1038;
constexpr uint32_t kVtScriptReference = 0x820DF750;
constexpr uint32_t kVtStringInfo = 0x820DD548;
constexpr uint32_t kVtSprite = 0x820E22E8;

// Guest memory reads that return 0 / "" on an unmapped or misaligned address.
uint32_t U32(uint32_t addr);
void W32(uint32_t addr, uint32_t value);
std::string CStr(uint32_t addr);
std::string Name(uint32_t obj);  // igObject +8

// Member of a ScriptStructure by name; members are stored in reverse order, so never by index.
uint32_t Member(uint32_t structure, const char* name);
// Follows a chain of member names through ScriptReferences, e.g. Path(root, {"input scratch", "selection cur"}).
uint32_t Path(uint32_t structure, std::initializer_list<const char*> names);
inline uint32_t Target(uint32_t ref) { return ref ? U32(ref + 0x1C) : 0; }

uint32_t SetCount(uint32_t set);
uint32_t SetAt(uint32_t set, uint32_t i);

// The UTF-16 text a StringInfo shows.
std::u16string StringText(uint32_t string_info);

// An object with this vtable and name, found by a heap scan; 0 if none.
uint32_t FindNamed(uint32_t vtable, std::string_view name);

// The live "menu control data" structure; scans the heap until found. With scan false, only the cached one.
uint32_t MenuRoot(bool scan = true);

// Guest calls; they run on the current guest thread with a stack frame below ctx.r1.
class GuestCalls {
 public:
  GuestCalls(PPCContext& ctx, uint8_t* base);
  ~GuestCalls();
  uint32_t Call(uint32_t fn, uint64_t r3 = 0, uint64_t r4 = 0, uint64_t r5 = 0);
  // Clones an object the way OpCloneVariable does; returns 0 on failure. The caller owns one
  // reference: Release it once the clone is stored, or keep it to hold the clone alive.
  uint32_t Clone(uint32_t obj);
  void Release(uint32_t obj);
  void SetRef(uint32_t ref, uint32_t obj);  // ScriptReference target, refcounted
  void Append(uint32_t set, uint32_t obj);  // refcounted
  void RemoveAt(uint32_t set, uint32_t index);  // releases the entry

 private:
  PPCContext& ctx_;
  PPCContext saved_;
  uint8_t* base_;
};

// Points a StringInfo at a UTF-16 text in guest memory. The buffer is allocated once per text and
// kept, since the game reads it on every sprite rebuild.
void SetStringText(uint32_t string_info, const char16_t* text);

}  // namespace giantsrecomp::game_ui
