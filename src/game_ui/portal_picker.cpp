// The figure library lives in the game's own menus. Our pause item "Skylanders" (a clone of "Collections")
// runs the game's Collections > Skylanders load; its element grid and portrait carousels are rewritten to
// list the figure files, and each carousel ends with "+ New Skylander", which shows the game's own carousel
// of every character of that element (an element without figures shows it at once); A there writes a new
// blank figure file. The library picks for one player at a time (LB/RB switch, the grid's header names
// it). The grid's centre card shows that player's figure and opens its actions (Rename, Remove, the other
// player), a clone of "Game Paused" (a row that scrolls); Y on a carousel figure opens its page (Rename,
// Delete to Backups/Deleted, Backups). Renames use the game's own nickname keyboard (Skylander Info >
// Manage). With no real portal, the portal prompt opens the element grid by itself (portal_open_figures).

#include "game_ui/portal_picker.h"

#include <algorithm>
#include <bit>
#include <cctype>
#include <chrono>
#include <filesystem>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <tuple>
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

// What a button does: put its file on the portal for the chosen player, take a slot's figure off, make a
// new figure file, move a file to the deleted folder, put a backup back, bring a deleted file back, open
// the game's nickname keyboard, choose the other player, show the create carousel, or nothing.
enum class Act { kPlace, kRemove, kCreate, kDelete, kRestore, kUndelete, kRename, kPlayer, kNew, kNone };

struct Choice {
  uint32_t item_def;
  Act act;
  int slot;  // the slot it acts on (kPlayer: the player it chooses); -1 for a file, which goes to the chosen player
  std::filesystem::path path;
  uint16_t id;
  uint16_t variant;
  uint32_t image = 0;  // what the button shows now
};

uint32_t g_pause = 0;            // the "Game Paused" page def our item and pages were made for
std::vector<uint32_t> g_pages;   // our page defs (the figure page first) while in "menu page definitions"
uint32_t g_item_library = 0;     // the pause item's title
std::vector<Choice> g_choices;   // every button of the centre card's action pages
std::vector<Choice> g_file_choices;  // the buttons of the figure page and its Yes/No and Backups pages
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
// After the keyboard the game shows Skylander Info; it is closed too, so Done returns to play.
enum class InfoClose { kNone, kWait, kKeyboard, kClosing } g_info_close = InfoClose::kNone;
// The element grid opened by the portal prompt itself (portal_open_figures).
enum class AutoOpen { kIdle, kQueued, kDone } g_auto = AutoOpen::kIdle;
// While the prompt's grid is open, START opens no pause menu: one stacked on it took the next Collection load, and
// the first grid stayed on screen without its art after the pick. 0 when we did not set it.
uint32_t g_pause_off = 0;
std::string g_auto_state;  // the portal state it opened in; the next state that asks for a figure opens it again
bool g_skip_prompt = false;  // after Remove the prompt stays a prompt until a figure is placed
auto g_skip_t0 = std::chrono::steady_clock::time_point();
auto g_auto_t0 = std::chrono::steady_clock::time_point();
uint32_t g_auto_macro = 0;  // the queued "Pause Menu - Toy Collection Screen"

