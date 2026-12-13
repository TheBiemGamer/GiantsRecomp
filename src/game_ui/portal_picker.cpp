// The portal prompt is the game's permanent page "PortalPrompt_AtoJoin". While it shows, the menu
// container is hidden, so a page drawn over it (stacked, like the game's pause menu and restart
// prompt) is the only way to show a menu there. An item on the prompt page opens our page with the
// game's "Menu - Open Menu" when the player presses A; our page is a clone of the game's permanent
// Yes/No page "Pause_Quit_Confirm" whose buttons are the figure files.

#include "game_ui/portal_picker.h"

#include <cstring>
#include <filesystem>
#include <map>
#include <string>
#include <vector>

#include <rex/logging.h>

#include "game_ui/script_menu.h"
#include "portal/figure_catalog.h"
#include "portal/portal_device.h"
#include "portal/software/software_portal.h"
#include "portal/utf8_path.h"
#include "portal_rex/portal_rex.h"

namespace giantsrecomp::game_ui {
namespace {

constexpr uint32_t kFnListRemove = 0x822593D0;  // (list, index)
// global.bld file offsets; the package is loaded as one image, so they differ from runtime by one delta.
constexpr uint32_t kFileCloseMenu = 0x236A384;
constexpr uint32_t kFileOpenMenu = 0x2548DEC;
// shortcut: one page of buttons, no scrolling; split into pages when players have more figures.
constexpr size_t kMaxFigures = 8;

struct Choice {
  uint32_t item_def;
  std::filesystem::path path;
};

uint32_t g_page = 0;    // our page def while it is in "menu page definitions"
uint32_t g_opener = 0;  // our item on the prompt page that opens it
uint32_t g_title = 0;   // our page's title, kept for the whole run
std::vector<Choice> g_choices;

// A member that is a structure is either held inline or through a ScriptReference.
uint32_t Deref(uint32_t m) { return U32(m) == kVtScriptReference ? Target(m) : m; }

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

void SetEntry(uint32_t set, int index, uint32_t obj) { W32(U32(U32(set + 0x18) + 0x14) + 4 * index, obj); }
void ClearSet(uint32_t set) { W32(U32(set + 0x18) + 8, 0); }

float F32(uint32_t value_info) {
  const uint32_t bits = U32(value_info + 0x20);
  float f;
  std::memcpy(&f, &bits, 4);
  return f;
}

void SetF32(uint32_t value_info, float f) {
  uint32_t bits;
  std::memcpy(&bits, &f, 4);
  W32(value_info + 0x20, bits);
}

// The prompt asks for a figure: a software portal without a real one, and nothing on it.
bool Wanted() {
  auto* portal = skylanders::GetSoftwarePortal();
  if (!portal || skylanders::RealPortalConnected()) return false;
  for (int slot = 0; slot < skylanders::portal::kMaxFigures; ++slot) {
    if (portal->HasFigure(slot)) return false;
  }
  return true;
}

// Stable UTF-16 text per name; SetStringText keeps a guest buffer per pointer.
const char16_t* Utf16(const std::string& s) {
  static std::map<std::string, std::u16string> texts;
  std::u16string& t = texts[s];
  if (t.empty()) {
    for (unsigned char c : s) t += c < 0x80 ? char16_t(c) : u'?';  // the game font is Latin only
  }
  return t.c_str();
}

void Build(GuestCalls& g, uint32_t root, uint32_t defs) {
  const uint32_t prompt = ByTitle(defs, "PortalPrompt_AtoJoin");
  const uint32_t confirm = ByTitle(defs, "Pause_Quit_Confirm");
  if (!prompt || !confirm) return;
  const auto figures =
      skylanders::portal::ScanFigureCatalog(skylanders::Utf8ToPath(REXCVAR_GET(portal_figures_dir)));
  if (figures.empty()) return;
  // "No" closes the page; its clones keep that action ("Yes" would quit the game).
  const uint32_t no_def = ByTitle(Member(confirm, "menu options"), "Prompt_No");
  const uint32_t no_actions = Member(no_def, "button action macros");
  if (!no_def || SetCount(no_actions) != 1 || Name(SetAt(no_actions, 0)) != "Menu - Close Menu") {
    REXLOG_WARN("portal picker: Pause_Quit_Confirm has no 'No' item that closes the page");
    return;
  }
  const int grid_index = WithMember(Member(confirm, "extra def data"), "rows");
  const uint32_t grid_src = grid_index < 0 ? 0 : SetAt(Member(confirm, "extra def data"), grid_index);
  uint32_t row_src = 0;
  for (uint32_t i = 0; i < SetCount(Member(grid_src, "rows")); ++i) {
    const uint32_t row = SetAt(Member(grid_src, "rows"), i);
    if (IndexOf(Member(row, "items"), no_def) >= 0) row_src = row;
  }
  if (!row_src) {
    REXLOG_WARN("portal picker: no grid row for 'No' on Pause_Quit_Confirm");
    return;
  }

  const uint32_t close_menu = SetAt(no_actions, 0);
  const uint32_t open_menu = close_menu - kFileCloseMenu + kFileOpenMenu;
  const uint32_t open_ref_base = Deref(Member(Deref(Member(root, "defaults")), "open menu base"));
  if (Name(open_menu) != "Menu - Open Menu" || !open_ref_base) {
    REXLOG_WARN("portal picker: Menu - Open Menu not found ({:08X} '{}', base {:08X} vt {:08X})", open_menu,
                Name(open_menu), open_ref_base, U32(Member(root, "defaults")));
    return;
  }
  if (!g_title) {
    g_title = g.Clone(TitleOf(no_def));
    if (!g_title) return;
    SetStringText(g_title, u"Choose a Skylander");
  }

  const uint32_t opener = g.Clone(no_def);
  const uint32_t open_ref = opener ? g.Clone(open_ref_base) : 0;
  const uint32_t page = open_ref ? g.Clone(confirm) : 0;
  const uint32_t grid = page ? g.Clone(grid_src) : 0;
  if (!grid) return;
  SetEntry(Member(opener, "button action macros"), 0, open_menu);
  g.SetRef(Member(open_ref, "open menu"), g_title);
  g.Append(Member(opener, "extra def data"), open_ref);
  g.SetRef(Member(page, "title"), g_title);
  SetEntry(Member(page, "extra def data"), grid_index, grid);
  const uint32_t options = Member(page, "menu options");
  const uint32_t rows = Member(grid, "rows");
  ClearSet(options);
  ClearSet(rows);
  const float y0 = F32(Member(row_src, "row y offset"));
  const float step = F32(Member(row_src, "row total height"));
  g_choices.clear();
  for (size_t i = 0; i < figures.size() && i < kMaxFigures; ++i) {
    const uint32_t item = g.Clone(no_def);
    const uint32_t title = item ? g.Clone(TitleOf(no_def)) : 0;
    const uint32_t row = title ? g.Clone(row_src) : 0;
    if (!row) return;
    SetStringText(title, Utf16(figures[i].display_name));
    g.SetRef(Member(item, "title"), title);
    const uint32_t row_items = Member(row, "items");
    SetEntry(row_items, 0, item);
    W32(U32(row_items + 0x18) + 8, 1);
    SetF32(Member(row, "row y offset"), y0 + step * float(i));
    g.Append(rows, row);
    g.Append(options, item);
    g_choices.push_back({item, figures[i].path});
  }
  g.SetRef(Member(page, "default menu option"), g_choices.front().item_def);
  g.Append(defs, page);
  g.Append(Member(prompt, "menu options"), opener);
  g.SetRef(Member(prompt, "default menu option"), opener);  // the prompt page focuses nothing by itself
  g_page = page;
  g_opener = opener;
  REXLOG_INFO("portal picker: page {:08X} with {} of {} figures", page, g_choices.size(), figures.size());
}

}  // namespace

void PortalPickerOnMacro(PPCContext& ctx, uint8_t* base, uint32_t root, uint32_t macro, bool accept) {
  if (accept && g_page) {
    const uint32_t item = Path(root, {"item info scratch", "item def"});
    for (const Choice& c : g_choices) {
      if (c.item_def != item) continue;
      std::string error;
      if (skylanders::PlaceFigureFromFile(0, c.path, &error)) {
        REXLOG_INFO("portal picker: placed {}", c.path.string());
      } else {
        REXLOG_WARN("portal picker: could not place {}: {}", c.path.string(), error);
      }
    }
  }
  if (Name(macro) != "Menu - Show Menu Page") return;
  const uint32_t defs = Member(root, "menu page definitions");
  const int index = IndexOf(defs, g_page);
  const bool wanted = Wanted();
  if (wanted == (index >= 0)) return;
  GuestCalls g(ctx, base);
  if (wanted) {
    Build(g, root, defs);
    return;
  }
  g.Call(kFnListRemove, U32(defs + 0x18), uint32_t(index));
  const uint32_t prompt = ByTitle(defs, "PortalPrompt_AtoJoin");
  const uint32_t prompt_options = Member(prompt, "menu options");
  g.SetRef(Member(prompt, "default menu option"), 0);
  const int opener = IndexOf(prompt_options, g_opener);
  if (opener >= 0) g.Call(kFnListRemove, U32(prompt_options + 0x18), uint32_t(opener));
  g_page = g_opener = 0;
  g_choices.clear();
}

}  // namespace giantsrecomp::game_ui
