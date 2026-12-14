// The portal prompt page "PortalPrompt_AtoJoin" hides the menu container and selects nothing, so
// the picker is reached from the pause menu ("Game Paused"), which Start opens at the prompt too.
// Our pause item is a clone of "Collections" that runs the game's own Collections > Skylanders load;
// the game's element grid and portrait carousel are then rewritten to list the figure files. The
// grid's centre card opens our page, a clone of "Game Paused" (a row that scrolls) with the portal
// figures and the figure files. A second item, "Create a Skylander", runs the same load; there the
// game's own carousels list every character, and A writes a new blank figure file. A portal figure's
// page also deletes its file (moved to Backups/Deleted; the library lists it to restore), restores
// one of its backups, and renames it in the game's own nickname keyboard (Skylander Info > Manage).
// With no real portal, the portal prompt opens the element grid by itself (portal_open_figures).

#include "game_ui/portal_picker.h"

#include <algorithm>
#include <bit>
#include <cctype>
#include <chrono>
#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include <rex/cvar.h>
#include <rex/logging.h>
#include <rex/memory/utils.h>
#include <rex/system/kernel_state.h>
#include <rex/system/xmemory.h>

#include "game_ui/script_menu.h"
#include "portal/figure_catalog.h"
#include "portal/figure_file.h"
#include "portal/figure_info.h"
#include "portal/figure_stats.h"
#include "portal/hybrid/real_portal_bridge.h"
#include "portal/portal_device.h"
#include "portal/software/software_portal.h"
#include "portal/utf8_path.h"
#include "portal_rex/portal_rex.h"

REXCVAR_DEFINE_BOOL(portal_open_figures, true, "Portal",
                    "Open figures when no portal: when the game asks for a Skylander and no real portal is "
                    "connected, the figure library opens by itself");