// The player (0 or 1) the library picks for; LB/RB switch it.
int g_player = 0;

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
std::vector<FileEntry> g_deleted;  // files in Backups/Deleted, listed in their element's carousel to restore
uint32_t g_toy_screen = 0;     // "Pause Menu - Toy Collection Screen", the Collections > Skylanders action
uint32_t g_pause_item = 0;     // our item in the current "Game Paused"
uint32_t g_open_macro = 0, g_open_src = 0;  // the Collections item's open action and its "open menu" data
uint32_t g_close_menu = 0;
uint32_t g_close_now = 0;  // "Menu - Close Menu Immediately"
bool g_library = false;        // our item started the load; rewrite the Collection pages
auto g_load_t0 = std::chrono::steady_clock::time_point();
std::map<std::string, uint32_t> g_coll;  // the archive's sprites by name, only while it is loaded
std::map<uint32_t, int> g_grid_elem;     // grid item def -> element
int g_counts[8] = {};                    // figure files per element, as the grid shows them
int g_open_element = -1;
// The carousel being opened lists every character of the element to make a new figure of: the element has no
// figures, or "+ New Skylander" asked for it (pending until the grid is back and A is pressed on the element).
bool g_carousel_create = false;
int g_pending_create = -1;
auto g_pending_t0 = std::chrono::steady_clock::time_point();
bool g_pending_poked = false;  // A was pressed for it
std::vector<Choice> g_coll_choices;      // carousel items (game page defs, deleted with the Collection)
uint32_t g_elem_titles[8] = {};
uint32_t g_portal_title = 0;
uint32_t g_portal_item = 0, g_card_page = 0;  // the grid's centre card, and the grid page whose card was set up
bool g_card_shown = false;  // the card text is set on the grid shown now
uint32_t g_card_open = 0;  // the centre card's "open menu" data
bool g_files_changed = false;    // a figure file was made; rebuild the pages without waiting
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
// Returns where it went.
std::optional<std::filesystem::path> MoveFigureFile(const std::filesystem::path& from, std::filesystem::path to) {
  std::error_code ec;
  std::filesystem::create_directories(to.parent_path(), ec);
  if (std::filesystem::exists(to, ec)) to = skylanders::portal::UniqueFigurePath(to.parent_path(), skylanders::Utf8Path(to.stem()));
  std::filesystem::rename(from, to, ec);
  if (ec) {
    ec.clear();
    if (!std::filesystem::copy_file(from, to, ec) || !std::filesystem::remove(from, ec)) {
      REXLOG_WARN("portal picker: could not move {} to {}", skylanders::Utf8Path(from), skylanders::Utf8Path(to));
      return std::nullopt;
    }
  }
  REXLOG_INFO("portal picker: moved {} to {}", skylanders::Utf8Path(from), skylanders::Utf8Path(to));
  return to;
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

std::string PortalState();

// The slot of player `p`'s figure (-1: none): the one the game gave that player, else a figure no joined player
// has (player 1's when player 1 has none, else player 2's). Real toys (hybrid mode) are not ours to change.
int SlotOf(int p) {
  std::vector<int> loose;
  bool p1 = false;
  for (int slot : OccupiedSlots()) {
    if (IsReal(slot)) continue;
    const int owner = PlayerOf(slot);
    if (owner == p) return slot;
    if (owner == 0) p1 = true;
    if (owner < 0) loose.push_back(slot);
  }
  const size_t i = p == 0 || p1 ? 0 : 1;
  return p == 0 && p1 ? -1 : i < loose.size() ? loose[i] : -1;
}

// Where a figure picked for player `p` goes: that player's slot (a swap), else a free slot.
int TargetSlot(int p) {
  const int slot = SlotOf(p);
  return slot >= 0 ? slot : FreeSlot();
}

// The player the portal prompt waits for: a battle's "Idle P2 Only", or in story the joined player without a
// figure. -1 when no player waits.
int WaitingPlayer() {
  const std::string state = PortalState();
  if (state.ends_with("Idle P2 Only")) return 1;
  if (state.ends_with("Idle P1 Only")) return 0;
  if (!Waiting()) return -1;
  return JoinedUid(1) == 0 && JoinedUid(0) != 0 ? 1 : 0;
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

FileEntry ReadEntry(const std::filesystem::path& path, const std::string& display_name) {
  const auto data = skylanders::portal::LoadFigureFile(path);
  const uint16_t id = data ? skylanders::portal::ReadFigureId(*data) : uint16_t(0xFFFF);
  const uint16_t variant = data ? skylanders::portal::ReadFigureVariant(*data) : uint16_t(0);
  const auto stats = data ? skylanders::portal::ParseFigureStats(*data) : std::nullopt;
  return {path, display_name, id, variant, GameElement(id, variant), stats ? stats->nickname : ""};
}

// The figure files and the deleted ones.
void ScanFiles() {
  g_files.clear();
  g_deleted.clear();
  for (const auto& figure : skylanders::portal::ScanFigureCatalog(FiguresDir())) {
    if (!(Hybrid() && UnderReal(figure.path))) g_files.push_back(ReadEntry(figure.path, figure.display_name));
  }
  for (const auto& path : Trashed()) g_deleted.push_back(ReadEntry(path, skylanders::Utf8Path(path.stem())));
}

// Logs why the pages were not built, once per reason: AddPauseItem retries every frame.
bool NoPages(const char* why) {
  static const char* last = nullptr;
  if (why != last) REXLOG_WARN("portal picker: no pages, {}", why);
  last = why;
  return false;
}

uint32_t CollPortrait(const FileEntry& f);

// The parts of "Game Paused" our pages are cloned from, and the pages filled when they open.
Source g_src{};
uint32_t g_remove_image = 0;  // the pause menu's last item's image (Main Menu, an exit sign)
uint32_t g_file_title = 0, g_ask_title = 0, g_backups_title = 0;
uint32_t g_file_page = 0, g_ask_page = 0, g_backups_page = 0;
uint32_t g_file_scroll = 0, g_ask_scroll = 0, g_backups_scroll = 0;
uint32_t g_action_titles[2] = {}, g_action_pages[2] = {};  // the centre card's actions, per player

uint32_t NewTitleOnce(GuestCalls& g, uint32_t& title) {
  if (!title) title = NewTitle(g, TitleOf(g_src.item), u"");
  return title;
}

// The centre card's actions for player `p`'s figure: Rename (a figure in play), Remove (off the portal), and the
// other player ("Player 2: Add" when that player has no figure, else "Swap").
bool ActionPage(GuestCalls& g, int p) {
  g_action_pages[p] = 0;
  const int slot = SlotOf(p);
  if (slot < 0) return true;
  if (!NewTitleOnce(g, g_action_titles[p])) return NoPages("could not clone a title");
  SetStringText(g_action_titles[p], Utf16Keep(SlotName(slot)));
  uint32_t scroll = 0;
  const uint32_t page = NewPage(g, g_src, g_action_titles[p], &scroll);
  if (!page) return NoPages("could not clone an action page");
  // Rename shows the figure's portrait, the other player's button that player's figure.
  auto figure = [](int at, Act act, int target) {
    const auto data = at >= 0 ? skylanders::GetSoftwarePortal()->Figure(at) : std::nullopt;
    return Choice{0, act, target, {}, data ? skylanders::portal::ReadFigureId(*data) : uint16_t(0xFFFF),
                  data ? skylanders::portal::ReadFigureVariant(*data) : uint16_t(0)};
  };
  std::vector<Choice> made;
  if (PlayerOf(slot) >= 0) made.push_back(figure(slot, Act::kRename, slot));
  made.push_back({0, Act::kRemove, slot, {}, 0xFFFF, 0});
  made.push_back(figure(SlotOf(1 - p), Act::kPlayer, 1 - p));
  for (Choice& c : made) {
    const std::u16string other = p ? u"Player 1: " : u"Player 2: ";
    const std::u16string text = c.act == Act::kRename   ? u"Rename"
                                : c.act == Act::kRemove ? u"Remove"
                                                        : other + (SlotOf(1 - p) >= 0 ? u"Swap" : u"Add");
    if (!(c.item_def = AddButton(g, g_src, page, scroll, text))) return NoPages("could not clone an action button");
    // Remove returns to play at once; Rename too, once the menus are gone; a player choice goes back to the grid.
    SetOnly(g, Member(c.item_def, "button action macros"), c.act == Act::kPlayer ? g_src.close_menu : PickClose());
    if (c.act == Act::kRemove && g_remove_image) {
      g.SetRef(Member(c.item_def, "image"), g_remove_image);
      c.image = g_remove_image;
    }
    g_choices.push_back(c);
  }
  g.SetRef(Member(page, "default menu option"), made.front().item_def);
  g_action_pages[p] = page;
  g_pages.push_back(page);
  return true;
}

// The figure page (Y in a carousel), its "Delete <name>?" page and its Backups page: built empty with the
// pages, filled by FillFilePage when Y opens them.
bool FilePages(GuestCalls& g) {
  for (auto [title, page, scroll] : {std::tuple{&g_file_title, &g_file_page, &g_file_scroll},
                                     std::tuple{&g_ask_title, &g_ask_page, &g_ask_scroll},
                                     std::tuple{&g_backups_title, &g_backups_page, &g_backups_scroll}}) {
    if (!NewTitleOnce(g, *title)) return NoPages("could not clone a title");
    if (!(*page = NewPage(g, g_src, *title, scroll))) return NoPages("could not clone a figure page");
    g_pages.push_back(*page);
  }
  return true;
}

// The library pages, rebuilt when the portal or the figure files change. Returns false when "Game Paused" is not
// as expected.
bool BuildPages(GuestCalls& g, uint32_t defs, uint32_t pause, uint32_t item_src) {
  Source src{pause, item_src, SetAt(Member(pause, "back actions"), 0), 0, 0, -1, -1};
  src.scroll_index = WithMember(Member(pause, "extra def data"), "cols");
  src.scroll = src.scroll_index < 0 ? 0 : SetAt(Member(pause, "extra def data"), src.scroll_index);
  src.col = ColumnOf(src.scroll, item_src);
  src.open_index = WithMember(Member(item_src, "extra def data"), "open menu");
  if (Name(src.close_menu) != "Menu - Close Menu") return NoPages("the first back action is not Close Menu");
  if (!src.col) return NoPages("the Collections item has no column");
  if (src.open_index < 0) return NoPages("the Collections item opens no page");
  g_src = src;
  ScanFiles();
  g_close_menu = src.close_menu;
  g_choices.clear();
  g_file_choices.clear();
  g_pages.clear();
  g_sig = Signature();
  g_image = Target(Member(item_src, "image"));
  g_remove_image = 0;
  for (uint32_t i = 0; i < SetCount(Member(pause, "menu options")); ++i) {
    const uint32_t option = SetAt(Member(pause, "menu options"), i);
    if (TitleOf(option) != g_item_library) g_remove_image = Target(Member(option, "image"));
  }
  if (!FilePages(g) || !ActionPage(g, 0) || !ActionPage(g, 1)) return false;
  for (uint32_t page : g_pages) g.Append(defs, page);
  SetPortraits(g, Art());
  REXLOG_INFO("portal picker: pages built: {} files, {} deleted, actions P1 {:08X} P2 {:08X}", g_files.size(),
              g_deleted.size(), g_action_pages[0], g_action_pages[1]);
  return true;
}

void RemovePages(GuestCalls& g, uint32_t defs) {
  for (uint32_t page : g_pages) {
    const int index = IndexOf(defs, page);
    if (index >= 0) g.Call(kFnListRemove, U32(defs + 0x18), uint32_t(index));
  }
  g_pages.clear();
  g_choices.clear();
  g_file_choices.clear();
  g_file_page = g_ask_page = g_backups_page = 0;
  g_action_pages[0] = g_action_pages[1] = 0;
}

// Fills the figure page for `f` (opened by Y in a carousel): Rename, Delete (a Yes/No page), Backups (a page with
// one button per backup, when there are any).
FileEntry g_file;  // the figure the figure page is for

void FillFilePage(GuestCalls& g, const FileEntry& f) {
  g_file = f;
  g_file_choices.clear();
  for (auto [page, scroll] : {std::pair{g_file_page, g_file_scroll}, std::pair{g_ask_page, g_ask_scroll},
                              std::pair{g_backups_page, g_backups_scroll}}) {
    ClearSet(g, Member(page, "menu options"));
    ClearSet(g, Member(scroll, "cols"));
  }
  const Choice base{0, Act::kNone, -1, f.path, f.id, f.variant};
  const std::u16string name = f.nickname.empty() ? FigureName(Art(), base, f.display_name) : Utf16(f.nickname);
  SetStringText(g_file_title, Utf16Keep(name));
  SetStringText(g_ask_title, Utf16Keep(u"Delete " + name + u"?"));
  SetStringText(g_backups_title, Utf16Keep(u"Backups of " + name));
  auto add = [&](uint32_t page, uint32_t scroll, Choice c, const std::u16string& text, uint32_t action) {
    if (!(c.item_def = AddButton(g, g_src, page, scroll, text))) return uint32_t(0);
    if (action) SetOnly(g, Member(c.item_def, "button action macros"), action);
    g_file_choices.push_back(c);
    return c.item_def;
  };
  Choice rename = base, del = base, yes = base, no = base, open = base;
  rename.act = Act::kRename;
  yes.act = Act::kDelete;
  const uint32_t first = add(g_file_page, g_file_scroll, rename, u"Rename", PickClose());
  if (const uint32_t item = add(g_file_page, g_file_scroll, del, u"Delete", 0)) OpensPage(g, g_src, item, g_ask_title);
  add(g_ask_page, g_ask_scroll, yes, u"Yes", PickClose());
  g.SetRef(Member(g_ask_page, "default menu option"), add(g_ask_page, g_ask_scroll, no, u"No", g_src.close_menu));
  const auto backups = BackupsOf(f.path);
  if (!backups.empty()) {
    if (const uint32_t item = add(g_file_page, g_file_scroll, open, u"Backups", 0)) OpensPage(g, g_src, item, g_backups_title);
    for (const auto& backup : backups) {
      std::string when = skylanders::Utf8Path(backup.stem());  // "2026-12-14 15-04-05"
      if (when.size() == 19) when[13] = when[16] = ':';
      Choice c = base;
      c.act = Act::kRestore;
      c.path = backup;
      const uint32_t item = add(g_backups_page, g_backups_scroll, c, Utf16(when), PickClose());
      if (backup == backups.front()) g.SetRef(Member(g_backups_page, "default menu option"), item);
    }
  }
  g.SetRef(Member(g_file_page, "default menu option"), first);
  // Every button shows the figure's portrait, lent from the Collection, which is open while these pages are.
  const uint32_t portrait = CollPortrait(f);
  for (Choice& c : g_file_choices) {
    c.image = g_image;
    if (!portrait) continue;
    g.SetRef(Member(c.item_def, "image"), portrait);
    g_lent.push_back(c.item_def);
  }
  REXLOG_INFO("portal picker: figure page for {} ({} backups)", skylanders::Utf8Path(f.path), backups.size());
}

void EndCollection();

// The Collections page's "Skylanders" action, which streams the Collection archive and shows its element grid.
uint32_t ToyScreen(uint32_t defs) {
  const uint32_t item = ByTitle(Member(ByTitle(defs, "UI_Paused_Collection"), "menu options"), "UI_Collections_(1)_Toys");
  const uint32_t action = SetAt(Member(item, "button action macros"), 0);
  REXLOG_INFO("portal picker: Collections > Skylanders action {:08X} '{}'", action, Name(action));
  return Name(action) == "Pause Menu - Toy Collection Screen" ? action : 0;
}

// Skylander Info or its nickname keyboard is open under the pause menu. The library opened from there faulted
// (a call to guest address 0), so the pause menu then has no "Skylanders".
uint32_t g_blocked_pause = 0;  // a "Game Paused" opened over Skylander Info

bool UnderInfo(uint32_t root) {
  for (const char* list : {"current menus", "menu stack"}) {
    const uint32_t set = Member(root, list);
    for (uint32_t i = 0; i < SetCount(set); ++i) {
      uint32_t e = SetAt(set, i);
      if (U32(e) == kVtScriptReference) e = Target(e);
      const uint32_t def = U32(e) == kVtScriptStructure && Member(e, "menu def") ? Target(Member(e, "menu def")) : e;
      const std::string title = Name(TitleOf(def));
      if (title == "Title_Statsmenu" || title == "UI_Keyboard_Title") return true;
    }
  }
  return false;
}

// Adds our item and pages for a new "Game Paused" page def, or brings them up to date while "Game Paused" is shown.
void AddPauseItem(GuestCalls& g, uint32_t defs, uint32_t root) {
  if (!SetCount(Member(root, "current menus")) && !SetCount(Member(root, "menu stack"))) g_blocked_pause = 0;
  const uint32_t pause = ByTitle(defs, "Game Paused");
  const uint32_t options = Member(pause, "menu options");
  const uint32_t source = ByTitle(options, "UI_Paused_Collection");
  // Right after a pick the new character is not loaded yet; its portrait is looked for on the next pause.
  const bool portraits = !g_unpause;
  if (pause == g_pause && IndexOf(defs, Page()) >= 0 && IndexOf(options, g_pause_item) >= 0) {
    // A toy put on or lifted off the real portal changes the pages; never rebuild a page that is shown.
    // Checked twice a second: the signature lists the figures folder.
    static auto checked = std::chrono::steady_clock::time_point();
    const auto now = std::chrono::steady_clock::now();
    const bool on_pause = Path(root, {"current menu", "menu def"}) == pause &&
                          (g_files_changed || now - checked > std::chrono::milliseconds(500));
    if (on_pause) checked = now, g_files_changed = false;
    if (on_pause && source && Signature() != g_sig) {
      RemovePages(g, defs);
      if (BuildPages(g, defs, pause, source)) REXLOG_INFO("portal picker: pages rebuilt, the portal changed");
      else RemovePages(g, defs);
    } else if (portraits) {
      SetPortraits(g, Art());
    }
    return;
  }
  if (!source) return;
  // Seen only on the pause menu's first frame, so remembered for that page def until no menu is open.
  if (pause != g_blocked_pause && UnderInfo(root)) {
    g_blocked_pause = pause;
    REXLOG_INFO("portal picker: Skylander Info is open under Game Paused {:08X}; no Skylanders item", pause);
  }
  if (pause == g_blocked_pause) return;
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
  if (!g_item_library) g_item_library = NewTitle(g, TitleOf(source), u"Skylanders");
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
  const uint32_t item = open_index >= 0 ? g.Clone(source) : 0;
  const uint32_t open = item ? g.Clone(SetAt(extra, open_index)) : 0;
  const uint32_t col = open ? g.Clone(col_src) : 0;
  if (!col || !g_item_library) return;
  g.SetRef(Member(item, "title"), g_item_library);
  g.SetRef(Member(open, "open menu"), g_file_title);
  SetEntry(Member(item, "extra def data"), open_index, open);
  SetOnly(g, Member(col, "items"), item);
  g_open_macro = SetAt(Member(source, "button action macros"), 0);
  g_open_src = SetAt(extra, open_index);
  // A global macro; the Collections page is not defined on every pause open.
  if (const uint32_t toy = ToyScreen(defs)) g_toy_screen = toy;
  if (g_toy_screen) SetOnly(g, Member(item, "button action macros"), g_toy_screen);
  g_pause_item = item;
  // At the prompt the item is what the player came for: first, focused and in view (focus does not scroll).
  const bool prompt = Waiting();
  const int at = prompt ? 0 : int(SetCount(options));
  InsertAt(g, Member(scroll, "cols"), col, at);
  InsertAt(g, options, item, at);
  if (prompt) g.SetRef(Member(pause, "default menu option"), item);
  REXLOG_INFO("portal picker: added 'Skylanders' to Game Paused{}", prompt ? ", first" : "");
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
    hint = plain + u" Press START, then pick Skylanders.";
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
    for (const auto* list : {&g_choices, &g_file_choices}) {
      const auto it = std::find_if(list->begin(), list->end(), [&](const Choice& c) { return c.item_def == item; });
      if (it != list->end()) g.SetRef(Member(item, "image"), it->image);
    }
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

// Guest calls and memory for a sprite's text (perf_readout.cpp has the sprite layout).
constexpr uint32_t kFnSetString = 0x821EF570;  // (sprite, &string)
constexpr uint32_t kSpriteDirty = 0x20000000;  // sprite +0xA8: rebuild the text

uint32_t Scratch() {
  static uint32_t scratch = 0;
  if (!scratch) scratch = rex::system::kernel_state()->memory()->SystemHeapAlloc(16);
  return scratch;
}

// Shows `text` on a text sprite, without the number its own text may draw in place of '@'. The string is a new
// clone each time: the sprite may release it when it is destroyed.
void SetSpriteText(GuestCalls& g, uint32_t sprite, uint32_t like, const std::u16string& text) {
  if (!Readable(sprite) || U32(sprite) != kVtSpriteInfo || !like) return;
  const uint32_t string = g.Clone(like);
  if (!string) return;
  SetStringText(string, Utf16Keep(text));
  W32(string + 0x1C, 0);  // flags OR'd into the sprite; no '@' number
  W32(Scratch(), string);
  g.Call(kFnSetString, sprite, Scratch());
  W32(sprite + 0xA8, U32(sprite + 0xA8) | kSpriteDirty);
}

std::u16string PlayerName(int p) { return p ? u"Player 2" : u"Player 1"; }

// The centre card's text: the chosen player's figure, or that the player has none.
std::u16string CardText() {
  const int slot = SlotOf(g_player);
  return slot >= 0 ? SlotName(slot) : u"No Skylander";
}

// The grid's centre card shows the chosen player's figure: its portrait at the portrait's own size (the card
// image stretched it to the card), its name in place of the card's number, and "Player N" under it. A opens
// that player's actions; nothing when the player has no figure, or no pause menu was opened yet (no pages).
void CentreCard(GuestCalls& g, uint32_t item) {
  const int slot = SlotOf(g_player);
  if (!g_portal_title) g_portal_title = NewTitle(g, TitleOf(item), u"");
  if (g_portal_title) {
    SetStringText(g_portal_title, Utf16Keep(PlayerName(g_player)));
    g.SetRef(Member(item, "title"), g_portal_title);
  }
  SetMinionCount(item, 1);  // the name sprite shows only with a count; its number is replaced by the name
  const uint32_t desc = EntryWithMember(Member(item, "extra def data"), "image sprite");
  const auto data = slot >= 0 ? skylanders::GetSoftwarePortal()->Figure(slot) : std::nullopt;
  const uint32_t portrait = data ? CollPortrait({{}, {}, skylanders::portal::ReadFigureId(*data),
                                                skylanders::portal::ReadFigureVariant(*data), -1}) : 0;
  if (desc && portrait) {
    g.SetRef(Member(desc, "image sprite"), portrait);
    if (const uint32_t v = Member(desc, "use true image size")) W32(v + 0x20, 1);
  }
  const uint32_t page = g_action_pages[g_player];
  if (!g_card_open && g_open_src && g_open_macro && page) {
    g_card_open = g.Clone(g_open_src);
    if (g_card_open) g.Append(Member(item, "extra def data"), g_card_open);
  }
  if (g_card_open && page && slot >= 0) {
    g.SetRef(Member(g_card_open, "open menu"), g_action_titles[g_player]);
    SetOnly(g, Member(item, "button action macros"), g_open_macro);
  } else {
    ClearSet(g, Member(item, "button action macros"));
  }
}

// The element grid: cards of elements with figure files light up and show the count; A on one without figures
// shows its create carousel. The centre card shows the chosen player's figure.
void RewriteGrid(GuestCalls& g, uint32_t grid) {
  const uint32_t options = Member(grid, "menu options");
  for (uint32_t i = 0; i < SetCount(options); ++i) {
    if (g_grid_elem.contains(SetAt(options, i))) return;  // done
  }
  REXLOG_INFO("portal picker: Collection loaded in {} ms", std::chrono::duration_cast<std::chrono::milliseconds>(
                                                                std::chrono::steady_clock::now() - g_load_t0).count());
  ScanCollection();
  std::fill(std::begin(g_counts), std::end(g_counts), 0);
  for (const FileEntry& f : g_files) {
    if (f.element >= 0) ++g_counts[f.element];
  }
  for (uint32_t i = 0; i < SetCount(options); ++i) {
    const uint32_t item = SetAt(options, i);
    const std::string key = Name(TitleOf(item));
    if (key.starts_with("UI_ElementName_(") && key.size() > 17) {
      const int n = key[16] - '0';
      if (n < 0 || n > 7) continue;
      g_grid_elem[item] = n;
      // The image button draws its desc's "image sprite"; the element name shows only with a "minion count".
      const uint32_t card = CollSprite(fmt::format("Sky2 CC Item Back {} {:02}", g_counts[n] ? "On" : "Off", n));
      const uint32_t desc = EntryWithMember(Member(item, "extra def data"), "image sprite");
      if (card && desc) g.SetRef(Member(desc, "image sprite"), card);
      SetMinionCount(item, g_counts[n]);
      if (!g_counts[n]) continue;  // the game's element name
      if (!g_elem_titles[n]) g_elem_titles[n] = g.Clone(TitleOf(item));
      if (!g_elem_titles[n]) continue;
      SetStringText(g_elem_titles[n], Utf16Keep(Text(TitleOf(item)) + u" (" + Utf16(std::to_string(g_counts[n])) + u")"));
      g.SetRef(Member(item, "title"), g_elem_titles[n]);
    } else if (key == "Sky2CollectionMenu_ItemTotal") {
      g_grid_elem[item] = -1;
      g_portal_item = item;
      g_card_open = 0;  // the def is new; so is its open data
      CentreCard(g, item);
    }
  }
  // Focus: the first element with figures, else the first element.
  uint32_t focus = 0;
  for (uint32_t i = 0; i < SetCount(options); ++i) {
    const auto it = g_grid_elem.find(SetAt(options, i));
    if (it == g_grid_elem.end() || it->second < 0) continue;
    if (!focus) focus = it->first;
    if (g_counts[it->second]) {
      focus = it->first;
      break;
    }
  }
  if (focus) g.SetRef(Member(grid, "default menu option"), focus);
  LendPortraits(g);
  REXLOG_INFO("portal picker: element grid {:08X} rewritten, {} files, for player {}", grid, g_files.size(), g_player + 1);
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

uint32_t g_new_item = 0;  // the carousel's "+ New Skylander"
// Carousel items whose name plate shows other text than the character's name; name: the toy name string it shows.
struct PlateText {
  uint32_t item, name;
  std::u16string text;
};
std::vector<PlateText> g_plate_texts;
std::vector<uint32_t> g_plates;  // sprites that showed that name

// The carousel's name plate shows the focused item's character name; on "+ New Skylander" it says so instead.
void NewPlate(GuestCalls& g, uint32_t root) {
  static uint32_t applied = 0;  // the focused item whose plate was set
  const uint32_t focus = Path(root, {"input scratch", "selection cur", "item def"});
  const auto plate = std::find_if(g_plate_texts.begin(), g_plate_texts.end(), [&](const auto& p) { return p.item == focus; });
  if (!focus || plate == g_plate_texts.end() || !plate->name) {
    applied = 0;
    return;
  }
  if (SetCount(Member(root, "current page animations"))) return;
  const uint32_t name = plate->name;
  auto showing = [name](uint32_t a) { return Readable(a) && U32(a) == kVtSpriteInfo && U32(a + 0xD4) == name; };
  const bool any = std::any_of(g_plates.begin(), g_plates.end(), showing);
  if (!any && applied == focus) return;
  applied = focus;
  if (!any) {
    g_plates.clear();
    ScanHeap([name](uint32_t a, uint32_t vt) {
      if (vt == kVtSpriteInfo && U32(a + 0xD4) == name) g_plates.push_back(a);
      return false;
    });
  }
  for (uint32_t sprite : g_plates) {
    if (showing(sprite)) SetSpriteText(g, sprite, name, plate->text);
  }
}

// The carousel of one element: one portrait per figure file of that element, cloned from the game's item of
// the same character (its name plate and ring), then its deleted files ("Deleted" above the name) and
// "+ New Skylander". A places a figure, restores and places a deleted one, or shows the create carousel.
void RewriteCarousel(GuestCalls& g, uint32_t page) {
  const uint32_t options = Member(page, "menu options");
  const uint32_t first = SetAt(options, 0);
  if (!first || g_open_element < 0) return;
  for (const Choice& c : g_coll_choices) {
    if (c.item_def == first) return;  // done
  }
  if (g_carousel_create) return CreateCarousel(g, page);
  const uint32_t scroll = EntryWithMember(Member(page, "extra def data"), "cols");
  const uint32_t col_src = ColumnOf(scroll, first);
  if (!col_src || !PickClose()) {
    REXLOG_WARN("portal picker: carousel {:08X} not as expected (scroll {:08X})", page, scroll);
    return;
  }
  std::map<std::string, uint32_t> by_image;
  for (uint32_t i = 0; i < SetCount(options); ++i) by_image.emplace(Name(Target(Member(SetAt(options, i), "image"))), SetAt(options, i));
  std::vector<uint32_t> items;
  // The line above the name: a nickname in quotes, as Skylander Info shows it, "Deleted", or the variant's type.
  std::set<uint32_t> used;  // the game's items the figures were cloned from
  auto add = [&](const FileEntry& f, Act act, const std::u16string& line, uint32_t source) {
    const Choice c{0, act, -1, f.path, f.id, f.variant};
    const auto it = by_image.find(fmt::format("Collection_MinionIcon_{:03}", BaseId(c)));
    if (!source) used.insert(source = it == by_image.end() ? first : it->second);
    const uint32_t item = g.Clone(source);
    if (!item) return uint32_t(0);
    if (uint32_t portrait = act == Act::kNew ? 0 : CollPortrait(f)) g.SetRef(Member(item, "image"), portrait);
    const uint32_t slot = EntryWithMember(Member(item, "extra def data"), "toy is collected");
    // A "+ New Skylander" shows the portrait as a character not collected yet, a silhouette.
    // A clone shares its source's "toy is collected", so only a source no figure uses becomes a silhouette.
    const bool silhouette = act == Act::kNew && !used.contains(source);
    if (const uint32_t owned = Member(slot, "toy is collected")) W32(owned + 0x20, silhouette ? 0 : 1);
    const uint32_t subtype_ref = Member(slot, "subtype string");
    const uint32_t text = line.empty() || !subtype_ref ? 0 : NewTitle(g, TitleOf(item), Utf16Keep(line));
    if (text) {
      g.SetRef(subtype_ref, text);
      g.Release(text);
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
    g_coll_choices.push_back({item, act, -1, f.path, f.id, f.variant});
    items.push_back(item);
    return item;
  };
  for (const FileEntry& f : g_files) {
    if (f.element == g_open_element) add(f, Act::kPlace, f.nickname.empty() ? u"" : Utf16("\"" + f.nickname + "\""), 0);
  }
  auto toy_name = [](uint16_t base) {
    const auto it = g_art.strings.find(fmt::format("{:03}_Toy_Name", base));
    return it == g_art.strings.end() ? 0u : it->second;
  };
  g_plate_texts.clear();
  for (const FileEntry& f : g_deleted) {
    if (f.element != g_open_element) continue;
    if (const uint32_t item = add(f, Act::kUndelete, u"Deleted", 0)) {
      g_plate_texts.push_back({item, toy_name(BaseId({0, Act::kUndelete, -1, f.path, f.id, f.variant})),
                               std::u16string(u"Restore ") + Utf16(f.display_name)});
    }
  }
  // "+ New Skylander": a copy of a character no figure here uses, as not collected (a silhouette); its name plate
  // gets the text once it shows (NewPlate).
  uint32_t new_src = first;
  for (uint32_t i = SetCount(options); i-- > 0;) {
    if (!used.contains(SetAt(options, i))) {
      new_src = SetAt(options, i);
      break;
    }
  }
  g_new_item = add({}, Act::kNew, u" ", new_src);
  const std::string image = Name(Target(Member(new_src, "image")));
  const auto name = g_art.strings.find(image.substr(std::min(image.size(), sizeof("Collection_MinionIcon_") - 1)) + "_Toy_Name");
  g_plate_texts.push_back({g_new_item, name == g_art.strings.end() ? 0 : name->second, u"+ New Skylander"});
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
  REXLOG_INFO("portal picker: carousel {:08X} element {} rewritten with {} items", page, g_open_element, items.size());
}

void UpdateCollection(GuestCalls& g, uint32_t defs) {
  for (uint32_t i = 0; i < SetCount(defs); ++i) {
    const uint32_t def = SetAt(defs, i);
    const std::string title = Name(TitleOf(def));
    if (title == "Sky2CollectionMenu_Title") RewriteGrid(g, def);
    if (title == "Sky2CollectionMenu_TitleAll") RewriteCarousel(g, def);
  }
}

uint32_t g_header_page = 0;  // the page whose header names the player
int g_header_player = -1, g_card_player = -1;

// The info (shown item) of `def` on the current menu page.
uint32_t ShownItem(uint32_t root, uint32_t def) {
  const uint32_t items = Member(Target(Member(root, "current menu")), "items");
  for (uint32_t i = 0; i < SetCount(items); ++i) {
    if (Target(Member(SetAt(items, i), "item def")) == def) return SetAt(items, i);
  }
  return 0;
}

// The centre card on screen: its big number shows the figure's name (smaller for a long one), the name sprite
// under it "Player N". The number sprite is the name sprite's parent (+0x6C).
void CardSprites(GuestCalls& g, uint32_t root) {
  const uint32_t top = Path(root, {"current menu", "menu def"});
  const bool grid = Name(TitleOf(top)) == "Sky2CollectionMenu_Title";
  // The game resets the card's number when the grid shows again after a carousel.
  if (!grid) g_card_shown = false;
  if (!g_portal_item || (g_card_shown && top == g_card_page && g_card_player == g_player) || !grid ||
      SetCount(Member(root, "current page animations"))) {
    return;
  }
  const uint32_t info = ShownItem(root, g_portal_item);
  const uint32_t extra = Member(info, "extra data");
  uint32_t name = 0;
  for (uint32_t i = 0; i < SetCount(extra) && !name; ++i) name = Target(Member(SetAt(extra, i), "element name ref"));
  const uint32_t number = Readable(name) ? U32(name + 0x6C) : 0;
  if (!Readable(number) || U32(number) != kVtSpriteInfo) return;
  const bool switched = g_card_shown && top == g_card_page;
  g_card_shown = true;
  g_card_page = top;
  g_card_player = g_player;
  const std::u16string text = CardText();
  SetSpriteText(g, number, g_portal_title, text);
  const float scale = std::min(70.0f, 560.0f / float(std::max<size_t>(text.size(), 1)));
  W32(number + 0xBC, std::bit_cast<uint32_t>(scale));
  W32(number + 0xC0, std::bit_cast<uint32_t>(scale));
  SetSpriteText(g, name, g_portal_title, PlayerName(g_player));
  // White over the portrait; the name goes to the card's lower part, under the portrait's face.
  if (U32(number + 0xC8) == 0x000000FF) {
    W32(number + 0xC8, 0xFFFFFFFF);
    W32(name + 0xC8, 0xFFFFFFFF);
    W32(number + 0xB4, std::bit_cast<uint32_t>(std::bit_cast<float>(U32(number + 0xB4)) + 22.0f));
  }
  const uint32_t image = Target(Member(info, "image sprite"));
  if (switched && Readable(image) && U32(image) == kVtSpriteInfo) {
    // The card's portrait was made for the other player: shown again once the grid is shown again.
    W32(image + 0xC8, U32(image + 0xC8) & ~0xFFu);
    W32(image + 0xA8, U32(image + 0xA8) | kSpriteDirty);
  }
  REXLOG_INFO("portal picker: centre card for player {}: '{}'", g_player + 1, skylanders::Utf8Path(std::filesystem::path(text)));
}

// The header names the player the library picks for: "Player 1 (RB: Player 2)" on the grid, "Fire - Player 1"
// on a carousel ("New Fire Skylander - Player 1" when it makes a new figure).
void Header(GuestCalls& g, uint32_t root) {
  const uint32_t top = Path(root, {"current menu", "menu def"});
  const std::string key = Name(TitleOf(top));
  if ((top == g_header_page && g_header_player == g_player) || SetCount(Member(root, "current page animations")) ||
      (key != "Sky2CollectionMenu_Title" && key != "Sky2CollectionMenu_TitleAll")) {
    return;
  }
  const uint32_t sprite = Target(Member(Sub(root, "framing control"), "title text sprite"));
  const uint32_t text_info = sprite ? U32(sprite + 0xD4) : 0;
  if (!Readable(text_info) || U32(text_info) != kVtStringInfo) return;
  std::u16string text = PlayerName(g_player) + (g_player ? u"  (LB: Player 1)" : u"  (RB: Player 2)");
  if (key == "Sky2CollectionMenu_TitleAll") {
    // The game's text is "Fire: @ TOTAL" ('@' draws a number); the element is what comes before the ':'.
    std::u16string element = Text(text_info);
    element = element.substr(0, std::min(element.find(u':'), element.size()));
    text = (g_carousel_create ? u"New " + element + u" Skylander" : element) + u" - " + PlayerName(g_player);
  }
  g_header_page = top;
  g_header_player = g_player;
  SetSpriteText(g, sprite, text_info, text);
}

// The battle levels' figure screen draws its copyright text over the menu's button bar; hidden (its colour's
// alpha) while the library is open.
std::vector<std::pair<uint32_t, uint32_t>> g_legal;  // sprite, colour

void HideLegal(bool hide) {
  if (!hide) {
    for (auto [sprite, colour] : g_legal) {
      if (Readable(sprite) && U32(sprite) == kVtSpriteInfo) W32(sprite + 0xC8, colour);
    }
    g_legal.clear();
    return;
  }
  const uint32_t legal = FindNamed(kVtStringInfo, "license_legal_text_string");
  if (!legal) return;
  ScanHeap([&](uint32_t a, uint32_t vt) {
    if (vt == kVtSpriteInfo && U32(a + 0xD4) == legal) g_legal.push_back({a, U32(a + 0xC8)});
    return false;
  });
  for (auto [sprite, colour] : g_legal) W32(sprite + 0xC8, colour & ~0xFFu);
  REXLOG_INFO("portal picker: copyright text hidden ({} sprites)", g_legal.size());
}

void Pads(GuestCalls& g, uint32_t root, bool on);

void EndCollection() {
  if (g_library) REXLOG_INFO("portal picker: Collection closed");
  g_portal_item = g_card_page = g_header_page = g_card_open = 0;
  g_card_shown = false;
  g_card_player = g_header_player = -1;
  if (g_pause_off && Still(g_pause_off, kVtScriptValue, "pause disabled")) W32(g_pause_off + 0x20, 0);
  g_pause_off = 0;
  g_library = false;
  g_carousel_create = false;
  g_pending_create = -1;
  g_new_item = 0;
  g_plate_texts.clear();
  g_plates.clear();
  HideLegal(false);
  g_lent.clear();
  g_coll.clear();
  g_grid_elem.clear();
  g_coll_choices.clear();
  g_open_element = -1;
}

// The library opened: for the player the prompt waits for, else for the player whose pad opened it.
void StartCollection(uint32_t root, bool prompt) {
  g_library = true;
  const int waiting = prompt ? WaitingPlayer() : -1;
  const uint32_t pad = Path(root, {"input scratch", "controller"});
  g_player = waiting >= 0 ? waiting : Name(pad) == "physical controller 2" ? 1 : 0;
  const uint32_t versus = g_art.versus && Still(g_art.versus, g_art.versus_vt, "Versus_Mode") ? U32(g_art.versus + 0x20) : 0;
  if (versus) HideLegal(true);
  REXLOG_INFO("portal picker: library opens for player {} (waiting {}, pad '{}')", g_player + 1, waiting, Name(pad));
}

// The menu controller ("physical controller N"): buttons held now at +0x14C, last frame at +0x148.
constexpr uint32_t kPadNow = 0x14C, kPadLast = 0x148, kPadB = 0x20080, kPadStart = 0x1000;

// A page the close walks back through: ours (the library and its pages) and the Collection's grid and carousels.
bool Closable(uint32_t def) {
  const std::string title = Name(TitleOf(def));
  return def && (std::find(g_pages.begin(), g_pages.end(), def) != g_pages.end() ||
                 title == "Sky2CollectionMenu_Title" || title == "Sky2CollectionMenu_TitleAll" ||
                 (g_info_close == InfoClose::kClosing && title == "Title_Statsmenu"));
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
    if (g_info_close == InfoClose::kClosing) g_info_close = InfoClose::kNone;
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
  if (ran) {
    g_info_close = InfoClose::kWait;
    g_rename_t0 = std::chrono::steady_clock::now();
  }
}

// Once the keyboard is gone (Done or B), Skylander Info closes as well.
void CloseInfo(uint32_t root) {
  if (g_info_close == InfoClose::kNone || g_info_close == InfoClose::kClosing || g_close_all) return;
  const std::string top = Name(Path(root, {"current menu", "menu def", "title"}));
  if (top == "UI_Keyboard_Title") {
    g_info_close = InfoClose::kKeyboard;
    return;
  }
  // The keyboard's "Changes will be lost" question and a pause menu over it go back to the keyboard.
  if (g_info_close == InfoClose::kKeyboard && (top == "UI_Keyboard_Backout" || top == "Game Paused")) return;
  if (g_info_close == InfoClose::kWait) {
    // The keyboard comes up a few frames after its macro ran.
    if (std::chrono::steady_clock::now() - g_rename_t0 > std::chrono::seconds(5)) g_info_close = InfoClose::kNone;
    return;
  }
  // Between two pages no page is current for a few frames.
  if (top.empty() || SetCount(Member(root, "current page animations"))) return;
  if (top == "Title_Statsmenu") {
    g_info_close = InfoClose::kClosing;
    StartCloseAll(0);
    REXLOG_INFO("portal picker: rename done, closing Skylander Info");
  } else {
    g_info_close = InfoClose::kNone;
    REXLOG_INFO("portal picker: after the keyboard '{}' shows; Skylander Info stays", top);
  }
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
  return state.ends_with("Idle P1 Only") || state.ends_with("Idle P2 Only");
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
    // Wall time: on a loaded machine the game's ticks come slower.
    if (!ran && now - g_auto_t0 < std::chrono::seconds(10)) return;
    if (const int index = IndexOf(update, g_auto_macro); index >= 0) g.RemoveAt(update, uint32_t(index));
    if (ran) {
      StartCollection(root, true);
      g_load_t0 = g_auto_t0;
      g_pause_off = FindNamed(kVtScriptValue, "pause disabled");
      if (g_pause_off && !U32(g_pause_off + 0x20)) W32(g_pause_off + 0x20, 1);
      else g_pause_off = 0;
      REXLOG_INFO("portal picker: the prompt opened the Collection (pause disabled {:08X})", g_pause_off);
    } else {
      REXLOG_WARN("portal picker: the prompt's Collection load did not run; trying again");
      g_auto = AutoOpen::kIdle;
      g_auto_t0 = {};
      return;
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
  // The prompt comes up a moment after the figure is lifted off.
  if (!Waiting() && now - g_skip_t0 > std::chrono::seconds(3)) g_skip_prompt = false;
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
  if (g_skip_prompt) return;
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
  ScanFiles();
  g.Append(set, g_auto_macro);
  g_auto = AutoOpen::kQueued;
  g_auto_state = state;
  g_auto_t0 = now;
  REXLOG_INFO("portal picker: the prompt opens the Collection ({} figure files, '{}')", g_files.size(), state);
}

// Puts a figure file in `slot` (-1: the slot a pick fills).
void Place(const std::filesystem::path& file, int slot) {
  if (slot < 0) slot = TargetSlot(g_player);
  if (slot < 0) {
    REXLOG_WARN("portal picker: no free slot for {}", file.string());
    return;
  }
  // Placing a file that is already on the portal fails, so check before the slot is emptied.
  const int at = skylanders::GetSoftwarePortal()->SlotWithSource(file);
  if (at >= 0 && at != slot) {
    REXLOG_INFO("portal picker: {} moves from slot {} to slot {}", file.string(), at, slot);
    skylanders::RemoveFigureFromSlot(at);
  }
  // Taking the same figure off and on in one tick sends its player back to the portal prompt.
  if (at == slot) {
    REXLOG_INFO("portal picker: {} is already in slot {}", file.string(), slot);
    g_unpause = true;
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

// Renames player `p`'s figure in the game's nickname keyboard, once the menus are gone.
void StartRename(int p) {
  g_rename_player = p;
  g_rename_step = RenameStep::kOpenInfo;
  g_rename_t0 = std::chrono::steady_clock::now();
  g_unpause = true;
  StartCloseAll(0);
}

void Accept(const Choice& c) {
  auto* portal = skylanders::GetSoftwarePortal();
  if (c.act == Act::kRename) {
    if (c.slot >= 0) return StartRename(PlayerOf(c.slot));
    // A figure file from the figure page: its player's if it is in play, else it goes to the chosen player first.
    const int at = portal->SlotWithSource(c.path);
    if (at >= 0 && PlayerOf(at) >= 0) return StartRename(PlayerOf(at));
    Place(c.path, -1);
    g_rename_player = g_player;
    g_rename_step = RenameStep::kOpenInfo;
    g_rename_t0 = std::chrono::steady_clock::now();
    return;
  }
  if (c.act == Act::kRemove) {
    if (skylanders::RemoveFigureFromSlot(c.slot)) {
      REXLOG_INFO("portal picker: removed the figure in slot {}", c.slot);
      g_placed.clear();
      g_skip_prompt = true;
      g_skip_t0 = std::chrono::steady_clock::now();
      Changed();
    }
    StartCloseAll(0);
    return;
  }
  if (c.act == Act::kPlayer) {
    g_player = c.slot;
    REXLOG_INFO("portal picker: the library picks for player {}", g_player + 1);
    return;
  }
  if (c.act == Act::kNew) {
    g_pending_create = g_open_element;
    g_pending_t0 = std::chrono::steady_clock::now();
    g_pending_poked = false;
    return;
  }
  if (c.act == Act::kCreate) {
    // The new figure goes straight on the portal, for the chosen player.
    const auto path = CreateFigureFile(c.id);
    ScanFiles();
    if (path) Place(*path, -1);
    return;
  }
  if (c.act == Act::kDelete) {
    // Lifted off first, so the game cannot save into the file after it moved.
    if (const int at = portal->SlotWithSource(c.path); at >= 0) {
      skylanders::RemoveFigureFromSlot(at);
      g_placed.clear();
      Changed();
    }
    if (MoveFigureFile(c.path, TrashDir() / RelativeTo(c.path, FiguresDir()))) g_files_changed = true;
    ScanFiles();
    g_unpause = true;
    StartCloseAll(0);
    return;
  }
  if (c.act == Act::kUndelete) {
    const auto path = MoveFigureFile(c.path, FiguresDir() / RelativeTo(c.path, TrashDir()));
    g_files_changed = true;
    ScanFiles();
    if (path) Place(*path, -1);
    return;
  }
  if (c.act == Act::kRestore) {
    // A figure on the portal is taken off first, so the game cannot save over the restored file, then placed
    // again like a swap (a swap in place left the figure on the portal with no player). The file as it was
    // becomes the newest backup.
    const std::filesystem::path file = g_file.path;
    const int at = portal->SlotWithSource(file);
    if (at >= 0) skylanders::RemoveFigureFromSlot(at);
    const bool restored =
        skylanders::portal::RestoreFigureBackup(c.path, file, skylanders::portal::FigureBackupDir(file, FiguresDir()));
    std::string error;
    if (at >= 0 && !skylanders::PlaceFigureFromFile(at, file, &error)) {
      REXLOG_WARN("portal picker: could not put {} back: {}", skylanders::Utf8Path(file), error);
    }
    if (restored) REXLOG_INFO("portal picker: restored {} from backup {}", skylanders::Utf8Path(file), skylanders::Utf8Path(c.path.stem()));
    else REXLOG_WARN("portal picker: could not restore {} from {}", skylanders::Utf8Path(file), skylanders::Utf8Path(c.path));
    if (at >= 0) {
      g_placed = file;
      Changed();
    }
    ScanFiles();
    g_unpause = true;
    StartCloseAll(0);
    return;
  }
  if (c.act == Act::kPlace) Place(c.path, c.slot);
}

// ---- Input on the library pages: both pads drive them, LB/RB choose the player, Y opens a figure's page.

constexpr uint32_t kPadA = 0x10020, kPadLB = 0x100, kPadRB = 0x200, kPadY = 0x40000;
bool g_poke_accept = false;  // press A once, at the menu's accept check (Y's page, "+ New Skylander")
auto g_poke_t0 = std::chrono::steady_clock::time_point();
uint32_t g_y_item = 0;       // the carousel item whose A opens the figure page instead of placing
auto g_y_t0 = std::chrono::steady_clock::time_point();
int g_def_player = -1;       // the player the centre card's def was made for

// "physical controller 1" and "2", the menu's pad objects for pad 1 and pad 2.
uint32_t PhysicalPad(uint32_t root, int i) {
  static uint32_t pads[2] = {};
  static auto next_scan = std::chrono::steady_clock::time_point();
  const uint32_t menu_pad = Path(root, {"input scratch", "controller"});
  const std::string name = fmt::format("physical controller {}", i + 1);
  if (Still(pads[i], U32(menu_pad), name)) return pads[i];
  const auto now = std::chrono::steady_clock::now();
  if (!menu_pad || now < next_scan) return 0;
  next_scan = now + std::chrono::seconds(5);  // a heap scan costs ~60 ms
  pads[i] = FindNamed(U32(menu_pad), name.c_str());
  REXLOG_INFO("portal picker: {} {:08X}", name, pads[i]);
  return pads[i];
}

// The reference member of a "Menu Controller Input Info" that names its pad (a target of the pads' type).
uint32_t PadRef(uint32_t info, uint32_t pad_vt) {
  const uint32_t list = U32(info + 0x18);
  for (uint32_t k = 0; U32(info) == kVtScriptStructure && k < U32(list + 8) && k < 64; ++k) {
    const uint32_t m = U32(U32(list + 0x14) + 4 * k);
    if (U32(m) == kVtScriptReference && U32(Target(m)) == pad_vt) return m;
  }
  return 0;
}

// While a library page is on top, both pads drive it. The menu takes input from the pads named by its "input
// controllers" ("Menu Controller Input Info" entries; at player 2's prompt only pad 1's): a copy of one entry
// names the missing pad, and is taken out again after.
void Pads(GuestCalls& g, uint32_t root, bool on) {
  static std::vector<uint32_t> added;
  const uint32_t set = Member(root, "input controllers");
  if (!on) {
    for (uint32_t entry : added) {
      if (const int i = IndexOf(set, entry); i >= 0) g.RemoveAt(set, uint32_t(i));
    }
    added.clear();
    return;
  }
  for (int i : {0, 1}) {
    const uint32_t pad = PhysicalPad(root, i);
    if (!pad || !SetCount(set)) continue;
    uint32_t like = 0;
    bool there = false;
    for (uint32_t k = 0; k < SetCount(set) && !there; ++k) {
      const uint32_t ref = PadRef(SetAt(set, k), U32(pad));
      there = ref && Target(ref) == pad;
      if (ref && !like) like = SetAt(set, k);
    }
    if (there || !like) continue;
    const uint32_t entry = g.Clone(like);
    const uint32_t ref = entry ? PadRef(entry, U32(pad)) : 0;
    if (!ref) {
      if (entry) g.Release(entry);
      continue;
    }
    g.SetRef(ref, pad);
    g.Append(set, entry);
    g.Release(entry);
    added.push_back(entry);
    REXLOG_INFO("portal picker: pad {} drives the library ({} input controllers)", i + 1, SetCount(set));
  }
}

// Y on a carousel figure: fills the figure page for it and opens it, with the Collections item's open action and
// a pressed A; the item places its figure again once the page is up.
void FigurePage(GuestCalls& g, uint32_t root) {
  const uint32_t focus = Path(root, {"input scratch", "selection cur", "item def"});
  const auto c = std::find_if(g_coll_choices.begin(), g_coll_choices.end(),
                              [&](const Choice& c) { return c.item_def == focus && c.act == Act::kPlace; });
  const auto f = c == g_coll_choices.end() ? g_files.end()
                                           : std::find_if(g_files.begin(), g_files.end(), [&](const FileEntry& f) { return f.path == c->path; });
  if (g_y_item || f == g_files.end()) return;
  const uint32_t open = g_file_page && g_open_macro && g_open_src ? g.Clone(g_open_src) : 0;
  if (!open) {
    REXLOG_INFO("portal picker: Y: no figure page yet (no pause menu was opened in this level)");
    return;
  }
  FillFilePage(g, *f);
  g.SetRef(Member(open, "open menu"), g_file_title);
  g.Append(Member(focus, "extra def data"), open);
  g.Release(open);
  SetOnly(g, Member(focus, "button action macros"), g_open_macro);
  g_y_item = focus;
  g_y_t0 = std::chrono::steady_clock::now();
  g_poke_accept = true;
}

void MenuInput(GuestCalls& g, uint32_t root) {
  const auto now = std::chrono::steady_clock::now();
  const uint32_t top = Path(root, {"current menu", "menu def"});
  const std::string key = Name(TitleOf(top));
  const bool grid = key == "Sky2CollectionMenu_Title", carousel = key == "Sky2CollectionMenu_TitleAll";
  Pads(g, root, g_library && Closable(top));
  if (g_y_item && (!carousel || now - g_y_t0 > std::chrono::seconds(2))) {
    // Not once the Collection closed: its items are freed then (EndCollection clears the list).
    if (std::any_of(g_coll_choices.begin(), g_coll_choices.end(), [](const Choice& c) { return c.item_def == g_y_item; })) {
      SetOnly(g, Member(g_y_item, "button action macros"), PickClose());
    }
    g_y_item = 0;
  }
  if (!g_library || (!grid && !carousel)) return;
  if (g_portal_item && g_def_player != g_player) {
    CentreCard(g, g_portal_item);
    g_def_player = g_player;
  }
  uint32_t pressed = 0;
  for (int i : {0, 1}) {
    if (const uint32_t pad = PhysicalPad(root, i)) pressed |= U32(pad + kPadNow) & ~U32(pad + kPadLast);
  }
  if (pressed & (kPadLB | kPadRB)) {
    const int want = pressed & kPadRB ? 1 : 0;
    if (want != g_player) REXLOG_INFO("portal picker: {} chooses player {}", pressed & kPadRB ? "RB" : "LB", want + 1);
    g_player = want;
  }
  const bool settled = !SetCount(Member(root, "current page animations"));
  if ((pressed & kPadY) && carousel && !g_carousel_create && settled) FigurePage(g, root);
  if (g_pending_create >= 0 && grid && settled && !g_pending_poked) {
    const auto it = g_grid_elem.find(Path(root, {"input scratch", "selection cur", "item def"}));
    if (it != g_grid_elem.end() && it->second == g_pending_create) {
      g_poke_accept = true;
      g_pending_poked = true;
    } else if (now - g_pending_t0 > std::chrono::seconds(3)) {
      REXLOG_WARN("portal picker: + New Skylander: the grid's focus is not on element {}", g_pending_create);
      g_pending_create = -1;
    }
  }
}

// Presses A on the menu's pad at its accept check; CloseAll puts the pad back at the next macro.
void PokeAccept(uint32_t root, const std::string& macro) {
  if (g_poke_accept && g_poke_t0 == std::chrono::steady_clock::time_point()) g_poke_t0 = std::chrono::steady_clock::now();
  if (g_poke_accept && std::chrono::steady_clock::now() - g_poke_t0 > std::chrono::seconds(1)) {
    REXLOG_WARN("portal picker: the A press found no accept check");
    g_poke_accept = false;
  }
  if (!g_poke_accept) g_poke_t0 = {};
  if (!g_poke_accept || g_poked || macro != "Input Method - Activate Button - Accept Button") return;
  const uint32_t pad = Path(root, {"input scratch", "controller"});
  if (!pad) return;
  g_poke_accept = false;
  g_poked = pad;
  g_poked_cur = U32(pad + kPadNow);
  g_poked_prev = U32(pad + kPadLast);
  W32(pad + kPadNow, g_poked_cur | kPadA);
  W32(pad + kPadLast, g_poked_prev & ~kPadA);
  REXLOG_INFO("portal picker: A pressed for the player on '{}'", Name(pad));
}

}  // namespace

void PortalPickerOnMacro(PPCContext& ctx, uint8_t* base, uint32_t root, uint32_t macro, bool accept) {
  if (accept) {
    const uint32_t item = Path(root, {"item info scratch", "item def"});
    for (const auto* list : {&g_choices, &g_file_choices, &g_coll_choices}) {
      for (const Choice& c : *list) {
        if (c.item_def == item && item != g_y_item) {
          Accept(c);
          if (g_close_all) g_close_from = Path(root, {"current menu", "menu def"});
          break;
        }
      }
    }
    if (item && item == g_pause_item && g_toy_screen && !UnderInfo(root)) {
      StartCollection(root, false);
      g_load_t0 = std::chrono::steady_clock::now();
    }
    if (auto it = g_grid_elem.find(item); it != g_grid_elem.end() && it->second >= 0) {
      g_open_element = it->second;
      const int e = it->second;
      g_carousel_create = g_pending_create == e || (g_counts[e] == 0 && std::none_of(g_deleted.begin(), g_deleted.end(),
                                                                [e](const FileEntry& f) { return f.element == e; }));
      g_pending_create = -1;
      REXLOG_INFO("portal picker: element {}: {}", g_open_element, g_carousel_create ? "create carousel" : "figures");
    }
  }
  const std::string name = Name(macro);
  CloseAll(ctx, base, root, name);
  PokeAccept(root, name);
  if (g_unpause) Unpause(root);
  if (g_rename_player >= 0 && !g_unpause) {
    GuestCalls g(ctx, base);
    Rename(g, root, name);
  }
  CloseInfo(root);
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
    GuestCalls g(ctx, base);
    if (!g_lent.empty()) ReturnPortraits(g);
    Pads(g, root, false);
    g_y_item = 0;
    g_def_player = -1;
    EndCollection();
  }
  if (name == "Menu - Control Menus" && Wanted()) {
    GuestCalls g(ctx, base);
    MenuInput(g, root);
    if (g_library) {
      CardSprites(g, root);
      Header(g, root);
      NewPlate(g, root);
    }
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
