// The portal prompt page "PortalPrompt_AtoJoin" hides the menu container and selects nothing, so
// the picker is reached from the pause menu ("Game Paused"), which Start opens at the prompt too.
// Our pause item is a clone of "Collections", which opens its page with "Menu - Open Menu"; our page
// is a clone of "Game Paused" itself, a row that scrolls, with one button per figure file.

#include "game_ui/portal_picker.h"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <filesystem>
#include <map>
#include <string>
#include <vector>

#include <rex/logging.h>
#include <rex/memory/utils.h>
#include <rex/system/kernel_state.h>
#include <rex/system/xmemory.h>

#include "game_ui/script_menu.h"
#include "portal/figure_catalog.h"
#include "portal/figure_file.h"
#include "portal/portal_device.h"
#include "portal/software/software_portal.h"
#include "portal/utf8_path.h"
#include "portal_rex/portal_rex.h"

namespace giantsrecomp::game_ui {
namespace {

constexpr uint32_t kFnListRemove = 0x822593D0;  // (list, index)
constexpr uint32_t kVtScriptValue = 0x820DF500;
constexpr uint32_t kVtSpriteInfo = 0x820E22E8;
constexpr const char* kPromptText = "203_PortalError_TagTypeNotOnPortal";

struct Choice {
  uint32_t item_def;
  std::filesystem::path path;
  uint16_t id;
  uint16_t variant;
  uint32_t image = 0;  // what the button shows now
};

uint32_t g_pause = 0;        // the "Game Paused" page def our item and page were made for
uint32_t g_page = 0;         // our page def while it is in "menu page definitions"
uint32_t g_title = 0;        // our page's title, kept for the whole run
uint32_t g_item_choose = 0;  // pause item titles: nothing on the portal yet / a figure to swap
uint32_t g_item_swap = 0;
std::vector<Choice> g_choices;
uint32_t g_image = 0;               // the Collections button's image, shown when no portrait is loaded
std::filesystem::path g_placed;     // the figure we placed last
bool g_unpause = false;  // a figure was picked; unpause once "Game Paused" is back on top
bool g_unpause_set = false;
std::vector<std::filesystem::path> g_paths;  // the figure files our page was built from

uint32_t TitleOf(uint32_t def) { return Target(Member(def, "title")); }

int IndexOf(uint32_t set, uint32_t obj) {
  for (uint32_t i = 0; obj && i < SetCount(set); ++i) {
    if (SetAt(set, i) == obj) return int(i);
  }
  return -1;
}

uint32_t ByTitle(uint32_t set, const char* key) {
  for (uint32_t i = 0; i < SetCount(set); ++i) {
    if (Name(TitleOf(SetAt(set, i))) == key) return SetAt(set, i);
  }
  return 0;
}

int WithMember(uint32_t set, const char* member) {
  for (uint32_t i = 0; i < SetCount(set); ++i) {
    if (Member(SetAt(set, i), member)) return int(i);
  }
  return -1;
}

uint32_t EntryWithMember(uint32_t set, const char* member) {
  const int i = WithMember(set, member);
  return i < 0 ? 0 : SetAt(set, i);
}

void SetEntry(uint32_t set, int index, uint32_t obj) { W32(U32(U32(set + 0x18) + 0x14) + 4 * index, obj); }
void ClearSet(uint32_t set) { W32(U32(set + 0x18) + 8, 0); }

void SetOnly(uint32_t set, uint32_t obj) {
  SetEntry(set, 0, obj);
  W32(U32(set + 0x18) + 8, 1);
}

void InsertFirst(GuestCalls& g, uint32_t set, uint32_t obj) {
  g.Append(set, obj);
  for (int i = int(SetCount(set)) - 1; i > 0; --i) SetEntry(set, i, SetAt(set, i - 1));
  SetEntry(set, 0, obj);
}

void RemoveNamed(GuestCalls& g, uint32_t set, const char* name) {
  for (int i = int(SetCount(set)) - 1; i >= 0; --i) {
    if (Name(SetAt(set, i)) == name) g.Call(kFnListRemove, U32(set + 0x18), uint32_t(i));
  }
}

// The column of a "Scrolling Menu" scroll def that holds `item`.
uint32_t ColumnOf(uint32_t scroll, uint32_t item) {
  const uint32_t cols = Member(scroll, "cols");
  for (uint32_t i = 0; i < SetCount(cols); ++i) {
    if (IndexOf(Member(SetAt(cols, i), "items"), item) >= 0) return SetAt(cols, i);
  }
  return 0;
}

// Figures come from files only with a software portal; a real portal means real figures.
bool Wanted() { return skylanders::GetSoftwarePortal() && !skylanders::RealPortalConnected(); }

// The slot that holds a figure, or -1 when the portal is empty.
int PlacedSlot() {
  auto* portal = skylanders::GetSoftwarePortal();
  for (int slot = 0; portal && slot < skylanders::portal::kMaxFigures; ++slot) {
    if (portal->HasFigure(slot)) return slot;
  }
  return -1;
}

// Stable UTF-16 text per name; SetStringText keeps a guest buffer per pointer.
const char16_t* Utf16(const std::string& s) {
  static std::map<std::string, std::u16string> texts;
  std::u16string& t = texts[s];
  if (t.empty()) {
    for (unsigned char c : s) t += c == '_' ? u' ' : c < 0x80 ? char16_t(c) : u'?';  // the game font is Latin only, without '_'
  }
  return t.c_str();
}

// Calls fn(address, vtable) for every word of the game heap. Script variables, strings and sprites
// are not in the object directory, so they are found this way.
template <class F>
void ScanHeap(F&& fn) {
  auto* memory = rex::system::kernel_state()->memory();
  const uint8_t* base = memory->virtual_membase();
  for (uint32_t page = 0xA0000000; page < 0xC0000000; page += 0x1000) {
    auto* heap = memory->LookupHeap(page);
    uint32_t protect = 0;
    if (!heap || !heap->QueryProtect(page, &protect) || !(protect & rex::memory::kMemoryProtectRead)) continue;
    for (uint32_t a = page; a < page + 0x1000; a += 4) {
      const uint32_t vt = rex::memory::load_and_swap<uint32_t>(base + a);
      if (vt >= 0x820D0000 && vt < 0x820F0000 && fn(a, vt)) return;
    }
  }
}

uint32_t FindNamed(uint32_t vtable, const char* name) {
  uint32_t found = 0;
  ScanHeap([&](uint32_t a, uint32_t vt) { return vt == vtable && Name(a) == name && (found = a); });
  return found;
}

std::u16string Text(uint32_t string_info) {
  std::u16string t;
  const uint8_t* base = rex::system::kernel_state()->memory()->virtual_membase();
  for (uint32_t a = U32(string_info + 0x18); a && t.size() < 256; a += 2) {
    const char16_t c = rex::memory::load_and_swap<uint16_t>(base + a);
    if (!c) break;
    t += c;
  }
  return t;
}

// The game's name strings ("009_Toy_Name" = "Eruptor", "ToyType_Legendary") and the portraits of
// the characters whose archives are loaded ("009_MinionHead", the HUD's), by key. The first sprite
// of a name is the archive's own; spawned copies come later.
struct GameArt {
  std::map<std::string, uint32_t> strings;
  std::map<std::string, uint32_t> sprites;
  uint32_t trigger = 0;  // the Pause Controller's "trigger unpause"
  int scans = 0;
};
GameArt g_art;
int g_art_tries = 0;  // scans left to find the placed figure's portrait (its archive loads after the pick)

bool Readable(uint32_t a) {
  auto* heap = rex::system::kernel_state()->memory()->LookupHeap(a);
  uint32_t protect = 0;
  return heap && heap->QueryProtect(a, &protect) && (protect & rex::memory::kMemoryProtectRead);
}

// A cached object is used again only while its page is mapped and it still has its type and name.
bool Still(uint32_t a, uint32_t vtable, const std::string& name) {
  return Readable(a) && U32(a) == vtable && Readable(U32(a + 8)) && Name(a) == name;
}

bool ArtStill() {
  for (const auto& [key, a] : g_art.strings) {
    if (!Still(a, kVtStringInfo, key)) return false;
  }
  for (const auto& [key, a] : g_art.sprites) {
    if (!Still(a, kVtSpriteInfo, key)) return false;
  }
  return g_art.scans > 0;
}

uint32_t Portrait(const GameArt& art, const Choice& c);

bool PlacedShown() {
  for (const Choice& c : g_choices) {
    if (c.path == g_placed) return Portrait(g_art, c) != 0;
  }
  return g_placed.empty();
}

// The scan reads 512 MB of guest heap (~50 ms on the game thread), so its result is kept until an
// entry moves or a pick loads and unloads character archives (Pick clears the sprites).
const GameArt& Art() {
  if (ArtStill() && (g_art_tries == 0 || PlacedShown())) return g_art;
  const auto t0 = std::chrono::steady_clock::now();
  GameArt art;
  art.scans = g_art.scans + 1;
  ScanHeap([&](uint32_t a, uint32_t vt) {
    if (vt != kVtStringInfo && vt != kVtSpriteInfo && vt != kVtScriptValue) return false;
    const std::string n = Name(a);
    if (vt == kVtStringInfo && (n.ends_with("_Toy_Name") || n.starts_with("ToyType_") || n == kPromptText)) {
      art.strings.emplace(n, a);
    }
    if (vt == kVtSpriteInfo && n.find("_MinionHead") != std::string::npos) art.sprites.emplace(n, a);
    if (vt == kVtScriptValue && n == "trigger unpause" && !art.trigger) art.trigger = a;
    return false;
  });
  g_art = std::move(art);
  if (g_art_tries > 0 && !PlacedShown()) --g_art_tries;
  else g_art_tries = 0;
  REXLOG_INFO("portal picker: heap scan {} took {} ms ({} strings, {} sprites)", g_art.scans,
              std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count(),
              g_art.strings.size(), g_art.sprites.size());
  return g_art;
}

// Legendaries of Spyro's Adventure have ids 400 + n (404 Legendary Bash); Giants' have the
// alternate-deco bit (0x400) with deco id 3. Both load the "_Legendary" archive.
uint16_t BaseId(const Choice& c) { return c.id >= 400 && c.id < 500 ? uint16_t(c.id - 400) : c.id; }
bool Legendary(const Choice& c) { return (c.id >= 400 && c.id < 500) || (c.variant & 0x4FF) == 0x403; }

// The game's name of a figure: its toy name, after "Legendary" like the Collection's type strings.
// Empty when the id has no name string.
std::u16string GameName(const GameArt& art, const Choice& c) {
  auto name = art.strings.find(fmt::format("{:03}_Toy_Name", c.id));
  if (name != art.strings.end()) return Text(name->second);
  name = art.strings.find(fmt::format("{:03}_Toy_Name", BaseId(c)));
  auto legendary = art.strings.find("ToyType_Legendary");
  if (name == art.strings.end()) return {};
  if (!Legendary(c) || legendary == art.strings.end()) return Text(name->second);
  return Text(legendary->second) + u" " + Text(name->second);
}

// The portrait of a loaded character: the variant's own (Series 2 = 0x800, LightCore = 0x200,
// Legendary "004_L_MinionHead") when the archive has one, else the base one.
uint32_t Portrait(const GameArt& art, const Choice& c) {
  const std::string head = fmt::format("{:03}_MinionHead", BaseId(c));
  const std::string own = Legendary(c)            ? fmt::format("{:03}_L_MinionHead", BaseId(c))
                          : c.variant & 0x800 ? head + "_Series2"
                          : c.variant & 0x200 ? head + "_LightCore"
                                              : head;
  for (const std::string& key : {own, head}) {
    if (auto it = art.sprites.find(key); it != art.sprites.end()) return it->second;
  }
  return 0;
}

// Points each button at its figure's portrait when that character is loaded, else at the
// Collections image. Only the placed figure's archive is loaded and a swapped-out one is unloaded.
void SetPortraits(GuestCalls& g, const GameArt& art) {
  int shown = 0, changed = 0;
  for (Choice& c : g_choices) {
    const uint32_t portrait = Portrait(art, c);
    const uint32_t image = portrait ? portrait : g_image;
    if (image != c.image) g.SetRef(Member(c.item_def, "image"), image);
    changed += image != c.image;
    c.image = image;
    shown += portrait != 0;
  }
  if (!changed) return;
  std::string loaded;
  for (const auto& [key, sprite] : art.sprites) loaded += " " + key;
  REXLOG_INFO("portal picker: {} of {} buttons show a portrait (loaded:{})", shown, g_choices.size(), loaded);
}

// Stable storage for a game text; SetStringText keeps a guest buffer per pointer.
const char16_t* Utf16Keep(const std::u16string& s) {
  static std::map<std::u16string, std::u16string> texts;
  return texts.emplace(s, s).first->second.c_str();
}

uint32_t NewTitle(GuestCalls& g, uint32_t source, const char16_t* text) {
  const uint32_t title = g.Clone(source);
  if (title) SetStringText(title, text);
  return title;
}

// The figure files, sorted, without reading them (ScanFigureCatalog reads each one).
std::vector<std::filesystem::path> FigurePaths() {
  std::vector<std::filesystem::path> paths;
  std::error_code ec;
  const auto root = skylanders::Utf8ToPath(REXCVAR_GET(portal_figures_dir));
  std::filesystem::recursive_directory_iterator it(root, std::filesystem::directory_options::skip_permission_denied, ec);
  for (; !ec && it != std::filesystem::recursive_directory_iterator(); it.increment(ec)) {
    std::string ext = it->path().extension().string();
    for (char& ch : ext) ch = char(std::tolower(static_cast<unsigned char>(ch)));
    if (ext == ".dump" && it->is_regular_file(ec)) paths.push_back(it->path());
  }
  std::sort(paths.begin(), paths.end());
  return paths;
}

// shortcut: the clones below keep one extra reference each (a few hundred bytes per pause page), as in options_menu.cpp.
uint32_t BuildPage(GuestCalls& g, uint32_t defs, uint32_t pause, uint32_t source) {
  const auto figures =
      skylanders::portal::ScanFigureCatalog(skylanders::Utf8ToPath(REXCVAR_GET(portal_figures_dir)));
  g_paths = FigurePaths();
  const uint32_t close_menu = SetAt(Member(pause, "back actions"), 0);
  const int scroll_index = WithMember(Member(pause, "extra def data"), "cols");
  const uint32_t scroll_src = scroll_index < 0 ? 0 : SetAt(Member(pause, "extra def data"), scroll_index);
  const uint32_t col_src = ColumnOf(scroll_src, source);
  if (figures.empty() || Name(close_menu) != "Menu - Close Menu" || !col_src) return 0;
  if (!g_title && !(g_title = NewTitle(g, TitleOf(source), u"Choose a Skylander"))) return 0;

  const uint32_t page = g.Clone(pause);
  const uint32_t scroll = page ? g.Clone(scroll_src) : 0;
  if (!scroll) return 0;
  g.SetRef(Member(page, "title"), g_title);
  // The pause menu's own show, hide and back-out would hide the pause menu or unpause on Back.
  RemoveNamed(g, Member(page, "show macros"), "Pause Menu - Show");
  ClearSet(Member(page, "hide macros"));
  ClearSet(Member(page, "back-out macros"));
  SetEntry(Member(page, "extra def data"), scroll_index, scroll);
  W32(Member(scroll, "init at col index") + 0x20, 0);
  const uint32_t options = Member(page, "menu options");
  const uint32_t cols = Member(scroll, "cols");
  ClearSet(options);
  ClearSet(cols);
  g_choices.clear();
  g_image = Target(Member(source, "image"));
  const GameArt& art = Art();
  for (const auto& figure : figures) {
    const auto data = skylanders::portal::LoadFigureFile(figure.path);
    const Choice choice{0, figure.path, data ? skylanders::portal::ReadFigureId(*data) : uint16_t(0xFFFF),
                        data ? skylanders::portal::ReadFigureVariant(*data) : uint16_t(0)};
    const uint32_t item = g.Clone(source);
    const uint32_t title = item ? g.Clone(TitleOf(source)) : 0;
    const uint32_t col = title ? g.Clone(col_src) : 0;
    if (!col) return 0;
    const std::u16string name = GameName(art, choice);
    SetStringText(title, name.empty() ? Utf16(figure.display_name) : Utf16Keep(name));
    g.SetRef(Member(item, "title"), title);
    SetOnly(Member(item, "button action macros"), close_menu);
    SetOnly(Member(col, "items"), item);
    g.Append(cols, col);
    g.Append(options, item);
    g_choices.push_back(choice);
    g_choices.back().item_def = item;
  }
  g.SetRef(Member(page, "default menu option"), g_choices.front().item_def);
  SetPortraits(g, art);
  g.Append(defs, page);
  REXLOG_INFO("portal picker: page {:08X} with {} figures", page, g_choices.size());
  return page;
}

// Adds our item and page for a new "Game Paused" page def, or fixes the item's label after a figure change.
void AddPauseItem(GuestCalls& g, uint32_t defs) {
  const uint32_t pause = ByTitle(defs, "Game Paused");
  const uint32_t options = Member(pause, "menu options");
  const bool placed = PlacedSlot() >= 0;
  // Right after a pick the new character is not loaded yet; its portrait is looked for on the next pause.
  const bool portraits = !g_unpause;
  for (uint32_t i = 0; pause == g_pause && IndexOf(defs, g_page) >= 0 && i < SetCount(options); ++i) {
    const uint32_t title_ref = Member(SetAt(options, i), "title");
    const uint32_t title = Target(title_ref);
    if (!title || (title != g_item_choose && title != g_item_swap)) continue;
    const uint32_t want = placed ? g_item_swap : g_item_choose;
    if (title != want) g.SetRef(title_ref, want);
    if (portraits) SetPortraits(g, Art());
    return;
  }
  const uint32_t source = ByTitle(options, "UI_Paused_Collection");
  if (!source) return;
  const int old = IndexOf(defs, g_page);
  if (g_page && old < 0) {
    // A level load resets "menu page definitions"; its archives are freed and may load again at the same addresses.
    g_art = {};
    g_art_tries = 3;
    REXLOG_INFO("portal picker: page definitions were reset (level load); heap scan cache cleared");
  }
  const bool keep = old >= 0 && FigurePaths() == g_paths;
  REXLOG_INFO("portal picker: new Game Paused {:08X} (was {:08X}), page {}", pause, g_pause,
              keep ? "kept" : old >= 0 ? "rebuilt, figure files changed" : "built");
  g_pause = pause;
  if (keep) {
    if (portraits) SetPortraits(g, Art());
  } else {
    if (old >= 0) g.Call(kFnListRemove, U32(defs + 0x18), uint32_t(old));
    g_page = BuildPage(g, defs, pause, source);
  }
  if (!g_page) {
    REXLOG_WARN("portal picker: could not build the page (no figure files, or Game Paused changed)");
    return;
  }
  const uint32_t extra = Member(source, "extra def data");
  const int open_index = WithMember(extra, "open menu");
  const uint32_t scroll = EntryWithMember(Member(pause, "extra def data"), "cols");
  const uint32_t col_src = ColumnOf(scroll, source);
  if (!g_item_choose) g_item_choose = NewTitle(g, TitleOf(source), u"Choose a Skylander");
  if (!g_item_swap) g_item_swap = NewTitle(g, TitleOf(source), u"Swap Skylander");
  const uint32_t item = open_index >= 0 ? g.Clone(source) : 0;
  const uint32_t open = item ? g.Clone(SetAt(extra, open_index)) : 0;
  const uint32_t col = open ? g.Clone(col_src) : 0;
  if (!col || !g_item_choose || !g_item_swap) return;
  g.SetRef(Member(item, "title"), placed ? g_item_swap : g_item_choose);
  g.SetRef(Member(open, "open menu"), g_title);
  SetEntry(Member(item, "extra def data"), open_index, open);
  SetOnly(Member(col, "items"), item);
  if (placed) {
    g.Append(Member(scroll, "cols"), col);
    g.Append(options, item);
  } else {
    // At the prompt the item is what the player came for: first, focused and in view (focus does not scroll).
    InsertFirst(g, Member(scroll, "cols"), col);
    InsertFirst(g, options, item);
    g.SetRef(Member(pause, "default menu option"), item);
  }
  REXLOG_INFO("portal picker: added '{}' to Game Paused", placed ? "Swap Skylander" : "Choose a Skylander");
}

// The Pause Controller's "trigger unpause", which the pause menu's back-out sets. A macro cannot be
// run instead: "Pause Menu - Pause Menu Back-Out" as a button action got the wrong parameters and faulted.
uint32_t TriggerUnpause() {
  uint32_t& found = g_art.trigger;
  if (found && Still(found, kVtScriptValue, "trigger unpause")) return found;
  found = FindNamed(kVtScriptValue, "trigger unpause");
  REXLOG_INFO("portal picker: trigger unpause {:08X}", found);
  return found;
}

// Adds the way to the picker to the portal prompt's text ("Please put a Skylander on the Portal of Power.").
void HintAtPrompt() {
  static bool done = false;
  if (done) return;
  done = true;
  const auto it = Art().strings.find(kPromptText);
  const uint32_t text = it == g_art.strings.end() ? 0 : it->second;
  const uint32_t chars = U32(text + 0x18);
  if (!chars) {
    REXLOG_WARN("portal picker: prompt text not found ({:08X})", text);
    return;
  }
  static std::u16string hint;
  const uint8_t* base = rex::system::kernel_state()->memory()->virtual_membase();
  for (uint32_t a = chars; hint.size() < 256; a += 2) {
    const char16_t c = rex::memory::load_and_swap<uint16_t>(base + a);
    if (!c) break;
    hint += c;
  }
  hint += u" Press START to choose a Skylander.";
  SetStringText(text, hint.c_str());
  REXLOG_INFO("portal picker: prompt text {:08X} now has the hint", text);
}

void Unpause(uint32_t root) {
  if (Name(Path(root, {"current menu", "menu def", "title"})) != "Game Paused") {
    if (g_unpause_set) g_unpause = g_unpause_set = false;  // the pause menu has closed
    return;
  }
  const uint32_t trigger = TriggerUnpause();
  if (!trigger) {
    REXLOG_WARN("portal picker: 'trigger unpause' not found; the pause menu stays open");
    g_unpause = false;
    return;
  }
  // The controller clears the trigger even when a menu animation makes it wait, so set it until the page closes.
  if (!U32(trigger + 0x20)) W32(trigger + 0x20, 1);
  g_unpause_set = true;
}

void Pick(const Choice& c) {
  int slot = PlacedSlot();
  if (slot >= 0) skylanders::RemoveFigureFromSlot(slot);
  if (slot < 0) slot = 0;
  std::string error;
  if (skylanders::PlaceFigureFromFile(slot, c.path, &error)) {
    REXLOG_INFO("portal picker: placed {} in slot {}", c.path.string(), slot);
    g_placed = c.path;
    g_unpause = true;
    g_art.sprites.clear();  // the swapped-out character's sprites are freed, even when the same figure comes back
    g_art_tries = 3;
  } else {
    REXLOG_WARN("portal picker: could not place {}: {}", c.path.string(), error);
  }
}


}  // namespace

void PortalPickerOnMacro(PPCContext& ctx, uint8_t* base, uint32_t root, uint32_t macro, bool accept) {
  if (accept && g_page) {
    const uint32_t item = Path(root, {"item info scratch", "item def"});
    for (const Choice& c : g_choices) {
      if (c.item_def == item) Pick(c);
    }
  }
  if (g_unpause) Unpause(root);
  const std::string name = Name(macro);
  if (name != "Menu - Show Menu Page" && name != "Menu - Control Menus") return;
  const uint32_t defs = Member(root, "menu page definitions");
  GuestCalls g(ctx, base);
  if (Wanted()) {
    HintAtPrompt();
    AddPauseItem(g, defs);
    return;
  }
  const int index = IndexOf(defs, g_page);
  if (index >= 0) g.Call(kFnListRemove, U32(defs + 0x18), uint32_t(index));
  g_page = g_pause = 0;
  g_choices.clear();
}

}  // namespace giantsrecomp::game_ui