namespace giantsrecomp::game_ui {
namespace {

constexpr uint32_t kVtMacroSpec = 0x820DFE40;  // a macro with its parameters ("Menu - Close Menu")

constexpr uint32_t kFnListRemove = 0x822593D0;  // (list, index)
constexpr uint32_t kVtScriptValue = 0x820DF500;
constexpr uint32_t kVtSpriteInfo = 0x820E22E8;
constexpr const char* kPromptText = "203_PortalError_TagTypeNotOnPortal";

// What a button does: put its file on the portal, open a slot's page, take a slot's figure off, make
// a new figure file, move a slot's file to the deleted folder, put a backup back, bring a deleted file
// back, open the game's nickname keyboard, or nothing (a real toy).
enum class Act { kPlace, kOpenSlot, kRemove, kCreate, kDelete, kRestore, kUndelete, kRename, kNone };

struct Choice {
  uint32_t item_def;
  Act act;
  int slot;  // the slot it acts on; -1 for a library file, which goes to TargetSlot()
  std::filesystem::path path;
  uint16_t id;
  uint16_t variant;
  uint32_t image = 0;  // what the button shows now
};

uint32_t g_pause = 0;            // the "Game Paused" page def our item and pages were made for
std::vector<uint32_t> g_pages;   // our page defs (library first, then one per slot) while in "menu page definitions"
uint32_t g_title = 0;            // the library's title, kept for the whole run
uint32_t g_slot_titles[skylanders::portal::kMaxFigures] = {};
uint32_t g_delete_titles[skylanders::portal::kMaxFigures] = {};  // "Delete <name>?"
uint32_t g_backup_titles[skylanders::portal::kMaxFigures] = {};  // "Backups of <name>"
uint32_t g_item_choose = 0;      // pause item titles: a player needs a figure / the library
uint32_t g_item_library = 0;
std::vector<Choice> g_choices;   // every button of every page
size_t g_portal_buttons = 0;     // the library's first buttons, one per figure on the portal
uint32_t g_image = 0;            // the Collections button's image, shown when no portrait is loaded
std::filesystem::path g_placed;  // the figure we placed last
bool g_unpause = false;  // a figure was picked or removed; unpause once "Game Paused" is back on top
bool g_unpause_set = false;
// After a pick or START, our pages and the Collection's close one by one with the game's own Back (B
// pressed at the menu's cancel check), down to "Game Paused", whose unpause then runs.
bool g_close_all = false;
uint32_t g_close_from = 0;  // the page that was on top when the last Back was sent
auto g_close_t0 = std::chrono::steady_clock::time_point(), g_back_t = g_close_t0;
uint32_t g_poked = 0, g_poked_cur = 0, g_poked_prev = 0;  // the controller our Back is written to, until restored
std::string g_sig;               // the portal and figure files our pages were built from
// Rename: the player whose Skylander Info screen we open once the pause menu is gone, then the step.
int g_rename_player = -1;
enum class RenameStep { kOpenInfo, kAddKeyboard, kKeyboardShown } g_rename_step = RenameStep::kOpenInfo;
uint32_t g_change_name = 0;      // "Manage - Change Name", run from the update set below for one tick
uint32_t g_update_controls = 0;  // "System Update Controls", whose "update macros" run every tick
auto g_rename_t0 = std::chrono::steady_clock::time_point();
// The element grid opened by the portal prompt itself (portal_open_figures).
enum class AutoOpen { kIdle, kQueued, kDone } g_auto = AutoOpen::kIdle;
// While the prompt's grid is open, START opens no pause menu: one stacked on it took the next Collection load, and
// the first grid stayed on screen without its art after the pick. 0 when we did not set it.
uint32_t g_pause_off = 0;
std::string g_auto_state;  // the portal state it opened in; the next state that asks for a figure opens it again
auto g_auto_t0 = std::chrono::steady_clock::time_point();
uint32_t g_auto_macro = 0;  // the queued "Pause Menu - Toy Collection Screen"


// The game's Collection (misc/UI_Collection_Champions.bld) while our pause item has it open: the game
// loads the archive and frees it when its element grid closes ("Sky2Collection Main - Shutdown").
struct FileEntry {
  std::filesystem::path path;
  std::string display_name;
  uint16_t id, variant;
  int element;  // the game's element index (0 magic .. 7 life), -1 for none
  std::string nickname;  // empty when the figure has none
};
std::vector<FileEntry> g_files;
uint32_t g_toy_screen = 0;     // "Pause Menu - Toy Collection Screen", the Collections > Skylanders action
uint32_t g_pause_item = 0;     // our item in the current "Game Paused"
uint32_t g_open_macro = 0, g_open_src = 0;  // the Collections item's open action and its "open menu" data
uint32_t g_close_menu = 0;
uint32_t g_close_now = 0;  // "Menu - Close Menu Immediately"
bool g_library = false;        // our item started the load; rewrite the Collection pages
auto g_load_t0 = std::chrono::steady_clock::time_point();
std::map<std::string, uint32_t> g_coll;  // the archive's sprites by name, only while it is loaded
std::map<uint32_t, int> g_grid_elem;     // grid item def -> element
int g_open_element = -1;
std::vector<Choice> g_coll_choices;      // carousel items (game page defs, deleted with the Collection)
uint32_t g_elem_titles[8] = {};
uint32_t g_portal_title = 0;
uint32_t g_portal_item = 0, g_card_page = 0;  // the grid's centre card, and the grid page whose card was sized
// "Create a Skylander": a second pause item that runs the same Collection load, where the game's own
// carousels (every character of the element) make a new figure file instead.
uint32_t g_item_create = 0;      // its title
uint32_t g_create_item = 0;      // the item in the current "Game Paused"
uint32_t g_create_title = 0;     // the grid's centre card title in that mode
bool g_create = false;
bool g_files_changed = false;    // a figure file was made; rebuild the library without waiting
// Our page buttons shown with an archive portrait while the Collection is open; reset before it is freed.
std::vector<uint32_t> g_lent;

uint32_t Page() { return g_pages.empty() ? 0 : g_pages.front(); }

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
// Entries are released, not dropped: a set's destroy walks its whole array, and an entry left past the
// count of a game set may point into the Collection archive after it is freed (the Hats hang, HATS1).
void ClearSet(GuestCalls& g, uint32_t set) {
  for (uint32_t i = SetCount(set); i > 0; --i) g.RemoveAt(set, i - 1);
}

void SetOnly(GuestCalls& g, uint32_t set, uint32_t obj) {
  ClearSet(g, set);
  g.Append(set, obj);
}

void InsertAt(GuestCalls& g, uint32_t set, uint32_t obj, int index) {
  g.Append(set, obj);
  for (int i = int(SetCount(set)) - 1; i > index; --i) SetEntry(set, i, SetAt(set, i - 1));
  SetEntry(set, index, obj);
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

// The library needs the virtual portal (software and hybrid mode); usb mode has only real toys.
bool Wanted() { return skylanders::GetSoftwarePortal() != nullptr; }

std::filesystem::path FiguresDir() { return skylanders::Utf8ToPath(REXCVAR_GET(portal_figures_dir)); }

// Hybrid mode keeps each real toy's copy under figures/real; placing one of those files by hand
// would give the bridge two copies of one toy.
bool UnderReal(const std::filesystem::path& file) {
  const auto rel = file.lexically_relative(FiguresDir());
  return !rel.empty() && *rel.begin() == "real";
}
bool Hybrid() { return REXCVAR_GET(portal_mode) == "hybrid"; }

// A copy of a toy on the real portal (hybrid mode), not a figure file the player put on.
bool IsReal(int slot) {
  const auto source = skylanders::GetSoftwarePortal()->Source(slot);
  return Hybrid() && skylanders::RealPortalConnected() && source && UnderReal(*source);
}

std::vector<int> OccupiedSlots() {
  std::vector<int> slots;
  auto* portal = skylanders::GetSoftwarePortal();
  for (int slot = 0; portal && slot < skylanders::portal::kMaxFigures; ++slot) {
    if (portal->HasFigure(slot)) slots.push_back(slot);
  }
  return slots;
}

int FreeSlot() {
  auto* portal = skylanders::GetSoftwarePortal();
  for (int slot = 0; portal && slot < skylanders::portal::kMaxFigures; ++slot) {
    if (!portal->HasFigure(slot)) return slot;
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
  uint32_t portal = 0;   // the ScriptReference "portal control data"
  uint32_t versus = 0, versus_vt = 0;  // "Versus_Mode", nonzero in the battle levels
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

bool FindCloseNow() {
  static auto last_scan = std::chrono::steady_clock::time_point();
  const auto now = std::chrono::steady_clock::now();
  // A heap scan costs ~60 ms and CloseAll asks on every macro; a missing spec is looked for again after 5 s.
  if (!Still(g_close_now, kVtMacroSpec, "Menu - Close Menu Immediately") && now - last_scan > std::chrono::seconds(5)) {
    last_scan = now;
    g_close_now = FindNamed(kVtMacroSpec, "Menu - Close Menu Immediately");
  }
  return Still(g_close_now, kVtMacroSpec, "Menu - Close Menu Immediately");
}

// What A on a pick does: "Close Menu Immediately" is "Close Menu" without the page's out-animation, so
// the pages close at once after a pick. Each still closes as the current page, so the Collection's shutdown runs.
uint32_t PickClose() { return FindCloseNow() ? g_close_now : g_close_menu; }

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
    if (vt != kVtStringInfo && vt != kVtSpriteInfo && vt != kVtScriptValue && vt != kVtScriptReference) {
      if (!art.versus && Name(a) == "Versus_Mode") art.versus = a, art.versus_vt = vt;
      return false;
    }
    const std::string n = Name(a);
    if (n == "Versus_Mode" && !art.versus) art.versus = a, art.versus_vt = vt;
    if (vt == kVtStringInfo && (n.ends_with("_Toy_Name") || n.starts_with("ToyType_") || n == kPromptText)) {
      art.strings.emplace(n, a);
    }
    if (vt == kVtSpriteInfo && n.find("_MinionHead") != std::string::npos) art.sprites.emplace(n, a);
    if (vt == kVtScriptValue && n == "trigger unpause" && !art.trigger) art.trigger = a;
    if (vt == kVtScriptReference && n == "portal control data" && !art.portal && Target(a)) art.portal = a;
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
    if (c.act == Act::kRemove) continue;
    uint32_t portrait = Portrait(art, c);
    // Rename, Delete, Yes, No and the backups act on a slot's figure: they show its portrait.
    if (const auto data = portrait || c.slot < 0 ? std::nullopt : skylanders::GetSoftwarePortal()->Figure(c.slot)) {
      Choice figure = c;
      figure.id = skylanders::portal::ReadFigureId(*data);
      figure.variant = skylanders::portal::ReadFigureVariant(*data);
      portrait = Portrait(art, figure);
    }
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
  std::filesystem::recursive_directory_iterator it(FiguresDir(), std::filesystem::directory_options::skip_permission_denied, ec);
  for (; !ec && it != std::filesystem::recursive_directory_iterator(); it.increment(ec)) {
    std::string ext = it->path().extension().string();
    for (char& ch : ext) ch = char(std::tolower(static_cast<unsigned char>(ch)));
    if (ext == ".dump" && it->is_regular_file(ec) && !(Hybrid() && UnderReal(it->path()))) paths.push_back(it->path());
  }
  std::sort(paths.begin(), paths.end());
  return paths;
}

// Deleted figure files: Backups/Deleted next to the figures folder (outside it, so the library does not
// list them), at the same path they had under it.
std::filesystem::path TrashDir() { return FiguresDir().parent_path() / "Backups" / "Deleted"; }

std::vector<std::filesystem::path> Trashed() {
  std::vector<std::filesystem::path> paths;
  std::error_code ec;
  std::filesystem::recursive_directory_iterator it(TrashDir(), std::filesystem::directory_options::skip_permission_denied, ec);
  for (; !ec && it != std::filesystem::recursive_directory_iterator(); it.increment(ec)) {
    if (it->path().extension() == ".dump" && it->is_regular_file(ec) &&
        it->file_size(ec) == skylanders::portal::kFigureSize) {
      paths.push_back(it->path());
    }
  }
  std::sort(paths.begin(), paths.end());
  return paths;
}

std::vector<std::filesystem::path> BackupsOf(const std::filesystem::path& file) {
  return skylanders::portal::ListFigureBackups(skylanders::portal::FigureBackupDir(file, FiguresDir()));
}

// Moves `from` to `to`, picking " (2)" and on when `to` is taken; a copy when they are on different drives.
bool MoveFigureFile(const std::filesystem::path& from, std::filesystem::path to) {
  std::error_code ec;
  std::filesystem::create_directories(to.parent_path(), ec);
  if (std::filesystem::exists(to, ec)) to = skylanders::portal::UniqueFigurePath(to.parent_path(), skylanders::Utf8Path(to.stem()));
  std::filesystem::rename(from, to, ec);
  if (ec) {
    ec.clear();
    if (!std::filesystem::copy_file(from, to, ec) || !std::filesystem::remove(from, ec)) {
      REXLOG_WARN("portal picker: could not move {} to {}", skylanders::Utf8Path(from), skylanders::Utf8Path(to));
      return false;
    }
  }
  REXLOG_INFO("portal picker: moved {} to {}", skylanders::Utf8Path(from), skylanders::Utf8Path(to));
  return true;
}

std::filesystem::path RelativeTo(const std::filesystem::path& file, const std::filesystem::path& dir) {
  std::error_code ec;
  std::filesystem::path rel = std::filesystem::relative(file, dir, ec);
  if (ec || rel.empty() || *rel.begin() == "..") rel = std::filesystem::path("Other") / file.filename();
  return rel;
}

uint32_t PortalData() {
  const uint32_t ref = g_art.portal;
  return ref && Still(ref, kVtScriptReference, "portal control data") ? Target(ref) : 0;
}

// A member that holds a structure, either inline or through a reference.
uint32_t Sub(uint32_t s, const char* name) {
  const uint32_t m = Member(s, name);
  return U32(m) == kVtScriptStructure ? m : Target(m);
}

// The UID of the figure joined player `i` plays (0: none), or -1 when player `i` is not playing.
int64_t JoinedUid(uint32_t i) {
  // "player joined data" is an array; its elements are a set behind the array's +0x1C, like a reference's target.
  const uint32_t players = Target(Member(PortalData(), "player joined data"));
  if (!players || i >= SetCount(players)) return -1;
  const uint32_t joined = SetAt(players, i);
  const uint32_t playing = Member(joined, "playing");
  if (!playing || !U32(playing + 0x20)) return -1;
  const uint32_t rfid = Member(Sub(Sub(joined, "loaded data"), "tag"), "rfid");
  return rfid ? U32(rfid + 0x20) : 0;
}

// A joined player waits at the portal prompt ("Player 2: Please put a Skylander on the Portal of
// Power."); the game gives the next figure on the portal to that player.
bool Waiting() {
  const uint32_t pause = Member(PortalData(), "portal pause state");
  if (!pause) return OccupiedSlots().empty();
  // The pause flag also stays set for a few seconds while a swapped-in figure appears; only a player
  // without a figure waits.
  return U32(pause + 0x20) && (JoinedUid(0) == 0 || JoinedUid(1) == 0);
}

// The player (0 or 1) whose figure stands in `slot`, from the game's joined data: its tag's rfid is
// the figure's UID. -1 when no joined player has it.
int PlayerOf(int slot) {
  const auto data = skylanders::GetSoftwarePortal()->Figure(slot);
  if (!data) return -1;
  const uint32_t uid = skylanders::portal::RealPortalBridge::UidOf(*data);
  for (uint32_t i = 0; i < 2; ++i)
    if (uid && JoinedUid(i) == uid) return int(i);
  return -1;
}

// Where a figure picked in the library goes: a free slot while a player waits for one, else player
// 1's figure is swapped (the first figure file on the portal when the players are unknown).
int TargetSlot() {
  if (Waiting()) return FreeSlot();
  int first = -1;
  for (int slot : OccupiedSlots()) {
    if (IsReal(slot)) continue;
    if (PlayerOf(slot) == 0) return slot;
    if (first < 0) first = slot;
  }
  return first >= 0 ? first : FreeSlot();
}

// The portal's figures (slot, file, player) and the figure files, to see when the pages are out of date.
std::string Signature() {
  std::string sig = Hybrid() && skylanders::RealPortalConnected() ? "real;" : ";";
  for (int slot : OccupiedSlots()) {
    const auto source = skylanders::GetSoftwarePortal()->Source(slot);
    sig += fmt::format("{}:{}:{};", slot, source ? source->string() : "", PlayerOf(slot));
  }
  for (const auto& path : FigurePaths()) sig += path.string() + ";";
  for (const auto& path : Trashed()) sig += "deleted " + path.string() + ";";
  // The game makes a figure's first backup when it first saves to it, after the pages were built.
  for (int slot : OccupiedSlots()) {
    if (const auto source = skylanders::GetSoftwarePortal()->Source(slot)) sig += fmt::format("b{};", BackupsOf(*source).size());
    // A rename changes the names on the pages.
    const auto data = skylanders::GetSoftwarePortal()->Figure(slot);
    if (const auto stats = data ? skylanders::portal::ParseFigureStats(*data) : std::nullopt) sig += "n" + stats->nickname + ";";
  }
  return sig;
}

std::u16string SlotName(int slot);

std::u16string FigureName(const GameArt& art, const Choice& c, const std::string& fallback) {
  const std::u16string name = GameName(art, c);
  return name.empty() ? Utf16(fallback) : name;
}

// The game's element index (0 magic, 1 water, 2 air, 3 undead, 4 tech, 5 fire, 6 earth, 7 life).
int GameElement(uint16_t id, uint16_t variant) {
  using skylanders::portal::Element;
  const auto* sky = skylanders::portal::FindSkylander(id, variant);
  if (!sky) sky = skylanders::portal::FindSkylander(id, 0);
  switch (sky ? skylanders::portal::FigureElement(*sky) : Element::kNone) {
    case Element::kMagic: return 0;
    case Element::kWater: return 1;
    case Element::kAir: return 2;
    case Element::kUndead: return 3;
    case Element::kTech: return 4;
    case Element::kFire: return 5;
    case Element::kEarth: return 6;
    case Element::kLife: return 7;
    default: return -1;
  }
}

// The figure a new file of character `id` gets: its first figure (variant 0), else Giants' own release
// of it (the Giants and their new cores). nullptr for ids that are not a Skylander Giants can load.
const skylanders::portal::SkylanderInfo* BaseFigure(uint16_t id) {
  const skylanders::portal::SkylanderInfo* found = nullptr;
  for (const auto& sky : skylanders::portal::AllSkylanders()) {
    if (sky.id != id || (sky.category != "Cores" && sky.category != "Giants")) continue;
    if (sky.game != "Spyro's Adventure" && sky.game != "Giants") continue;
    if (sky.variant == 0) return &sky;
    if (!found && (sky.variant == 0x1000 || sky.variant == 0x1206)) found = &sky;
  }
  return found;
}

// Characters a new figure can be made of, per game element: the 48 the Collection lists.
void BaseCounts(int counts[8]) {
  std::vector<uint16_t> seen;
  for (const auto& sky : skylanders::portal::AllSkylanders()) {
    if (std::find(seen.begin(), seen.end(), sky.id) != seen.end() || BaseFigure(sky.id) != &sky) continue;
    seen.push_back(sky.id);
    if (const int e = GameElement(sky.id, sky.variant); e >= 0) ++counts[e];
  }
}

// Writes a blank figure (level 1, no nickname) the way the virtual portal's own create does:
// <figures>/<game>/<name>.dump, " (2)" and on when the name is taken.
std::optional<std::filesystem::path> CreateFigureFile(uint16_t id) {
  const auto* sky = BaseFigure(id);
  if (!sky) return std::nullopt;
  const std::filesystem::path dir = FiguresDir() / std::string(sky->game);
  std::error_code ec;
  std::filesystem::create_directories(dir, ec);
  const std::filesystem::path path = skylanders::portal::UniqueFigurePath(dir, sky->name);
  if (ec || !skylanders::portal::SaveFigureFileAtomic(path, skylanders::portal::CreateBlankFigure(sky->id, sky->variant))) {
    REXLOG_WARN("portal picker: could not write a new figure {}", skylanders::Utf8Path(path));
    return std::nullopt;
  }
  REXLOG_INFO("portal picker: created {} (id {} variant {:04X})", skylanders::Utf8Path(path), sky->id, sky->variant);
  g_files_changed = true;
  return path;
}

// The parts of "Game Paused" every page is cloned from.
struct Source {
  uint32_t pause, item, close_menu, scroll, col;
  int scroll_index, open_index;
};

// A button cloned from the Collections item, in its own column of `scroll`, on `page`.
uint32_t AddButton(GuestCalls& g, const Source& src, uint32_t page, uint32_t scroll, const std::u16string& text) {
  const uint32_t item = g.Clone(src.item);
  const uint32_t title = item ? g.Clone(TitleOf(src.item)) : 0;
  const uint32_t col = title ? g.Clone(src.col) : 0;
  if (!col) return 0;
  SetStringText(title, Utf16Keep(text));
  g.SetRef(Member(item, "title"), title);
  SetOnly(g, Member(col, "items"), item);
  g.Append(Member(scroll, "cols"), col);
  g.Append(Member(page, "menu options"), item);
  return item;
}

// Makes a button open the page whose title is `title`, as the Collections item opens its own.
void OpensPage(GuestCalls& g, const Source& src, uint32_t item, uint32_t title) {
  const uint32_t open = g.Clone(SetAt(Member(src.item, "extra def data"), src.open_index));
  if (!open) return;
  g.SetRef(Member(open, "open menu"), title);
  SetEntry(Member(item, "extra def data"), src.open_index, open);
}

// An empty clone of "Game Paused" titled `title`, a row that scrolls.
// shortcut: the clones below keep one extra reference each (a few hundred bytes per pause page), as in options_menu.cpp.
uint32_t NewPage(GuestCalls& g, const Source& src, uint32_t title, uint32_t* scroll_out) {
  const uint32_t page = g.Clone(src.pause);
  const uint32_t scroll = page ? g.Clone(src.scroll) : 0;
  if (!scroll) return 0;
  g.SetRef(Member(page, "title"), title);
  // The pause menu's own show, hide and back-out would hide the pause menu or unpause on Back.
  RemoveNamed(g, Member(page, "show macros"), "Pause Menu - Show");
  ClearSet(g, Member(page, "hide macros"));
  ClearSet(g, Member(page, "back-out macros"));
  SetEntry(Member(page, "extra def data"), src.scroll_index, scroll);
  W32(Member(scroll, "init at col index") + 0x20, 0);
  ClearSet(g, Member(page, "menu options"));
  ClearSet(g, Member(scroll, "cols"));
  *scroll_out = scroll;
  return page;
}

// One button per figure file; on a slot's page the pick swaps that slot. A pick closes only its own
// page: two Close Menu actions (the slot's page and the library under it) left the menu stuck with
// no pause menu after, so a pick there returns to the library and Back resumes the game.
bool AddFileButtons(GuestCalls& g, const Source& src, uint32_t page, uint32_t scroll, const GameArt& art,
                    const std::vector<FileEntry>& files, int slot) {
  for (const FileEntry& f : files) {
    Choice c{0, Act::kPlace, slot, f.path, f.id, f.variant};
    const std::u16string name = f.nickname.empty() ? FigureName(art, c, f.display_name) : Utf16(f.nickname);
    if (!(c.item_def = AddButton(g, src, page, scroll, name))) return false;
    SetOnly(g, Member(c.item_def, "button action macros"), PickClose());
    g_choices.push_back(c);
  }
  return true;
}

std::vector<FileEntry> ScanFiles() {
  std::vector<FileEntry> files;
  for (const auto& figure : skylanders::portal::ScanFigureCatalog(FiguresDir())) {
    if (Hybrid() && UnderReal(figure.path)) continue;
    const auto data = skylanders::portal::LoadFigureFile(figure.path);
    const uint16_t id = data ? skylanders::portal::ReadFigureId(*data) : uint16_t(0xFFFF);
    const uint16_t variant = data ? skylanders::portal::ReadFigureVariant(*data) : uint16_t(0);
    const auto stats = data ? skylanders::portal::ParseFigureStats(*data) : std::nullopt;
    files.push_back({figure.path, figure.display_name, id, variant, GameElement(id, variant), stats ? stats->nickname : ""});
  }
  return files;
}

// Logs why the pages were not built, once per reason: AddPauseItem retries every frame.
bool NoPages(const char* why) {
  static const char* last = nullptr;
  if (why != last) REXLOG_WARN("portal picker: no pages, {}", why);
  last = why;
  return false;
}

// The library ("On the portal" buttons, then "My Skylanders") and a page per figure on the portal
// with Remove and the files to swap to. Returns false when "Game Paused" is not as expected.
bool BuildPages(GuestCalls& g, uint32_t defs, uint32_t pause, uint32_t item_src) {
  Source src{pause, item_src, SetAt(Member(pause, "back actions"), 0), 0, 0, -1, -1};
  src.scroll_index = WithMember(Member(pause, "extra def data"), "cols");
  src.scroll = src.scroll_index < 0 ? 0 : SetAt(Member(pause, "extra def data"), src.scroll_index);
  src.col = ColumnOf(src.scroll, item_src);
  src.open_index = WithMember(Member(item_src, "extra def data"), "open menu");
  if (Name(src.close_menu) != "Menu - Close Menu") return NoPages("the first back action is not Close Menu");
  if (!src.col) return NoPages("the Collections item has no column");
  if (src.open_index < 0) return NoPages("the Collections item opens no page");
  if (!g_title && !(g_title = NewTitle(g, TitleOf(item_src), u"Skylanders"))) return NoPages("could not clone the title");

  g_files = ScanFiles();
  g_close_menu = src.close_menu;
  g_choices.clear();
  g_pages.clear();
  g_sig = Signature();
  g_image = Target(Member(item_src, "image"));
  const GameArt& art = Art();
  uint32_t scroll = 0;
  const uint32_t library = NewPage(g, src, g_title, &scroll);
  if (!library) return NoPages("could not clone the library page");
  g_pages.push_back(library);

  // Remove shows the image of the pause menu's last item of its own (Main Menu, an exit sign).
  uint32_t remove_image = 0;
  for (uint32_t i = 0; i < SetCount(Member(pause, "menu options")); ++i) {
    const uint32_t option = SetAt(Member(pause, "menu options"), i);
    const uint32_t title = TitleOf(option);
    if (title != g_item_choose && title != g_item_library && title != g_item_create) remove_image = Target(Member(option, "image"));
  }
  struct Slot { int slot; uint32_t item; };
  std::vector<Slot> slot_pages;
  for (int slot : OccupiedSlots()) {
    const auto data = skylanders::GetSoftwarePortal()->Figure(slot);
    const auto source = skylanders::GetSoftwarePortal()->Source(slot);
    const bool real = IsReal(slot);
    const int player = PlayerOf(slot);
    Choice c{0, real ? Act::kNone : Act::kOpenSlot, slot, source.value_or(std::filesystem::path()),
             skylanders::portal::ReadFigureId(*data), skylanders::portal::ReadFigureVariant(*data)};
    const std::u16string name = SlotName(slot);
    std::u16string label = player >= 0 ? (player ? u"P2 " : u"P1 ") + name : name;
    REXLOG_INFO("portal picker: slot {} uid {:08X} player {}{}", slot, skylanders::portal::RealPortalBridge::UidOf(*data),
                player, real ? " (real toy)" : "");
    if (real) label += u" (Real)";
    if (!(c.item_def = AddButton(g, src, library, scroll, label))) return NoPages("could not clone a portal button");
    if (real) {
      ClearSet(g, Member(c.item_def, "button action macros"));  // a real toy is lifted off the real portal
    } else {
      uint32_t& title = g_slot_titles[slot];
      if (!title && !(title = NewTitle(g, TitleOf(item_src), u""))) return NoPages("could not clone a slot title");
      SetStringText(title, Utf16Keep(name));
      OpensPage(g, src, c.item_def, title);
      slot_pages.push_back({slot, c.item_def});
    }
    g_choices.push_back(c);
  }
  g_portal_buttons = g_choices.size();
  if (!AddFileButtons(g, src, library, scroll, art, g_files, -1)) return NoPages("could not clone a file button");
  for (const auto& path : Trashed()) {
    const auto data = skylanders::portal::LoadFigureFile(path);
    if (!data) continue;
    Choice c{0, Act::kUndelete, -1, path, skylanders::portal::ReadFigureId(*data), skylanders::portal::ReadFigureVariant(*data)};
    if (!(c.item_def = AddButton(g, src, library, scroll, u"Restore " + FigureName(art, c, skylanders::Utf8Path(path.stem()))))) {
      return NoPages("could not clone a restore button");
    }
    SetOnly(g, Member(c.item_def, "button action macros"), src.close_menu);
    g_choices.push_back(c);
  }
  // An empty library (no files, nothing on the portal) still gets the pause items: Create makes the first file.
  if (!g_choices.empty()) g.SetRef(Member(library, "default menu option"), g_choices.front().item_def);

  // Each slot's page: Remove, Delete (a Yes/No page), Backups (a page with one button per backup), the files.
  // Delete and a restore close only their own page, so they return to the slot's page (as a swap does).
  std::vector<uint32_t> more;
  for (const Slot& s : slot_pages) {
    const uint32_t page = NewPage(g, src, g_slot_titles[s.slot], &scroll);
    if (!page) return NoPages("could not clone a slot page");
    Choice remove{0, Act::kRemove, s.slot, {}, 0xFFFF, 0};
    if (!(remove.item_def = AddButton(g, src, page, scroll, u"Remove"))) return NoPages("could not clone a slot page");
    if (remove_image) g.SetRef(Member(remove.item_def, "image"), remove_image);
    remove.image = remove_image;
    SetOnly(g, Member(remove.item_def, "button action macros"), src.close_menu);
    g_choices.push_back(remove);
    // The game's Skylander Info screen belongs to a player, so only a figure in play can be renamed.
    if (PlayerOf(s.slot) >= 0) {
      Choice rename{0, Act::kRename, s.slot, {}, 0xFFFF, 0};
      if (!(rename.item_def = AddButton(g, src, page, scroll, u"Rename"))) return NoPages("could not clone a slot page");
      SetOnly(g, Member(rename.item_def, "button action macros"), src.close_menu);
      g_choices.push_back(rename);
    }
    const auto source = skylanders::GetSoftwarePortal()->Source(s.slot);
    const std::u16string name = Text(g_slot_titles[s.slot]);
    if (source) {
      uint32_t& ask_title = g_delete_titles[s.slot];
      if (!ask_title && !(ask_title = NewTitle(g, TitleOf(item_src), u""))) return NoPages("could not clone a slot page");
      SetStringText(ask_title, Utf16Keep(u"Delete " + name + u"?"));
      Choice del{0, Act::kNone, s.slot, *source, 0xFFFF, 0};
      if (!(del.item_def = AddButton(g, src, page, scroll, u"Delete"))) return NoPages("could not clone a slot page");
      if (remove_image) g.SetRef(Member(del.item_def, "image"), remove_image);
      del.image = remove_image;
      OpensPage(g, src, del.item_def, ask_title);
      g_choices.push_back(del);
      uint32_t scroll2 = 0;
      const uint32_t ask = NewPage(g, src, ask_title, &scroll2);
      if (!ask) return NoPages("could not clone a slot page");
      Choice yes{0, Act::kDelete, s.slot, *source, 0xFFFF, 0}, no{0, Act::kNone, s.slot, {}, 0xFFFF, 0};
      if (!(yes.item_def = AddButton(g, src, ask, scroll2, u"Yes"))) return NoPages("could not clone a slot page");
      if (!(no.item_def = AddButton(g, src, ask, scroll2, u"No"))) return NoPages("could not clone a slot page");
      SetOnly(g, Member(yes.item_def, "button action macros"), src.close_menu);
      SetOnly(g, Member(no.item_def, "button action macros"), src.close_menu);
      g_choices.push_back(yes);
      g_choices.push_back(no);
      g.SetRef(Member(ask, "default menu option"), no.item_def);  // as the game's own Yes/No prompts
      more.push_back(ask);

      const auto backups = BackupsOf(*source);
      if (!backups.empty()) {
        uint32_t& list_title = g_backup_titles[s.slot];
        if (!list_title && !(list_title = NewTitle(g, TitleOf(item_src), u""))) return NoPages("could not clone a slot page");
        SetStringText(list_title, Utf16Keep(u"Backups of " + name));
        Choice open{0, Act::kNone, s.slot, {}, 0xFFFF, 0};
        if (!(open.item_def = AddButton(g, src, page, scroll, u"Backups"))) return NoPages("could not clone a slot page");
        OpensPage(g, src, open.item_def, list_title);
        g_choices.push_back(open);
        const uint32_t list = NewPage(g, src, list_title, &scroll2);
        if (!list) return NoPages("could not clone a slot page");
        for (const auto& backup : backups) {
          std::string when = skylanders::Utf8Path(backup.stem());  // "2026-12-14 15-04-05"
          if (when.size() == 19) when[13] = when[16] = ':';
          Choice c{0, Act::kRestore, s.slot, backup, 0xFFFF, 0};
          if (!(c.item_def = AddButton(g, src, list, scroll2, Utf16(when)))) return NoPages("could not clone a slot page");
          SetOnly(g, Member(c.item_def, "button action macros"), src.close_menu);
          if (backup == backups.front()) g.SetRef(Member(list, "default menu option"), c.item_def);
          g_choices.push_back(c);
        }
        more.push_back(list);
      }
    }
    if (!AddFileButtons(g, src, page, scroll, art, g_files, s.slot)) return NoPages("could not clone a slot page");
    g.SetRef(Member(page, "default menu option"), remove.item_def);
    g_pages.push_back(page);
  }
  g_pages.insert(g_pages.end(), more.begin(), more.end());
  for (uint32_t page : g_pages) g.Append(defs, page);
  SetPortraits(g, art);
  REXLOG_INFO("portal picker: library {:08X} with {} on the portal and {} files, {} slot pages", library,
              g_portal_buttons, g_files.size(), slot_pages.size());
  return true;
}

void RemovePages(GuestCalls& g, uint32_t defs) {
  for (uint32_t page : g_pages) {
    const int index = IndexOf(defs, page);
    if (index >= 0) g.Call(kFnListRemove, U32(defs + 0x18), uint32_t(index));
  }
  g_pages.clear();
  g_choices.clear();
}

void EndCollection();

// The Collections page's "Skylanders" action, which streams the Collection archive and shows its element grid.
uint32_t ToyScreen(uint32_t defs) {
  const uint32_t item = ByTitle(Member(ByTitle(defs, "UI_Paused_Collection"), "menu options"), "UI_Collections_(1)_Toys");
  const uint32_t action = SetAt(Member(item, "button action macros"), 0);
  REXLOG_INFO("portal picker: Collections > Skylanders action {:08X} '{}'", action, Name(action));
  return Name(action) == "Pause Menu - Toy Collection Screen" ? action : 0;
}

// Adds our item and pages for a new "Game Paused" page def, or brings them up to date while "Game Paused" is shown.
void AddPauseItem(GuestCalls& g, uint32_t defs, uint32_t root) {
  const uint32_t pause = ByTitle(defs, "Game Paused");
  const uint32_t options = Member(pause, "menu options");
  const uint32_t source = ByTitle(options, "UI_Paused_Collection");
  const bool choose = Waiting();
  // Right after a pick the new character is not loaded yet; its portrait is looked for on the next pause.
  const bool portraits = !g_unpause;
  for (uint32_t i = 0; pause == g_pause && IndexOf(defs, Page()) >= 0 && i < SetCount(options); ++i) {
    const uint32_t title_ref = Member(SetAt(options, i), "title");
    const uint32_t title = Target(title_ref);
    if (!title || (title != g_item_choose && title != g_item_library)) continue;
    const uint32_t want = choose ? g_item_choose : g_item_library;
    if (title != want) g.SetRef(title_ref, want);
    // A toy put on or lifted off the real portal changes the library; never rebuild a page that is shown.
    // Checked twice a second: the signature lists the figures folder.
    static auto checked = std::chrono::steady_clock::time_point();
    const auto now = std::chrono::steady_clock::now();
    const bool on_pause = Path(root, {"current menu", "menu def"}) == pause &&
                          (g_files_changed || now - checked > std::chrono::milliseconds(500));
    if (on_pause) checked = now, g_files_changed = false;
    if (on_pause && source && Signature() != g_sig) {
      RemovePages(g, defs);
      if (BuildPages(g, defs, pause, source)) REXLOG_INFO("portal picker: library rebuilt, the portal changed");
      else RemovePages(g, defs);
    } else if (portraits) {
      SetPortraits(g, Art());
    }
    return;
  }
  if (!source) return;
  const int old = IndexOf(defs, Page());
  if (Page() && old < 0) {
    // A level load resets "menu page definitions"; its archives are freed and may load again at the same addresses.
    g_art = {};
    g_art_tries = 3;
    EndCollection();
    REXLOG_INFO("portal picker: page definitions were reset (level load); heap scan cache cleared");
  }
  const bool keep = old >= 0 && Signature() == g_sig;
  REXLOG_INFO("portal picker: new Game Paused {:08X} (was {:08X}), pages {}", pause, g_pause,
              keep ? "kept" : old >= 0 ? "rebuilt, the portal or the figure files changed" : "built");
  g_pause = pause;
  if (keep) {
    if (portraits) SetPortraits(g, Art());
  } else {
    RemovePages(g, defs);
    if (!BuildPages(g, defs, pause, source)) {
      RemovePages(g, defs);
      static uint32_t warned = 0;  // the build is retried every frame
      if (warned != pause) REXLOG_WARN("portal picker: could not build the pages (Game Paused changed)");
      warned = pause;
      return;
    }
  }
  const uint32_t extra = Member(source, "extra def data");
  const int open_index = WithMember(extra, "open menu");
  const uint32_t scroll = EntryWithMember(Member(pause, "extra def data"), "cols");
  const uint32_t col_src = ColumnOf(scroll, source);
  if (!g_item_choose) g_item_choose = NewTitle(g, TitleOf(source), u"Choose a Skylander");
  if (!g_item_library) g_item_library = NewTitle(g, TitleOf(source), u"Skylanders");
  if (!g_item_create) g_item_create = NewTitle(g, TitleOf(source), u"Create a Skylander");
  const uint32_t item = open_index >= 0 ? g.Clone(source) : 0;
  const uint32_t open = item ? g.Clone(SetAt(extra, open_index)) : 0;
  const uint32_t col = open ? g.Clone(col_src) : 0;
  if (!col || !g_item_choose || !g_item_library) return;
  // A player waiting for a figure wants a file, not the figures already on the portal.
  const size_t focus = choose && g_portal_buttons < g_choices.size() ? g_portal_buttons : 0;
  if (focus < g_choices.size()) g.SetRef(Member(Page(), "default menu option"), g_choices[focus].item_def);
  g.SetRef(Member(item, "title"), choose ? g_item_choose : g_item_library);
  g.SetRef(Member(open, "open menu"), g_title);
  SetEntry(Member(item, "extra def data"), open_index, open);
  SetOnly(g, Member(col, "items"), item);
  g_open_macro = SetAt(Member(source, "button action macros"), 0);
  g_open_src = SetAt(extra, open_index);
  // A global macro; the Collections page is not defined on every pause open.
  if (const uint32_t toy = ToyScreen(defs)) g_toy_screen = toy;
  if (g_toy_screen) SetOnly(g, Member(item, "button action macros"), g_toy_screen);
  g_pause_item = item;
  // The create item runs the same load; the accept hook tells the two apart.
  g_create_item = g_toy_screen && g_item_create ? g.Clone(source) : 0;
  const uint32_t create_col = g_create_item ? g.Clone(col_src) : 0;
  if (create_col) {
    g.SetRef(Member(g_create_item, "title"), g_item_create);
    SetOnly(g, Member(g_create_item, "button action macros"), g_toy_screen);
    SetOnly(g, Member(create_col, "items"), g_create_item);
  }
  // At the prompt the item is what the player came for: first, focused and in view (focus does not scroll).
  const int at = choose ? 0 : int(SetCount(options));
  InsertAt(g, Member(scroll, "cols"), col, at);
  InsertAt(g, options, item, at);
  if (create_col) {
    InsertAt(g, Member(scroll, "cols"), create_col, at + 1);
    InsertAt(g, options, g_create_item, at + 1);
  }
  if (choose) g.SetRef(Member(pause, "default menu option"), item);
  REXLOG_INFO("portal picker: added '{}'{} to Game Paused", choose ? "Choose a Skylander" : "Skylanders",
              create_col ? " and 'Create a Skylander'" : "");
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
// Not in the battle levels: their figure screen opens no pause menu.
void HintAtPrompt() {
  static uint32_t text = 0;
  static std::u16string plain, hint;
  static int shown = -1;
  if (!text) {
    const GameArt& art = g_art.scans ? g_art : Art();
    const auto it = art.strings.find(kPromptText);
    text = it == art.strings.end() ? 0 : it->second;
    if (!U32(text + 0x18)) {
      REXLOG_WARN("portal picker: prompt text not found ({:08X})", text);
      text = 1;
      return;
    }
    plain = Text(text);
    hint = plain + u" Press START, then pick Choose a Skylander.";
  }
  if (text == 1) return;
  const uint32_t versus = g_art.versus && Still(g_art.versus, g_art.versus_vt, "Versus_Mode") ? U32(g_art.versus + 0x20) : 0;
  const int want = versus ? 0 : 1;
  if (want == shown) return;
  shown = want;
  SetStringText(text, want ? hint.c_str() : plain.c_str());
  REXLOG_INFO("portal picker: prompt text {:08X} {} the hint (Versus_Mode {:08X} = {})", text, want ? "has" : "without",
              g_art.versus, versus);
}

// ---- The game's Collection pages, rewritten for the figure files.

void ScanCollection() {
  const auto t0 = std::chrono::steady_clock::now();
  g_coll.clear();
  ScanHeap([](uint32_t a, uint32_t vt) {
    if (vt != kVtSpriteInfo) return false;
    const std::string n = Name(a);
    if (n.starts_with("Collection_MinionIcon_") || n.starts_with("Sky2 CC Item Back")) g_coll.emplace(n, a);
    return false;
  });
  REXLOG_INFO("portal picker: {} Collection sprites, scan {} ms", g_coll.size(),
              std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count());
}

// The first loaded sprite whose name starts with `prefix`.
uint32_t CollSprite(const std::string& prefix) {
  const auto it = g_coll.lower_bound(prefix);
  return it != g_coll.end() && it->first.starts_with(prefix) ? it->second : 0;
}

// The Collection portrait of a figure: the variant's own when the archive has one, else the base one.
uint32_t CollPortrait(const FileEntry& f) {
  const Choice c{0, Act::kPlace, -1, f.path, f.id, f.variant};
  const uint16_t base = BaseId(c);
  std::string own;
  if (c.id >= 400 && c.id < 500) own = fmt::format("Collection_MinionIcon_{}_", c.id);
  else if (Legendary(c)) own = fmt::format("Collection_MinionIcon_Leg_{:03}_", base);
  else if (c.variant & 0x800) own = fmt::format("Collection_MinionIcon_Series2_{:03}", base);
  else if (c.variant & 0x200) own = fmt::format("Collection_MinionIcon_LightCore_{:03}", base);
  if (uint32_t s = own.empty() ? 0 : CollSprite(own)) return s;
  const auto it = g_coll.find(fmt::format("Collection_MinionIcon_{:03}", base));
  return it == g_coll.end() ? 0 : it->second;
}

void SetMinionCount(uint32_t item, int count) {
  const uint32_t v = Member(EntryWithMember(Member(item, "extra def data"), "minion count"), "minion count");
  if (v) W32(v + 0x20, uint32_t(count));
}

// The portal page's buttons of characters that are not loaded show the Collections chest; while the
// Collection is open they show its portrait. ReturnPortraits runs before the game frees the archive.
void LendPortraits(GuestCalls& g) {
  for (const Choice& c : g_choices) {
    if (c.act == Act::kRemove || c.image != g_image) continue;
    const uint32_t portrait = CollPortrait({c.path, {}, c.id, c.variant, -1});
    if (!portrait) continue;
    g.SetRef(Member(c.item_def, "image"), portrait);
    g_lent.push_back(c.item_def);
  }
}

void ReturnPortraits(GuestCalls& g) {
  for (uint32_t item : g_lent) {
    const auto it = std::find_if(g_choices.begin(), g_choices.end(), [&](const Choice& c) { return c.item_def == item; });
    if (it != g_choices.end()) g.SetRef(Member(item, "image"), it->image);
  }
  g_lent.clear();
}

// The game's carousel in the create mode: it already lists every character of the element; A on
// one makes a blank figure file of it. Items that are not a figure Giants loads do nothing.
void CreateCarousel(GuestCalls& g, uint32_t page) {
  const uint32_t options = Member(page, "menu options");
  int made = 0;
  for (uint32_t i = 0; i < SetCount(options); ++i) {
    const uint32_t item = SetAt(options, i);
    const std::string image = Name(Target(Member(item, "image")));
    const std::string prefix = "Collection_MinionIcon_";
    int id = -1;
    if (image.size() == prefix.size() + 3 && image.starts_with(prefix)) id = std::atoi(image.c_str() + prefix.size());
    const auto* sky = id >= 0 ? BaseFigure(uint16_t(id)) : nullptr;
    const uint32_t slot = EntryWithMember(Member(item, "extra def data"), "toy is collected");
    if (const uint32_t movie = Member(slot, "movie ref")) g.SetRef(movie, 0);
    ClearSet(g, Member(item, "adds prompts"));
    if (!sky) {
      ClearSet(g, Member(item, "button action macros"));
      g_coll_choices.push_back({item, Act::kNone, -1, {}, 0xFFFF, 0});
      continue;
    }
    if (const uint32_t owned = Member(slot, "toy is collected")) W32(owned + 0x20, 1);
    SetOnly(g, Member(item, "button action macros"), PickClose());
    g_coll_choices.push_back({item, Act::kCreate, -1, {}, sky->id, sky->variant});
    ++made;
  }
  REXLOG_INFO("portal picker: carousel {:08X} element {}: {} of {} characters can be created", page, g_open_element, made,
              SetCount(options));
}

// A figure on the portal by the name its player knows: its nickname, else the character's name.
std::u16string SlotName(int slot) {
  const auto data = skylanders::GetSoftwarePortal()->Figure(slot);
  if (!data) return {};
  if (const auto stats = skylanders::portal::ParseFigureStats(*data); stats && !stats->nickname.empty()) {
    return Utf16(stats->nickname);
  }
  const Choice c{0, Act::kNone, slot, {}, skylanders::portal::ReadFigureId(*data), skylanders::portal::ReadFigureVariant(*data)};
  return FigureName(Art(), c, skylanders::portal::FigureDisplayName(*data));
}

// The grid's centre card names who is on the portal: player 1's figure, player 2's name under it, or
// "Portal empty".
void PortalCard(GuestCalls& g, uint32_t item) {
  int first = -1, second = -1;
  const std::vector<int> slots = OccupiedSlots();
  for (int slot : slots) {
    if (PlayerOf(slot) == 0) first = slot;
    if (PlayerOf(slot) == 1) second = slot;
  }
  if (first < 0 && second < 0 && !slots.empty()) first = slots.front();
  std::u16string text = u"Portal empty";
  if (first >= 0) text = SlotName(first);
  if (second >= 0) text = first >= 0 ? text + u"\nP2: " + SlotName(second) : u"P2: " + SlotName(second);
  if (!g_portal_title) g_portal_title = NewTitle(g, TitleOf(item), u"");
  if (g_portal_title) {
    SetStringText(g_portal_title, Utf16Keep(text));
    g.SetRef(Member(item, "title"), g_portal_title);
  }
  SetMinionCount(item, int(slots.size()));  // the card always draws its big number, so no portrait under it
}

// The element grid: cards of elements with figure files light up and show the count, the others
// stay dark and do nothing; the TOTAL card in the middle opens our page (portal figures and files).
void RewriteGrid(GuestCalls& g, uint32_t grid) {
  const uint32_t options = Member(grid, "menu options");
  for (uint32_t i = 0; i < SetCount(options); ++i) {
    if (g_grid_elem.contains(SetAt(options, i))) return;  // done
  }
  REXLOG_INFO("portal picker: Collection loaded in {} ms", std::chrono::duration_cast<std::chrono::milliseconds>(
                                                                std::chrono::steady_clock::now() - g_load_t0).count());
  ScanCollection();
  int counts[8] = {};
  if (g_create) {
    BaseCounts(counts);
  } else {
    for (const FileEntry& f : g_files) {
      if (f.element >= 0) ++counts[f.element];
    }
  }
  for (uint32_t i = 0; i < SetCount(options); ++i) {
    const uint32_t item = SetAt(options, i);
    const std::string key = Name(TitleOf(item));
    if (key.starts_with("UI_ElementName_(") && key.size() > 17) {
      const int n = key[16] - '0';
      if (n < 0 || n > 7) continue;
      g_grid_elem[item] = n;
      // The image button draws its desc's "image sprite"; the element name shows only with a "minion count".
      const uint32_t card = CollSprite(fmt::format("Sky2 CC Item Back {} {:02}", counts[n] ? "On" : "Off", n));
      const uint32_t desc = EntryWithMember(Member(item, "extra def data"), "image sprite");
      if (card && desc) g.SetRef(Member(desc, "image sprite"), card);
      SetMinionCount(item, counts[n]);
      if (!counts[n]) {
        ClearSet(g, Member(item, "button action macros"));
        continue;
      }
      if (g_create) continue;  // the game's element names
      if (!g_elem_titles[n]) g_elem_titles[n] = g.Clone(TitleOf(item));
      if (!g_elem_titles[n]) continue;
      SetStringText(g_elem_titles[n], Utf16Keep(Text(TitleOf(item)) + u" (" + Utf16(std::to_string(counts[n])) + u")"));
      g.SetRef(Member(item, "title"), g_elem_titles[n]);
    } else if (key == "Sky2CollectionMenu_ItemTotal" && g_create) {
      g_grid_elem[item] = -1;
      int total = 0;
      for (int n : counts) total += n;
      SetMinionCount(item, total);
      ClearSet(g, Member(item, "button action macros"));
      if (!g_create_title) g_create_title = NewTitle(g, TitleOf(item), u"Create a Skylander");
      if (g_create_title) g.SetRef(Member(item, "title"), g_create_title);
    } else if (key == "Sky2CollectionMenu_ItemTotal") {
      g_grid_elem[item] = -1;
      PortalCard(g, item);
      g_portal_item = item;
      // Opening the portal page with nothing on the portal floods access violations (seen at the prompt).
      if (OccupiedSlots().empty()) {
        ClearSet(g, Member(item, "button action macros"));
        continue;
      }
      const uint32_t open = g_open_src && g_open_macro && Page() ? g.Clone(g_open_src) : 0;
      if (!open) {
        ClearSet(g, Member(item, "button action macros"));  // opened from the prompt before any pause: no page yet
        continue;
      }
      g.SetRef(Member(open, "open menu"), g_title);
      g.Append(Member(item, "extra def data"), open);
      SetOnly(g, Member(item, "button action macros"), g_open_macro);
    }
  }
  for (uint32_t i = 0; i < SetCount(options); ++i) {
    const auto it = g_grid_elem.find(SetAt(options, i));
    if (it != g_grid_elem.end() && it->second >= 0 && counts[it->second]) {
      g.SetRef(Member(grid, "default menu option"), it->first);
      break;
    }
  }
  if (!g_create) LendPortraits(g);
  REXLOG_INFO("portal picker: element grid {:08X} rewritten, {}", grid,
              g_create ? std::string("to create a figure") : fmt::format("{} files", g_files.size()));
}

// The game's type string of a variant figure ("ToyType_Legendary", "ToyType_Series2", "ToyType_Polar"),
// from its catalog name; 0 for a base figure or one the catalog does not know.
uint32_t SubtypeString(uint16_t id, uint16_t variant) {
  const auto* sky = skylanders::portal::FindSkylander(id, variant);
  if (!sky) return 0;
  const std::string_view name = sky->name;
  std::string key;
  if (name.find("Series 2") != name.npos) key = "Series2";
  else if (name.find("LightCore") != name.npos) key = "LightCore";
  else if (name.starts_with("Legendary")) key = "Legendary";
  else if (const size_t space = name.find(' '); space != name.npos) key = std::string(name.substr(0, space));
  const auto it = key.empty() ? g_art.strings.end() : g_art.strings.find("ToyType_" + key);
  return it != g_art.strings.end() && Still(it->second, kVtStringInfo, it->first) ? it->second : 0;
}

// The game's carousel entries we replace. Released during the page's show they crash the game (a call to
// address 0); kept, they outlive the Collection archive they point into (the Hats hang). So they move
// past the set's count and are released once the page is up, while the archive is still loaded.
struct Hidden { uint32_t set, total, shown; };
std::vector<Hidden> g_hidden;

// Moves the first `n` entries behind the others and hides them past the count.
void HideFirst(uint32_t set, uint32_t n) {
  const uint32_t total = SetCount(set);
  if (!n || n > total) return;
  std::vector<uint32_t> v;
  for (uint32_t i = 0; i < total; ++i) v.push_back(SetAt(set, i));
  std::rotate(v.begin(), v.begin() + n, v.end());
  for (uint32_t i = 0; i < total; ++i) SetEntry(set, int(i), v[i]);
  W32(U32(set + 0x18) + 8, total - n);
  g_hidden.push_back({set, total, total - n});
}

void ReleaseHidden(GuestCalls& g) {
  for (const Hidden& h : g_hidden) {
    if (SetCount(h.set) != h.shown) continue;  // changed by the game since; leave it
    W32(U32(h.set + 0x18) + 8, h.total);
    for (uint32_t i = h.total; i > h.shown; --i) g.RemoveAt(h.set, i - 1);
    REXLOG_INFO("portal picker: released {} replaced carousel entries of {:08X}", h.total - h.shown, h.set);
  }
  g_hidden.clear();
}

// The carousel of one element: one portrait per figure file of that element, cloned from the game's
// item of the same character (its name plate and ring); A places the figure.
void RewriteCarousel(GuestCalls& g, uint32_t page) {
  const uint32_t options = Member(page, "menu options");
  const uint32_t first = SetAt(options, 0);
  if (!first || g_open_element < 0) return;
  for (const Choice& c : g_coll_choices) {
    if (c.item_def == first) return;  // done
  }
  if (g_create) return CreateCarousel(g, page);
  const uint32_t scroll = EntryWithMember(Member(page, "extra def data"), "cols");
  const uint32_t col_src = ColumnOf(scroll, first);
  if (!col_src || !g_close_menu) {
    REXLOG_WARN("portal picker: carousel {:08X} not as expected (scroll {:08X})", page, scroll);
    return;
  }
  std::map<std::string, uint32_t> by_image;
  for (uint32_t i = 0; i < SetCount(options); ++i) by_image.emplace(Name(Target(Member(SetAt(options, i), "image"))), SetAt(options, i));
  std::vector<uint32_t> items;
  for (const FileEntry& f : g_files) {
    if (f.element != g_open_element) continue;
    const Choice c{0, Act::kPlace, -1, f.path, f.id, f.variant};
    const auto it = by_image.find(fmt::format("Collection_MinionIcon_{:03}", BaseId(c)));
    const uint32_t item = g.Clone(it == by_image.end() ? first : it->second);
    if (!item) continue;
    if (uint32_t portrait = CollPortrait(f)) g.SetRef(Member(item, "image"), portrait);
    const uint32_t slot = EntryWithMember(Member(item, "extra def data"), "toy is collected");
    if (const uint32_t owned = Member(slot, "toy is collected")) W32(owned + 0x20, 1);
    // The name plate reads the character's name from the base item; the line above it shows a nickname in
    // quotes, as Skylander Info does, else a variant's type ("Legendary").
    const uint32_t subtype_ref = Member(slot, "subtype string");
    const uint32_t nick = f.nickname.empty() || !subtype_ref ? 0 : NewTitle(g, TitleOf(item), Utf16("\"" + f.nickname + "\""));
    if (nick) {
      g.SetRef(subtype_ref, nick);
      g.Release(nick);
    } else if (const uint32_t subtype = SubtypeString(f.id, f.variant)) {
      g.SetRef(subtype_ref, subtype);
    }
    // A places the figure: no "Play Movie" prompt or movie badge.
    if (const uint32_t movie = Member(slot, "movie ref")) g.SetRef(movie, 0);
    // With these two cleared the badge is gone and the name plate stays ("Series 1"); which one draws it is not known.
    for (const char* flag : {"has soul gem", "is 2011 toy"}) {
      if (const uint32_t v = Member(slot, flag)) W32(v + 0x20, 0);
    }
    ClearSet(g, Member(item, "adds prompts"));
    SetOnly(g, Member(item, "button action macros"), PickClose());
    g_coll_choices.push_back({item, Act::kPlace, -1, f.path, f.id, f.variant});
    items.push_back(item);
  }
  if (items.empty()) return;
  const uint32_t cols = Member(scroll, "cols");
  const uint32_t old_items = SetCount(options), old_cols = SetCount(cols);
  for (uint32_t item : items) {
    const uint32_t col = g.Clone(col_src);
    if (!col) continue;
    SetOnly(g, Member(col, "items"), item);
    g.Append(cols, col);
    g.Append(options, item);
  }
  HideFirst(options, old_items);
  HideFirst(cols, old_cols);
  g.SetRef(Member(page, "default menu option"), items.front());
  REXLOG_INFO("portal picker: carousel {:08X} element {} rewritten with {} figures", page, g_open_element, items.size());
}

void UpdateCollection(GuestCalls& g, uint32_t defs) {
  for (uint32_t i = 0; i < SetCount(defs); ++i) {
    const uint32_t def = SetAt(defs, i);
    const std::string title = Name(TitleOf(def));
    if (title == "Sky2CollectionMenu_Title") RewriteGrid(g, def);
    if (title == "Sky2CollectionMenu_TitleAll") RewriteCarousel(g, def);
  }
}

// The game frees the archive after this; nothing of ours points into it.
uint32_t g_total_page = 0;  // the carousel whose header count is ours

// Two names ("P2: ...") on the centre card run past its bottom edge; the name sprite is drawn smaller then
// (its scale is a percentage).
void FitCardName(uint32_t root) {
  const uint32_t top = Path(root, {"current menu", "menu def"});
  if (!g_portal_item || top == g_card_page || Name(TitleOf(top)) != "Sky2CollectionMenu_Title" ||
      SetCount(Member(root, "current page animations"))) {
    return;
  }
  g_card_page = top;
  if (Text(TitleOf(g_portal_item)).find(u'\n') == std::u16string::npos) return;
  const uint32_t items = Member(Target(Member(root, "current menu")), "items");
  uint32_t info = 0;
  for (uint32_t i = 0; i < SetCount(items) && !info; ++i) {
    if (Target(Member(SetAt(items, i), "item def")) == g_portal_item) info = SetAt(items, i);
  }
  const uint32_t extra = Member(info, "extra data");
  uint32_t name = 0;
  for (uint32_t i = 0; i < SetCount(extra) && !name; ++i) name = Target(Member(SetAt(extra, i), "element name ref"));
  if (!Readable(name)) return;
  W32(name + 0xBC, std::bit_cast<uint32_t>(62.0f));
  W32(name + 0xC0, std::bit_cast<uint32_t>(62.0f));
}

// The carousel header ("Fire: 0 TOTAL") counts the game's own collected toys. Once the carousel is up,
// its number becomes the number of figures to pick, or of characters to create.
void FixTotal(uint32_t root) {
  const uint32_t top = Path(root, {"current menu", "menu def"});
  if (top == g_total_page || Name(TitleOf(top)) != "Sky2CollectionMenu_TitleAll" ||
      SetCount(Member(root, "current page animations"))) {
    return;
  }
  const uint32_t sprite = Target(Member(Sub(root, "framing control"), "title text sprite"));
  const uint32_t text_info = sprite ? U32(sprite + 0xD4) : 0;
  if (!Readable(text_info) || U32(text_info) != kVtStringInfo) return;
  g_total_page = top;
  const uint32_t options = Member(top, "menu options");
  int n = 0;
  for (const Choice& c : g_coll_choices) {
    if ((c.act == Act::kPlace || c.act == Act::kCreate) && IndexOf(options, c.item_def) >= 0) ++n;
  }
  // The text is "Fire: @ TOTAL"; the sprite draws its number (an integer at +0xD8) in place of the '@'.
  if (Text(text_info).find(u'@') == std::u16string::npos) return;
  W32(sprite + 0xD8, uint32_t(n));
  W32(sprite + 0xA8, U32(sprite + 0xA8) | 0x20000000);  // redraw the text
  REXLOG_INFO("portal picker: carousel header count {}", n);
}

void EndCollection() {
  if (g_library) REXLOG_INFO("portal picker: Collection closed");
  g_total_page = g_portal_item = g_card_page = 0;
  if (g_pause_off && Still(g_pause_off, kVtScriptValue, "pause disabled")) W32(g_pause_off + 0x20, 0);
  g_pause_off = 0;
  g_library = false;
  g_create = false;
  g_lent.clear();
  g_coll.clear();
  g_grid_elem.clear();
  g_coll_choices.clear();
  g_open_element = -1;
}

// The menu controller ("physical controller N"): buttons held now at +0x14C, last frame at +0x148.
constexpr uint32_t kPadNow = 0x14C, kPadLast = 0x148, kPadB = 0x20080, kPadStart = 0x1000;

// A page the close walks back through: ours (the library and its pages) and the Collection's grid and carousels.
bool Closable(uint32_t def) {
  const std::string title = Name(TitleOf(def));
  return def && (std::find(g_pages.begin(), g_pages.end(), def) != g_pages.end() ||
                 title == "Sky2CollectionMenu_Title" || title == "Sky2CollectionMenu_TitleAll");
}

std::vector<uint32_t> g_fast_backs;  // back-action sets of our pages that close immediately during a close-all

// During a close-all each of our pages and the Collection's closes with "Close Menu Immediately", one per frame.
void FastBack(GuestCalls& g, uint32_t def) {
  const uint32_t backs = Member(def, "back actions");
  if (!g_close_menu || !FindCloseNow() || SetCount(backs) != 1 || SetAt(backs, 0) != g_close_menu) return;
  SetOnly(g, backs, g_close_now);
  if (std::find(g_pages.begin(), g_pages.end(), def) != g_pages.end()) g_fast_backs.push_back(backs);
}

void RestoreBacks(GuestCalls& g) {
  for (uint32_t backs : g_fast_backs)
    if (SetCount(backs) == 1 && SetAt(backs, 0) == g_close_now) SetOnly(g, backs, g_close_menu);
  g_fast_backs.clear();
}

void StartCloseAll(uint32_t from) {
  g_close_all = true;
  g_close_from = from;
  g_close_t0 = g_back_t = std::chrono::steady_clock::now();
}

void CloseAll(PPCContext& ctx, uint8_t* base, uint32_t root, const std::string& macro) {
  if (g_poked) {
    W32(g_poked + kPadNow, g_poked_cur);
    W32(g_poked + kPadLast, g_poked_prev);
    g_poked = 0;
  }
  const uint32_t top = Path(root, {"current menu", "menu def"});
  const uint32_t pad = Path(root, {"input scratch", "controller"});
  if (!g_close_all) {
    // START on these pages does nothing in the game; here it returns to play like START on the pause menu.
    if (Closable(top) && pad && (U32(pad + kPadNow) & ~U32(pad + kPadLast) & kPadStart)) {
      StartCloseAll(0);
      g_unpause = true;
      REXLOG_INFO("portal picker: START on a library page, closing the menus");
    }
    return;
  }
  const auto now = std::chrono::steady_clock::now();
  // Back on "Game Paused" resumes play, as the player's own Back does.
  const bool closable = Closable(top) || Name(TitleOf(top)) == "Game Paused";
  // Between two pages no page is current for a few frames.
  if (!top && Name(TitleOf(g_close_from)) != "Game Paused" && now - g_back_t < std::chrono::seconds(2)) return;
  if (!closable || now - g_close_t0 > std::chrono::seconds(10)) {
    if (closable) REXLOG_WARN("portal picker: the menus did not close");
    REXLOG_INFO("portal picker: close-all ends on '{}'", Name(TitleOf(top)));
    // A library the prompt opened has no pause menu under it; a pending unpause would close the next one at once.
    if (!g_unpause_set) g_unpause = false;
    g_close_all = false;
    GuestCalls g(ctx, base);
    RestoreBacks(g);
    return;
  }
  // Pages that close immediately take a Back every frame; the page coming up need not finish animating in.
  const bool fast = Closable(top) && PickClose() == g_close_now;
  // The menus take no input while a page animates in; dropping its animations lets this frame's Back through.
  if (fast && macro == "Menu - Control Menus") {
    GuestCalls g(ctx, base);
    ClearSet(g, Member(root, "current page animations"));
    ClearSet(g, Member(root, "current blocking menu item animations"));
  }
  // One Back per page: wait until the page under the last one is up and done animating.
  const bool settled = !SetCount(Member(root, "current page animations")) &&
                       !SetCount(Member(root, "current blocking menu item animations"));
  // A START still held when play resumes would pause the game again.
  if (macro != "Input Method - Activate Button - Cancel Button" || !pad || (U32(pad + kPadNow) & kPadStart) ||
      (!fast && (!settled || (top == g_close_from && now - g_back_t < std::chrono::seconds(1))))) {
    return;
  }
  if (fast) {
    GuestCalls g(ctx, base);
    FastBack(g, top);
  }
  g_poked = pad;
  g_poked_cur = U32(pad + kPadNow);
  g_poked_prev = U32(pad + kPadLast);
  W32(pad + kPadNow, g_poked_cur | kPadB);
  W32(pad + kPadLast, g_poked_prev & ~kPadB);
  g_close_from = top;
  g_back_t = now;
}

void Unpause(uint32_t root) {
  // Rename resumes play from the library page too (a second "Menu - Close Menu" in one action breaks the stack).
  const bool library = g_rename_player >= 0 && Path(root, {"current menu", "menu def"}) == Page();
  if (!library && Name(Path(root, {"current menu", "menu def", "title"})) != "Game Paused") {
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

void Changed() {
  g_unpause = true;
  g_art.sprites.clear();  // the swapped-out character's sprites are freed, even when the same figure comes back
  g_art_tries = 3;
}

// Opens the game's own nickname keyboard for a player, as the game does from Back > Manage > Nickname.
// Each call does the next step: ask for Skylander Info ("Portal - Bring Up Champion Details for Player"
// in PortalManager.ai, done by hand: the same two variables and queued macro); once its page is up, run
// "Manage - Change Name" from the same update set; take it out when it has made the keyboard.
void Rename(GuestCalls& g, uint32_t root, const std::string& macro) {
  const auto since = std::chrono::steady_clock::now() - g_rename_t0;
  // "Portal - Champion Details Check Ok" drops the request while any menu is up or animating.
  const bool settled = !SetCount(Member(root, "current page animations"));
  const uint32_t update = Member(g_update_controls, "update macros");
  if (g_rename_step != RenameStep::kKeyboardShown && since > std::chrono::seconds(15)) {
    REXLOG_WARN("portal picker: rename: Skylander Info did not open");
    g_rename_player = -1;
    return;
  }
  if (g_rename_step == RenameStep::kOpenInfo) {
    if (!settled || SetCount(Member(root, "current menus")) || SetCount(Member(root, "menu stack"))) return;
    const uint32_t spec_vt = U32(g_close_menu);
    uint32_t state = 0, player_ref = 0, queue = 0;
    g_update_controls = 0;
    ScanHeap([&](uint32_t a, uint32_t vt) {
      if (vt == kVtScriptValue || vt == kVtScriptReference || vt == kVtScriptStructure || vt == spec_vt) {
        const std::string n = Name(a);
        if (vt == kVtScriptValue && n == "champion details state") state = a;
        if (vt == kVtScriptReference && n == "champion details for player") player_ref = a;
        if (vt == kVtScriptStructure && n == "System Update Controls") g_update_controls = a;
        if (vt == spec_vt && n == "Portal - Queue Bring up Champion Details") queue = a;
      }
      return state && player_ref && g_update_controls && queue;
    });
    const uint32_t players = Target(Member(PortalData(), "player joined data"));
    const uint32_t joined = uint32_t(g_rename_player) < SetCount(players) ? SetAt(players, g_rename_player) : 0;
    const uint32_t set = Member(g_update_controls, "update macros");
    REXLOG_INFO("portal picker: rename P{}: state {:08X} player {:08X} update {:08X} queue {:08X} joined {:08X}",
                g_rename_player + 1, state, player_ref, set, queue, joined);
    if (!state || !player_ref || !set || !queue || !joined) {
      g_rename_player = -1;
      return;
    }
    W32(state + 0x20, 1);
    g.SetRef(player_ref, joined);
    g.Append(set, queue);
    g_rename_step = RenameStep::kAddKeyboard;
    g_rename_t0 = std::chrono::steady_clock::now();
    return;
  }
  if (g_rename_step == RenameStep::kAddKeyboard) {
    const uint32_t info = ByTitle(Member(root, "menu page definitions"), "Title_Statsmenu");
    if (!info || !settled || info != Path(root, {"current menu", "menu def"})) return;
    // Its archive (misc/UI_StatsScreen) is loaded once the page is up.
    if (!Still(g_change_name, U32(g_close_menu), "Manage - Change Name")) g_change_name = FindNamed(U32(g_close_menu), "Manage - Change Name");
    if (!g_change_name) return;
    g.Append(update, g_change_name);
    g_rename_step = RenameStep::kKeyboardShown;
    g_rename_t0 = std::chrono::steady_clock::now();
    return;
  }
  // Out again once it runs, or the next tick would run it again (a guest's figure gets a Yes/No prompt instead).
  const bool ran = macro == "Manage - Change Name" || macro == "UI - Keyboard - Create Keyboard" ||
                   macro == "Menu - Confirmation Prompt Define";
  if (!ran && since < std::chrono::seconds(5)) return;
  const int index = IndexOf(update, g_change_name);
  if (index >= 0) g.RemoveAt(update, uint32_t(index));
  REXLOG_INFO("portal picker: rename: '{}' ran", ran ? macro : "nothing");
  g_rename_player = -1;
}

// ---- The element grid opened by the portal prompt itself (portal_open_figures).

bool PromptPage(uint32_t root) {
  const std::string title = Name(Path(root, {"current menu", "menu def", "title"}));
  return title == "PortalPrompt_AtoJoin" || title == "< Join Game";
}

// The portal state machine's state ("Portal Control - Portal - 0 - Idle P1 Only"), empty when there is none.
std::string PortalState() {
  const uint32_t manager = Target(Member(PortalData(), "portal manager"));
  uint32_t state = Target(Member(manager, "current state"));
  if (!state) state = Target(Member(manager, "current state name"));
  std::string name = Name(state);
  if (name.empty() && state) {
    for (char16_t c : Text(state)) name += c < 0x80 ? char(c) : '?';
  }
  return name;
}

// The game waits for a figure for a player. Not "Portal - 0 - Idle", where a battle level offers a figure already on
// the portal ("Press A to use this Skylander, or choose another").
bool WantsFigure(const std::string& state) {
  if (state.empty()) return OccupiedSlots().empty();
  // Not "Idle P2 Only": a battle's player 2 carousel loops on guest access violations (read of 0x8).
  return state.ends_with("Idle P1 Only");
}

// The prompt runs the game's own Collections > Skylanders load, as our pause item does: "Pause Menu - Toy
// Collection Screen" from "System Update Controls" "update macros" (Rename's way), taken out once it ran. Once per
// prompt: backing out of the grid shows the prompt, and the next prompt opens it again. Also in battle levels,
// whose figure screen opens no pause menu.
void AutoOpenAtPrompt(GuestCalls& g, uint32_t root, const std::string& macro) {
  const auto now = std::chrono::steady_clock::now();
  const uint32_t update = Member(g_update_controls, "update macros");
  if (g_auto == AutoOpen::kQueued) {
    const bool ran = macro == "Pause Menu - Toy Collection Screen";
    if (!ran && now - g_auto_t0 < std::chrono::seconds(3)) return;
    if (const int index = IndexOf(update, g_auto_macro); index >= 0) g.RemoveAt(update, uint32_t(index));
    if (ran) {
      g_library = true;
      g_create = false;
      g_load_t0 = g_auto_t0;
      g_pause_off = FindNamed(kVtScriptValue, "pause disabled");
      if (g_pause_off && !U32(g_pause_off + 0x20)) W32(g_pause_off + 0x20, 1);
      else g_pause_off = 0;
      REXLOG_INFO("portal picker: the prompt opened the Collection (pause disabled {:08X})", g_pause_off);
    } else {
      REXLOG_WARN("portal picker: the prompt's Collection load did not run");
    }
    g_auto = AutoOpen::kDone;
    return;
  }
  if (!REXCVAR_GET(portal_open_figures)) {
    g_auto = AutoOpen::kIdle;
    return;
  }
  // The picker's one heap scan can run before a battle level sets "portal control data"; without it every prompt
  // looks like an empty portal. Looked for again while a prompt shows, at most every 2 s.
  if (!PortalData() && PromptPage(root)) {
    static auto next = std::chrono::steady_clock::time_point();
    if (now >= next) {
      next = now + std::chrono::seconds(2);
      uint32_t found = 0;
      ScanHeap([&](uint32_t a, uint32_t vt) {
        return vt == kVtScriptReference && Name(a) == "portal control data" && Target(a) && (found = a);
      });
      g_art.portal = found;
      REXLOG_INFO("portal picker: portal control data {:08X}", found);
    }
  }
  // A battle level's P2 prompt follows P1's pick without the prompt ending in between.
  const std::string state = PortalState();
  if (!Waiting() || (g_auto == AutoOpen::kDone && !g_library && state != g_auto_state)) {
    g_auto = AutoOpen::kIdle;
    g_auto_state.clear();
    g_auto_t0 = {};
    return;
  }
  const bool real = Hybrid() && skylanders::RealPortalConnected();
  if (g_auto != AutoOpen::kIdle || real || g_library || g_rename_player >= 0) return;
  const bool settled = PromptPage(root) && !SetCount(Member(root, "current page animations")) &&
                       SetCount(Member(root, "current menus")) <= 1 && WantsFigure(state);
  if (!settled) {
    g_auto_t0 = {};
    return;
  }
  if (g_auto_t0 == std::chrono::steady_clock::time_point()) g_auto_t0 = now;
  if (now - g_auto_t0 < std::chrono::milliseconds(700)) return;
  if (!Still(g_update_controls, kVtScriptStructure, "System Update Controls")) {
    g_update_controls = FindNamed(kVtScriptStructure, "System Update Controls");
  }
  if (!Still(g_auto_macro, kVtMacroSpec, "Pause Menu - Toy Collection Screen")) {
    g_auto_macro = FindNamed(kVtMacroSpec, "Pause Menu - Toy Collection Screen");
  }
  if (!Still(g_close_menu, kVtMacroSpec, "Menu - Close Menu")) g_close_menu = FindNamed(kVtMacroSpec, "Menu - Close Menu");
  const uint32_t set = Member(g_update_controls, "update macros");
  if (!set || !g_auto_macro || !g_close_menu) {
    REXLOG_WARN("portal picker: prompt: update {:08X} load {:08X} close {:08X} not found", set, g_auto_macro, g_close_menu);
    g_auto = AutoOpen::kDone;
    return;
  }
  // The carousels list these; without a pause menu opened yet BuildPages has not read them.
  g_files = ScanFiles();
  g.Append(set, g_auto_macro);
  g_auto = AutoOpen::kQueued;
  g_auto_state = state;
  g_auto_t0 = now;
  REXLOG_INFO("portal picker: the prompt opens the Collection ({} figure files, '{}')", g_files.size(), state);
}

// Puts a figure file in `slot` (-1: the slot a pick fills).
void Place(const std::filesystem::path& file, int slot) {
  if (slot < 0) slot = TargetSlot();
  if (slot < 0) {
    REXLOG_WARN("portal picker: no free slot for {}", file.string());
    return;
  }
  // Placing a file that is already on the portal fails, so check before the slot is emptied.
  const int at = skylanders::GetSoftwarePortal()->SlotWithSource(file);
  if (at >= 0 && at != slot) {
    REXLOG_WARN("portal picker: {} is already on the portal in slot {}", file.string(), at);
    return;
  }
  // Taking the same figure off and on in one tick sends its player back to the portal prompt.
  if (at == slot) {
    REXLOG_INFO("portal picker: {} is already in slot {}", file.string(), slot);
    StartCloseAll(0);
    return;
  }
  skylanders::RemoveFigureFromSlot(slot);
  std::string error;
  if (skylanders::PlaceFigureFromFile(slot, file, &error)) {
    REXLOG_INFO("portal picker: placed {} in slot {}", file.string(), slot);
    g_placed = file;
    Changed();
    StartCloseAll(0);
  } else {
    REXLOG_WARN("portal picker: could not place {}: {}", file.string(), error);
  }
}

void Accept(const Choice& c) {
  if (c.act == Act::kRename) {
    g_rename_player = PlayerOf(c.slot);
    g_rename_step = RenameStep::kOpenInfo;
    g_rename_t0 = std::chrono::steady_clock::now();
    g_unpause = true;
    return;
  }
  if (c.act == Act::kRemove) {
    if (skylanders::RemoveFigureFromSlot(c.slot)) {
      REXLOG_INFO("portal picker: removed the figure in slot {}", c.slot);
      g_placed.clear();
      Changed();
    }
    return;
  }
  if (c.act == Act::kCreate) {
    // The new figure goes straight on the portal, where a pick from the library would put it.
    if (const auto path = CreateFigureFile(c.id)) Place(*path, -1);
    return;
  }
  if (c.act == Act::kDelete) {
    // Lifted off first, so the game cannot save into the file after it moved.
    skylanders::RemoveFigureFromSlot(c.slot);
    g_placed.clear();
    Changed();
    if (MoveFigureFile(c.path, TrashDir() / RelativeTo(c.path, FiguresDir()))) g_files_changed = true;
    return;
  }
  if (c.act == Act::kUndelete) {
    if (MoveFigureFile(c.path, FiguresDir() / RelativeTo(c.path, TrashDir()))) g_files_changed = true;
    return;
  }
  if (c.act == Act::kRestore) {
    // Taken off first, so the game cannot save over the restored file; then placed again like a swap (a swap
    // in place, as the F6 overlay did, left the figure on the portal with no player). The file as it was
    // becomes the newest backup.
    const auto source = skylanders::GetSoftwarePortal()->Source(c.slot);
    if (!source) return;
    skylanders::RemoveFigureFromSlot(c.slot);
    const bool restored =
        skylanders::portal::RestoreFigureBackup(c.path, *source, skylanders::portal::FigureBackupDir(*source, FiguresDir()));
    std::string error;
    if (!skylanders::PlaceFigureFromFile(c.slot, *source, &error)) {
      REXLOG_WARN("portal picker: could not put {} back: {}", skylanders::Utf8Path(*source), error);
    }
    if (restored) REXLOG_INFO("portal picker: restored {} from backup {}", skylanders::Utf8Path(*source), skylanders::Utf8Path(c.path.stem()));
    else REXLOG_WARN("portal picker: could not restore {} from {}", skylanders::Utf8Path(*source), skylanders::Utf8Path(c.path));
    g_placed = *source;
    Changed();
    return;
  }
  if (c.act == Act::kPlace) Place(c.path, c.slot);
}

}  // namespace

void PortalPickerOnMacro(PPCContext& ctx, uint8_t* base, uint32_t root, uint32_t macro, bool accept) {
  if (accept) {
    const uint32_t item = Path(root, {"item info scratch", "item def"});
    for (const auto* list : {&g_choices, &g_coll_choices}) {
      for (const Choice& c : *list) {
        if (c.item_def == item) {
          Accept(c);
          if (g_close_all) g_close_from = Path(root, {"current menu", "menu def"});
          break;
        }
      }
    }
    if (item && (item == g_pause_item || item == g_create_item) && g_toy_screen) {
      g_library = true;
      g_create = item == g_create_item;
      g_load_t0 = std::chrono::steady_clock::now();
      REXLOG_INFO("portal picker: opening the Collection");
    }
    if (auto it = g_grid_elem.find(item); it != g_grid_elem.end() && it->second >= 0) g_open_element = it->second;
  }
  const std::string name = Name(macro);
  CloseAll(ctx, base, root, name);
  if (g_unpause) Unpause(root);
  if (g_rename_player >= 0 && !g_unpause) {
    GuestCalls g(ctx, base);
    Rename(g, root, name);
  }
  if (g_auto == AutoOpen::kQueued || name == "Menu - Control Menus") {
    if (Wanted()) {
      GuestCalls g(ctx, base);
      AutoOpenAtPrompt(g, root, name);
    }
  }
  // Once the carousel is up and still, or at the latest when the Collection shuts down.
  if (!g_hidden.empty() && (name == "Sky2Collection Main - Shutdown" ||
                            (name == "Menu - Control Menus" && !SetCount(Member(root, "current page animations"))))) {
    GuestCalls g(ctx, base);
    ReleaseHidden(g);
  }
  if (name == "Sky2Collection Main - Shutdown") {
    if (!g_lent.empty()) {
      GuestCalls g(ctx, base);
      ReturnPortraits(g);
    }
    EndCollection();
  }
  if (g_library && name == "Menu - Control Menus") {
    FixTotal(root);
    FitCardName(root);
  }
  if (g_library && name == "Menu - Show Menu Page") {
    GuestCalls g(ctx, base);
    UpdateCollection(g, Member(root, "menu page definitions"));
  }
  if (name != "Menu - Show Menu Page" && name != "Menu - Control Menus") return;
  const uint32_t defs = Member(root, "menu page definitions");
  GuestCalls g(ctx, base);
  if (Wanted()) {
    HintAtPrompt();
    AddPauseItem(g, defs, root);
    return;
  }
  RemovePages(g, defs);
  g_pause = 0;
}

}  // namespace giantsrecomp::game_ui
