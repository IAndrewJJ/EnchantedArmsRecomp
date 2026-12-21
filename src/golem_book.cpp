#include "golem_book.h"

#include <imgui.h>
#include <rex/cvar.h>
#include <rex/hook.h>
#include <rex/ui/immediate_drawer.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <map>
#include <mutex>
#include <string>
#include <vector>

#include "cheat_rules.h"
#include "fps_counter.h"
#include "generated/default/enchantedarmsrecomp_init.h"
#include "golem_discovery.h"
#include "golem_turntable.h"
#include "guest_memory.h"
#include "pc_prompts.h"
#include "play_options.h"

namespace ea::book {
namespace {
using Bytes = std::vector<uint8_t>;
using Color = uint32_t;
struct Skill {
  std::string name, effect;
};
struct Entry {
  std::string name;
  unsigned id, face, element, level, vp, sp;
  bool owned;
  std::vector<Skill> skills;
  bool known = true;
};
std::mutex lock;
Discoveries currentRun;
std::filesystem::path root;
std::vector<Entry> list;
std::vector<int> filtered;
std::map<unsigned, Skill> skills;
std::map<unsigned, std::vector<Color>> faces;
ImFont *body = nullptr, *heading = nullptr;
std::map<unsigned, ImFontAtlasRectId> portraits;
bool loaded = false, open = false, extra = false, releasing = false, letterbox = true;
uint32_t owner = 0;
uint64_t seen = 0, repeat = 0;
unsigned previous = 0, action = 0, enabledRows = 0;
int row = 0, filter = 0, selected = 0, start = 0;
bool Active(uint64_t frame) { return owner && frame - seen <= 2; }

Bytes Read(const std::filesystem::path& file) {
  std::ifstream in(file, std::ios::binary | std::ios::ate);
  if (!in || in.tellg() <= 0 || in.tellg() > 16 * 1024 * 1024) return {};
  Bytes result(size_t(in.tellg()));
  if (!in.seekg(0).read(reinterpret_cast<char*>(result.data()), result.size())) return {};
  return result;
}
unsigned U16(const Bytes& data, size_t i) { return data.at(i) * 256u + data.at(i + 1); }
unsigned U32(const Bytes& data, size_t i) { return (U16(data, i) << 16) | U16(data, i + 2); }
std::string Text(const Bytes& data, size_t off) {
  std::string s;
  for (size_t i = 0; i < 160; ++i) {
    unsigned ch = U16(data, off + 2 * i);
    if (!ch) break;
    s += ch >= 32 && ch < 127 ? char(ch) : ' ';
  }
  return s;
}
struct Guide {
  unsigned level = 0, hp = 0, ep = 0, vp = 0;
  std::vector<std::string> places, recipe;
};
std::map<unsigned, Guide> guides;
std::map<unsigned, std::string> locationNames;
std::map<unsigned, std::vector<unsigned>> sightings;
void LoadGuide() {
  auto init = Read(root / "param/initparam.bnd");
  std::map<std::string, size_t> src;
  for (unsigned i = 0; i < std::min(256u, U32(init, 16)); i++) {
    size_t stride = init.at(12) == 160 ? 16 : 20, at = 32 + i * stride,
           n = U32(init, at + stride - 4);
    std::string key;
    for (int j = 0; j < 64 && init.at(n + j); j++) key += char(std::tolower(init.at(n + j)));
    src[key] = U32(init, at + 8);
  }
  auto units = Read(root / "battle/unitparam.bin");
  for (unsigned i = 0; i < U16(units, 10); i++) {
    auto id = U32(units, 48 + i * 8), p = U32(units, 52 + i * 8);
    if (!Golem(id)) continue;
    auto& g = guides[id];
    g.level = U32(units, p + 20);
    g.hp = U32(units, p + 24);
    g.ep = U32(units, p + 28);
    g.vp = U32(units, p + 52);
  }
  auto recipes = src.at("golemrecipeparam.bin");
  for (unsigned i = 0; i < U16(init, recipes + 10); i++) {
    auto key = U32(init, recipes + 48 + i * 8);
    auto p = recipes + U32(init, recipes + 52 + i * 8);
    auto& g = guides[PartyId(key)];
    const char* names[] = {"Power Gem", "Mind Gem", "Speed Gem"};
    for (int j = 0; j < 3; j++) {
      unsigned item = U16(init, p + 4 + 4 * j), qty = U16(init, p + 6 + 4 * j);
      if (qty && item == 4000 + 100 * j)
        g.recipe.push_back(std::string(names[j]) + "   x " + std::to_string(qty));
    }
  }
  auto maps = src.at("maplist.dat");
  auto& names = locationNames;
  for (unsigned i = 0; i < U16(init, maps + 4); i++) {
    size_t at = maps + 8 + 32 * i;
    auto place = Text(init, maps + U32(init, at + 4));
    if (place == "Enchant Uiversity") place = "Enchant University";
    names[U32(init, at)] = place;
  }
  auto add = [&](unsigned id, unsigned region, unsigned sub = 65535) {
    auto place = names[(region << 16) | 65535];
    if (place.empty()) return;
    if (sub != 65535 && !names[(region << 16) | sub].empty())
      place += " / " + names[(region << 16) | sub];
    auto& v = guides[id].places;
    if (std::find(v.begin(), v.end(), place) == v.end()) v.push_back(place);
  };
  auto enc = Read(root / "param/EncountRecode.dat");
  for (size_t pos = 0; pos + 656 <= enc.size(); pos += 656)
    for (unsigned i = 0; i < std::min(40u, unsigned(enc[pos + 1])); i++)
      if (auto id = PartyId(U32(enc, pos + 16 + i * 16))) add(id, enc[pos]);
  // Scripted duel, chest and reward sources from the local campaign.
  for (auto [id, region, sub] : std::initializer_list<std::array<unsigned, 3>>{
           {7480, 25, 1}, {7210, 27, 3},  {7410, 28, 0},  {7280, 40, 0},  {7460, 40, 2},
           {7250, 61, 2}, {7340, 63, 2},  {7240, 68, 1},  {7490, 80, 2},  {7320, 81, 3},
           {7440, 83, 2}, {7300, 83, 10}, {7420, 83, 10}, {7350, 83, 12}, {7230, 86, 0},
           {7270, 86, 0}, {7220, 25, 1},  {7470, 45, 2},  {7200, 83, 13}, {7490, 83, 7},
           {7340, 83, 9}})
    add(id + 9, region, sub);
}
void LoadSkills() {
  auto b = Read(root / "Param" / "InitParam.bnd");
  size_t step = b.at(12) == 160 ? 16 : 20;
  for (unsigned i = 0; i < std::min(256u, U32(b, 16)); ++i) {
    size_t at = 32 + i * step, name = U32(b, at + step - 4);
    std::string key;
    for (unsigned j = 0; j < 32 && b.at(name + j); ++j) key += char(std::tolower(b.at(name + j)));
    if (key != "skilllist.txt") continue;
    size_t pos = U32(b, at + 8);
    for (unsigned j = 0; j < std::min(4096u, U32(b, pos)); ++j) {
      size_t p = pos + 16 + j * 12;
      skills[U32(b, p)] = {Text(b, pos + U32(b, p + 4)), Text(b, pos + U32(b, p + 8))};
    }
    break;
  }
}
// The party screen uses a tiled DXT3 portrait atlas. Decode only mapped faces.
Color Pixel(const Bytes& atlas, size_t offset, unsigned u, unsigned v) {
  unsigned x = u / 4, y = v / 4;
  unsigned macro = ((x >> 5) + (y >> 5) * 8) << 11;
  unsigned micro = ((x & 7) + ((y & 14) << 2)) << 4;
  unsigned t = macro + ((micro & ~15u) << 1) + (micro & 15) + ((y & 1) << 4);
  size_t p = offset + (((t & ~511u) << 3) + ((y & 16) << 7) + ((t & 448) << 2) +
                       (((((y & 8) >> 2) + (x >> 3)) & 3) << 6) + (t & 63));
  unsigned a = U16(atlas, p + 8), b = U16(atlas, p + 10);
  unsigned k = (U16(atlas, p + 12 + (v % 4) / 2 * 2) >> ((v % 2) * 8 + (u % 4) * 2)) & 3;
  unsigned alpha = ((U16(atlas, p + 2 * (v % 4)) >> (4 * (u % 4))) & 15) * 17;
  auto channel = [&](int shift, unsigned mask) {
    unsigned c = ((a >> shift) & mask) * 255 / mask, d = ((b >> shift) & mask) * 255 / mask;
    return k == 0 ? c : k == 1 ? d : k == 2 ? (2 * c + d) / 3 : (c + 2 * d) / 3;
  };
  return IM_COL32(channel(11, 31), channel(5, 63), channel(0, 31), alpha);
}
void LoadFaces() {
  auto b = Read(root / "Menu" / "facemap.dat"), atlas = Read(root / "Menu" / "Field.xpr");
  size_t offset = 12ull + U32(atlas, 4) + 65536;
  if (offset + 1048576 > atlas.size()) return;
  for (unsigned i = 0; i < std::min(256u, U32(b, 0)); ++i) {
    size_t p = 4 + i * 16;
    unsigned x = U16(b, p + 8), y = U16(b, p + 10);
    if (x + 98 > 1024 || y + 48 > 1024) continue;
    auto& face = faces[U32(b, p)];
    face.reserve(98 * 48);
    for (unsigned j = 0; j < 48; j++)
      for (unsigned k = 0; k < 98; k++) face.push_back(Pixel(atlas, offset, x + k, y + j));
  }
}
void Snapshot() {
  list.clear();
  GuestMemory m(rex::system::kernel_state()->memory());
  uint32_t party, data, count;
  if (!cheats::Owner(m, party) || !cheats::Roster(m, party, data, count)) return;
  auto known = currentRun;
  EncounterHistory(m, party, known);
  if (!loaded) {
    loaded = true;
    try {
      LoadSkills();
      LoadGuide();
    } catch (const std::exception&) {
      REXLOG_WARN("EA Golems: some guide data unavailable");
    }
  }
  for (unsigned i = 0; i < count; i++) {
    unsigned r = data + i * cheats::kRecordSize;
    auto field = [&](unsigned off) {
      uint32_t v = 0;
      m.Read32(r + off, v);
      return v;
    };
    unsigned id = field(0x1ac);
    if (!Golem(id)) continue;
    bool owned = field(0x1a8) == 1;
    if (!owned && !known.test(id)) {
      Entry hidden{};
      hidden.id = id;
      hidden.name = "???";
      hidden.known = false;
      list.push_back(std::move(hidden));
      continue;
    }
    Entry e{"", id, field(0xd0), field(0xdc), field(0x1b4), field(0x1c8), field(0x1c0), owned, {}};
    for (unsigned j = 0; j < 32; ++j) {
      uint16_t ch = 0;
      if (!m.Read16(r + 44 + 2 * j, ch) || !ch) break;
      e.name += ch >= 32 && ch < 127 ? char(ch) : '?';
    }
    if (e.name.empty()) continue;
    for (unsigned j = 0; j < std::min(8u, field(0x234)); ++j) {
      unsigned ref = field(0x23c + 4 * j), tag, key;
      if (!ref || ref > 0xffffffd0 || !m.Read32(ref + 4, tag) || tag != 0x534b494c ||
          !m.Read32(ref + 36, key))
        continue;
      auto it = skills.find(key);
      if (it != skills.end()) e.skills.push_back(it->second);
    }
    list.push_back(std::move(e));
  }
  REXLOG_INFO("EA Golems: {} records, {} recruited, {} portraits, {} skill texts", list.size(),
              std::count_if(list.begin(), list.end(), [](auto& e) { return e.owned; }),
              portraits.size(), skills.size());
}
int Tabs() {
  return std::any_of(list.begin(), list.end(), [](const Entry& e) { return Added(e.id); }) ? 4 : 3;
}
ListWheel listWheel;
bool details = false, typing = false, inspecting = false, moved = false, dirty = false;
int element = -1, origin = 0, placeIndex = 0;
float zoom = 1;
std::string query;
const char* elements[] = {"Neutral", "Earth", "Water", "Fire", "Wind", "Light", "Dark"};
void Filter(int n) {
  listWheel = {};
  filter = n;
  start = selected = 0;
  filtered.clear();
  for (int i = 0; i < int(list.size()); i++)
    if ((!n || (n == 3 ? Added(list[i].id) : list[i].owned == (n == 1))) &&
        (element < 0 || (list[i].known && list[i].element == unsigned(element))) &&
        (query.empty() ||
         (list[i].known && std::search(list[i].name.begin(), list[i].name.end(), query.begin(),
                                       query.end(), [](unsigned char a, unsigned char b) {
                                         return std::toupper(a) == std::toupper(b);
                                       }) != list[i].name.end())))
      filtered.push_back(i);
  placeIndex = 0;
}
void Select(int n) {
  selected = std::clamp(n, 0, std::max(0, int(filtered.size()) - 1));
  start = std::clamp(start, selected - Page + 1, selected);
}
void Close() {
  open = false;
  typing = inspecting = false;
  releasing = true;
  action = 0;
}
}  // namespace
bool Scroll(uint64_t frame, int delta, int detent, float x, float y, float width, float height) {
  std::lock_guard guard(lock);
  if (!open || !Active(frame) || width <= 0 || height <= 0) return false;
  float sx = width / 1280, sy = height / 720;
  if (letterbox) sx = sy = std::min(sx, sy);
  float px = (x - width / 2) / sx + 640, py = (y - height / 2) / sy + 360;
  if (px >= 567 && px < 917 && py >= 209 && py < 569 && !filtered.empty() &&
      list[filtered[selected]].known) {
    zoom = std::clamp(zoom + .15f * delta / detent, .7f, 2.8f);
    dirty = true;
    return true;
  }
  int hover =
      ListRow(std::lround((x - width / 2) / sx + 640), std::lround((y - height / 2) / sy + 360));
  listWheel.Scroll(delta, detent, hover, int(filtered.size()), start, selected);
  return true;
}
void ObserveBattle(uint64_t frame) {
  static thread_local uint64_t last = 0;
  if (frame >= last && frame - last < 10) return;
  last = frame;
  GuestMemory m(rex::system::kernel_state()->memory());
  Discoveries active;
  BattleEnemies(m, active);
  std::lock_guard guard(lock);
  currentRun |= active;
  unsigned place = play::fieldLocation.load();
  if (place != ~0u)
    for (unsigned id = 1; id < active.size(); id++) {
      if (!active.test(id)) continue;
      auto& visited = sightings[id];
      if (std::find(visited.begin(), visited.end(), place) == visited.end())
        visited.push_back(place);
    }
}
void ResetDiscoveries() {
  std::lock_guard guard(lock);
  currentRun.reset();
  sightings.clear();
  play::fieldLocation = ~0u;
}
namespace {
std::filesystem::path modelFolder;
rex::ui::ImmediateDrawer* graphics = nullptr;
std::unique_ptr<rex::ui::ImmediateTexture> preview;
Turntable table;
unsigned showing = 0;
double lastRender = -1;
float yaw = 0;
bool paused = false;

bool Preview(unsigned id) {
  if (!graphics || (showing == id && !preview)) return false;
  const double now = ImGui::GetTime();
  try {
    if (showing != id) {
      showing = id;
      preview.reset();
      paused = false;
      zoom = 1;
      placeIndex = 0;
      dirty = false;
      lastRender = -1;
      yaw = 3.42f;
      table.load(Read(modelFolder / (std::to_string(id) + ".bin")));
    }
    if (!dirty && lastRender >= 0 && (paused || now - lastRender < 1. / 30. - .001))
      return bool(preview);
    if (lastRender >= 0 && !paused)
      yaw = std::fmod(yaw + float(std::min(.08, now - lastRender)) * .52f, 6.2831853f);
    table.render(yaw, zoom);
    dirty = false;
    lastRender = now;
    preview = graphics->CreateTexture(table.N, table.N, rex::ui::ImmediateTextureFilter::kLinear,
                                      false, reinterpret_cast<const uint8_t*>(table.pixels.data()));
    return bool(preview);
  } catch (const std::exception&) {
    table = Turntable{};
    preview.reset();
    lastRender = 0;
    paused = true;
    REXLOG_WARN("EA Golems: preview unavailable for {}", id);
    return false;
  }
}
}  // namespace
bool Key(uint64_t frame, int k) {
  std::lock_guard guard(lock);
  if (!open || !Active(frame)) return false;
  if (!typing) {
    if (k == 0x46) {
      typing = true;
      return true;
    }
    if (k == 0x09) {
      details = !details;
      return true;
    }
    return false;
  }
  if (k == 13 || k == 27) {
    typing = false;
    if (k == 27) query.clear();
  } else if (k == 8) {
    if (!query.empty()) query.pop_back();
  } else if (k == 46)
    query.clear();
  else if (((k >= 65 && k <= 90) || (k >= 48 && k <= 57) || k == 32) && query.size() < 24)
    query += char(k);
  Filter(filter);
  return true;
}
bool Inspect(uint64_t frame, int phase, float x, float y, float w, float h) {
  std::lock_guard guard(lock);
  if (!open || !Active(frame) || w <= 0 || h <= 0) {
    inspecting = false;
    return false;
  }
  float sx = w / 1280, sy = h / 720;
  if (letterbox) sx = sy = std::min(sx, sy);
  int px = int((x - w / 2) / sx + 640), py = int((y - h / 2) / sy + 360);
  if (phase == 1) {
    typing = px >= 314 && px < 573 && py >= 67 && py < 109;
    if (typing) {
      if (px > 538) {
        query.clear();
        Filter(filter);
      }
      return true;
    }
    if (px >= 567 && px < 917 && py >= 209 && py < 569 && preview && !filtered.empty() &&
        list[filtered[selected]].known) {
      inspecting = true;
      moved = false;
      origin = px;
    }
  }
  if (!inspecting) return false;
  if (phase == 2) {
    if (!moved) paused = !paused;
    inspecting = false;
  } else if (std::abs(px - origin) > 2) {
    yaw += (px - origin) * .014f;
    origin = px;
    paused = moved = dirty = true;
  }
  return true;
}
void SetDrawer(rex::ui::ImmediateDrawer* drawer) {
  std::lock_guard guard(lock);
  preview.reset();
  showing = 0;
  graphics = drawer;
}
std::string SkillInfo(unsigned id) {
  std::lock_guard guard(lock);
  if (skills.empty()) {
    try {
      LoadSkills();
    } catch (...) {
      return {};
    }
  }
  auto it = skills.find(id);
  if (it == skills.end()) return {};
  return it->second.name + "\n" + it->second.effect;
}

void SetRoot(const std::filesystem::path& path, const std::filesystem::path& models) {
  root = path;
  modelFolder = models;
}
void Input(uint64_t frame, unsigned& buttons, int16_t& x, int16_t& y) {
  std::lock_guard guard(lock);
  unsigned now = buttons |
                 (y > 16000    ? 1
                  : y < -16000 ? 2
                               : 0) |
                 (x > 16000    ? 8
                  : x < -16000 ? 4
                               : 0);
  unsigned press = now & ~previous;
  previous = now;
  if (releasing) {
    if (!now)
      releasing = false;
    else {
      buttons = 0;
      x = y = 0;
      return;
    }
  }
  if (!Active(frame)) return;
  if (press & 15)
    repeat = frame + 18;
  else if ((now & 15) && frame >= repeat) {
    press |= now & 15;
    repeat = frame + 5;
  }
  if (open && typing) {
    if (press & 0x2000) typing = false;
    buttons = 0;
    x = y = 0;
    return;
  }
  if (open || extra) {
    action |= press;
    buttons = 0;
    x = y = 0;
  } else {
    if (now & 3) {
      action |= press & 3;
      buttons &= ~0x1003u;
      y = 0;
    }
  }
}
int Update(uint64_t frame, uint32_t menu, unsigned current, unsigned enabled, bool point, int x,
           int y, bool& click) {
  std::lock_guard guard(lock);
  if (!Active(frame) || owner != menu) {
    extra = open = false;
    action = 0;
    letterbox = rex::cvar::Query<bool>("present_letterbox");
  }
  owner = menu;
  seen = frame;
  enabledRows = enabled;
  unsigned keys = action;
  action = 0;
  bool confirm = click;
  click = false;
  if (open) {
    if (keys & 0x2000) {
      Close();
      return -1;
    }
    if (keys & 0x8000) details = !details;
    if (keys & 0x40) {
      element = element == 6 ? -1 : element + 1;
      Filter(filter);
    }
    if (keys & 0x80) ++placeIndex;
    if (keys & 0x1000) paused = !paused;
    if (keys & 0x4000) Filter((filter + 1) % Tabs());
    if (keys & 1) Select(selected - 1);
    if (keys & 2) Select(selected + 1);
    if (keys & (4 | 0x100)) Select(selected - Page);
    if (keys & (8 | 0x200)) Select(selected + Page);
    if (point) {
      if (confirm && y >= 600 && y <= 655 && x >= 560 && x < 780) {
        element = element == 6 ? -1 : element + 1;
        Filter(filter);
      }
      if (confirm && y >= 600 && y <= 655 && x >= 790 && x < 1000) details = !details;
      if (confirm && details && x >= 925 && x <= 1160 && y >= 488 && y <= 570) ++placeIndex;
      if (confirm && x >= 1020 && x <= 1175 && y >= 600 && y <= 655) Close();
      if (confirm && x >= 115 && x < 535 && y >= 130 && y < 174) Filter((x - 115) / (420 / Tabs()));
      if (int hover = ListRow(x, y); hover >= 0) {
        int n = start + hover;
        if (n < int(filtered.size())) Select(n);
      }
      if (confirm && y >= 600 && y <= 655) {
        if (x >= 115 && x <= 245) Select(selected - Page);
        if (x >= 405 && x <= 535) Select(selected + Page);
      }
    }
    return -1;
  }
  row = extra ? 3 : DisplayRow(current);
  int next = row;
  if (point) {
    next = RailHit(x, y);
    if (next < 0) return -1;
  } else if (keys & 3) {
    for (int i = 0; i < 10; i++) {
      next = (next + ((keys & 1) ? 9 : 1)) % 10;
      if (next == 3 || (enabled & (1u << NativeRow(next)))) break;
    }
  } else if (!extra)
    return -1;
  if (next != 3 && !(enabled & (1u << NativeRow(next)))) return -1;
  row = next;
  extra = row == 3;
  if (extra) {
    if (confirm || (keys & 0x1000)) {
      Snapshot();
      element = -1;
      query.clear();
      details = typing = inspecting = false;
      Filter(0);
      open = true;
    } else if (keys & 0x2000) {
      extra = false;
      releasing = true;
      row = DisplayRow(current);
    }
    return -1;
  }
  click = confirm;
  return NativeRow(row);
}

void Configure(ImFontAtlas* atlas) {
  auto font = [&](const char* path, float size) -> ImFont* {
    std::error_code ec;
    if (!std::filesystem::is_regular_file(path, ec)) return nullptr;
    return atlas->AddFontFromFileTTF(path, size);
  };
#ifdef _WIN32
  body = font("C:/Windows/Fonts/seguisb.ttf", 38);
  heading = font("C:/Windows/Fonts/georgia.ttf", 54);
#else
  body = font("/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf", 38);
  heading = font("/usr/share/fonts/truetype/dejavu/DejaVuSerif.ttf", 54);
#endif
  // Pack the portraits once before the renderer uploads the font texture.
  portraits.clear();
  try {
    LoadFaces();
  } catch (const std::exception&) {
    REXLOG_WARN("EA Golems: portrait atlas unavailable");
  }
  if (!faces.empty()) {
    atlas->TexDesiredFormat = ImTextureFormat_RGBA32;
    atlas->TexPixelsUseColors = true;
    for (auto& [key, pixels] : faces) {
      if (pixels.size() != 98 * 48) continue;
      ImFontAtlasRect rect;
      auto id = atlas->AddCustomRect(100, 50, &rect);
      if (id == ImFontAtlasRectId_Invalid || !atlas->TexData || atlas->TexData->BytesPerPixel != 4)
        continue;
      portraits[key] = id;
      // Duplicate the border so bilinear filtering cannot sample adjacent glyphs.
      for (int y = 0; y < 50; y++) {
        auto* dst = static_cast<Color*>(atlas->TexData->GetPixelsAt(rect.x, rect.y + y));
        for (int x = 0; x < 100; x++)
          dst[x] = pixels[98 * std::clamp(y - 1, 0, 47) + std::clamp(x - 1, 0, 97)];
      }
    }
    faces.clear();
  }
}

void Cursor(ImGuiIO& io) {
  // Build the lance along its own axis. Only the tail grows with resolution.
  auto* dl = ImGui::GetForegroundDrawList();
  const float size = std::clamp(io.DisplaySize.y / 1000.f, .93f, 2.5f);
  auto point = [&](float u, float v) {
    return ImVec2(io.MousePos.x + size * (.85749f * u + .51450f * v),
                  io.MousePos.y + size * (.85749f * v - .51450f * u));
  };
  const bool pressed = io.MouseDown[0];
  constexpr Color ink = IM_COL32(16, 8, 26, 255), gold = IM_COL32(255, 203, 102, 255),
                  bronze = IM_COL32(168, 84, 28, 255), ivory = IM_COL32(255, 252, 219, 255);
  const Color glow = pressed ? IM_COL32(255, 224, 83, 255) : IM_COL32(235, 177, 255, 255);
  const Color mid = pressed ? IM_COL32(255, 112, 18, 255) : IM_COL32(162, 61, 255, 255);
  const Color shade = pressed ? IM_COL32(161, 32, 10, 255) : IM_COL32(67, 14, 130, 255);
  auto diamond = [&](float top, float center, float bottom, float radius, Color color) {
    dl->AddQuadFilled(point(0, top), point(radius, center), point(0, bottom),
                      point(-radius, center), color);
  };
  // A dark silhouette separates the polished edges from bright scenery.
  diamond(3, 22, 42, 11, IM_COL32(0, 0, 0, 118));
  diamond(0, 19, 37, 10, ink);
  diamond(21, 32, 40, 5, ink);
  for (int side : {-1, 1}) {
    auto q = [&](float u, float v) { return point(side * u, v); };
    auto wing = [&](float a, float b, float c, float d, float e, float f, Color color) {
      if (side == 1)
        dl->AddTriangleFilled(q(a, b), q(c, d), q(e, f), color);
      else
        dl->AddTriangleFilled(q(a, b), q(e, f), q(c, d), color);
    };
    wing(0, 0, 14, 29, 0, 24, ink);
    wing(0, 1, 12, 27, 0, 22, side < 0 ? ivory : gold);
    wing(0, 3, 10, 25, 0, 21, side < 0 ? gold : bronze);
    wing(4, 21, 13, 19, 8, 23, ink);
    wing(5, 21, 12, 19.6f, 8, 22, ivory);
  }
  diamond(20, 30, 39, 4, gold);
  diamond(23, 30, 36, 2.4f, ink);
  diamond(26, 30, 34, 1.8f, mid);
  diamond(3, 19, 31, 9, ink);
  diamond(4, 19, 29, 8, gold);
  diamond(6, 19, 27, 6.7f, shade);
  const auto flags = dl->Flags;
  dl->Flags &= ~ImDrawListFlags_AntiAliasedFill;
  auto tip = point(0, 5), left = point(-6.6f, 19), right = point(6.6f, 19), ridge = point(0, 16),
       end = point(0, 27);
  dl->AddTriangleFilled(tip, ridge, left, glow);
  dl->AddTriangleFilled(tip, right, ridge, mid);
  dl->AddTriangleFilled(left, ridge, end, mid);
  dl->AddTriangleFilled(ridge, right, end, shade);
  diamond(10, 17, 24, 3, IM_COL32(28, 5, 54, 220));
  dl->Flags = flags;
  dl->AddLine(point(0, 1), point(-4.8f, 17), ivory, size);
  diamond(13, 17, 21, 1.3f, ivory);
  diamond(25, 27, 29, 2, ivory);
}
void Draw(ImGuiIO& io) {
  std::lock_guard guard(lock);
  if (!Active(GameFrameCount())) return;
  auto* dl = ImGui::GetForegroundDrawList();
  float sx = io.DisplaySize.x / 1280, sy = io.DisplaySize.y / 720;
  if (letterbox) sx = sy = std::min(sx, sy);
  if (sx <= 0 || sy <= 0) return;
  auto p = [&](float x, float y) {
    return ImVec2(io.DisplaySize.x * .5f + (x - 640) * sx, io.DisplaySize.y * .5f + (y - 360) * sy);
  };
  constexpr Color ink = IM_COL32(12, 29, 35, 255), edge = IM_COL32(65, 115, 119, 255),
                  gold = IM_COL32(242, 209, 144, 255), ice = IM_COL32(119, 235, 222, 255),
                  paper = IM_COL32(242, 243, 235, 255), dim = IM_COL32(166, 190, 191, 255),
                  panel = IM_COL32(22, 49, 55, 255), bronze = IM_COL32(77, 59, 47, 255);
  auto box = [&](float x, float y, float w, float h, Color c, float radius = 0) {
    dl->AddRectFilled(p(x, y), p(x + w, y + h), c, radius * sy);
  };
  auto text = [&](float x, float y, float size, Color c, const std::string& s, float width = 0.f) {
    auto* font = (size >= 34 && heading) ? heading : body ? body : ImGui::GetFont();
    float f = size * sy;
    if (width > 0)
      f *= std::min(1.f, width * sx / std::max(1.f, font->CalcTextSizeA(f, 1e5f, 0, s.c_str()).x));
    dl->AddText(font, f, p(x + 1, y + 1), IM_COL32(0, 0, 0, 165), s.c_str());
    dl->AddText(font, f, p(x, y), c, s.c_str());
  };
  auto gem = [&](float x, float y, float r, Color c) {
    dl->AddQuadFilled(p(x - r, y), p(x, y - r), p(x + r, y), p(x, y + r), c);
    dl->AddTriangleFilled(p(x - r, y), p(x, y - r), p(x, y), IM_COL32(255, 255, 255, 95));
  };
  auto wash = [&](float x, float y, float w, float h, Color a, Color b) {
    dl->AddRectFilledMultiColor(p(x, y), p(x + w, y + h), a, b, b, a);
  };
  auto frame = [&](float x, float y, float w, float h, Color c, float r = 0) {
    dl->AddRect(p(x, y), p(x + w, y + h), c, r * sy);
  };
  auto hot = [&](float x, float y, float w, float h) {
    auto a = p(x, y), b = p(x + w, y + h);
    return io.MousePos.x >= a.x && io.MousePos.x < b.x && io.MousePos.y >= a.y &&
           io.MousePos.y < b.y;
  };
  constexpr Color violet = IM_COL32(185, 124, 255, 255), brass = IM_COL32(163, 138, 94, 255),
                  night = IM_COL32(10, 17, 31, 255);
  auto crystal = [&](float x, float y, float r, Color c) {
    gem(x, y, r + 2, gold);
    gem(x, y, r, c);
    dl->AddTriangleFilled(p(x, y - r), p(x + r, y), p(x, y + r), IM_COL32(17, 6, 38, 132));
  };
  if (!open) {
    const char* titles[] = {"Edit Party", "Character", "Item", "Golems", "Map",
                            "Completion", "Help",      "Save", "Load",   "System"};
    wash(96, 105, 348, 501, ink, night);
    frame(99, 108, 342, 495, edge, 8);
    for (int x : {103, 437}) {
      box(x, 115, 1, 480, brass);
      for (int y : {115, 595}) gem(x, y, 4, gold);
    }
    for (int i = 0; i < 10; i++) {
      int top = 115 + i * 49;
      bool on = row == i, available = i == 3 || (enabledRows & (1u << NativeRow(i)));
      Color left = on ? IM_COL32(148, 91, 42, 255) : available ? bronze : ink;
      box(124, top + 3, 301, 41, night, 20);
      box(124, top, 301, 40, left, 20);
      wash(146, top, 257, 40, left, on ? IM_COL32(76, 36, 48, 255) : night);
      box(382, top, 43, 40, on ? IM_COL32(76, 36, 48, 255) : night, 20);
      frame(124, top, 301, 40, on ? gold : available ? brass : edge, 20);
      wash(148, top + 2, 253, 1, IM_COL32(255, 240, 206, 120), 0);
      dl->AddCircle(p(145, top + 20), 16 * sy, on ? gold : brass);
      crystal(145, top + 20, on ? 10 : 7, on ? gold : available ? brass : edge);
      if (on) {
        dl->AddTriangleFilled(p(108, top + 9), p(124, top + 20), p(108, top + 31), gold);
        gem(402, top + 20, 5, gold);
      }
      text(174, top + 5, 28, !available ? dim : on ? gold : paper, titles[i]);
    }
    if (extra) {
      box(0, 612, 1280, 34, ink);
      text(140, 615, 25, paper, "Browse golem portraits, skills and recruitment progress.");
    }
    return;
  }
  box(0, 0, 1280, 720, IM_COL32(4, 15, 20, 205));
  wash(78, 47, 1124, 626, night, ink);
  frame(78, 47, 1124, 626, brass);
  frame(84, 53, 1112, 614, edge);
  for (int x : {84, 1196})
    for (int y : {53, 667}) gem(x, y, 5, gold);
  crystal(120, 91, 13, violet);
  text(150, 66, 44, paper, "Golems");
  int owned = int(std::count_if(list.begin(), list.end(), [](auto& e) { return e.owned; }));
  int discovered = int(std::count_if(list.begin(), list.end(), [](auto& e) { return e.known; }));
  box(314, 67, 259, 42, ink, 5);
  frame(314, 67, 259, 42, typing ? gold : edge, 5);
  text(327, 76, 21, typing ? ice : dim,
       query.empty() && !typing ? "F   Search by name" : query + (typing ? "_" : ""), 208);
  if (!query.empty()) text(545, 76, 21, gold, "x");
  text(620, 76, 24, ice, std::to_string(discovered) + " / " + std::to_string(list.size()) + " seen", 240);
  text(885, 76, 24, gold, std::to_string(owned) + " / " + std::to_string(list.size()) + " recruited", 276);
  box(105, 119, 1070, 1, edge);
  const char* tabs[] = {"All", "Recruited", "Missing", "Added"};
  const int width = 420 / Tabs();
  for (int i = 0; i < Tabs(); i++) {
    int x = 115 + i * width;
    bool hover = hot(x, 130, width, 44);
    box(x, 132, width - 4, 38, filter == i ? bronze : hover ? edge : panel, 4);
    if (filter == i) box(x, 168, width - 4, 2, gold);
    auto* f = body ? body : ImGui::GetFont();
    float tw = std::min(float(width - 14), f->CalcTextSizeA(21 * sy, 10000, 0, tabs[i]).x / sx);
    text(x + (width - 4 - tw) / 2, 139, 21, filter == i ? gold : paper, tabs[i], width - 14);
  }
  auto number = [](int n) {
    char s[16];
    std::snprintf(s, sizeof(s), "%03d", n + 1);
    return std::string(s);
  };
  for (int i = start; i < std::min(start + Page, int(filtered.size())); i++) {
    auto& e = list[filtered[i]];
    int y = 181 + (i - start) * 45;
    bool on = i == selected;
    wash(115, y, 414, 42,
         on      ? bronze
         : i % 2 ? ink
                 : panel,
         on ? IM_COL32(52, 32, 62, 255) : night);
    if (on) {
      frame(115, y, 414, 42, brass, 3);
      gem(116, y + 21, 6, gold);
    }
    box(175, y + 9, 1, 24, on ? brass : edge);
    text(132, y + 10, 20, dim, number(filtered[i]));
    text(190, y + 8, 24, i == selected ? gold : paper, e.name, 285);
    if (e.owned) crystal(502, y + 21, 6, ice);
  }
  if (filtered.size() > Page) {
    box(536, 181, 2, 402, panel);
    float unit = 402.f / filtered.size();
    box(536, 181 + start * unit, 2, Page * unit, gold);
  }
  wash(553, 132, 619, 451, panel, night);
  frame(553, 132, 619, 451, edge, 6);
  dl->PushClipRect(p(554, 133), p(1171, 264), true);
  for (float radius : {75.f, 82.f, 111.f, 114.f})
    dl->AddCircle(p(1098, 192), radius * sy, IM_COL32(125, 217, 222, 30), 96);
  dl->PopClipRect();
  if (!list.empty() && owned == int(list.size())) {
    frame(89, 58, 1102, 604, gold, 6);
    text(154, 103, 15, gold, "GOLEM MASTER");
    for (int i = 0; i < 12; i++) crystal(106 + i * 97, 658, 3, i % 2 ? gold : violet);
  }
  if (filtered.empty())
    text(590, 298, 28, paper,
         list.empty()                     ? "Roster unavailable"
         : !query.empty() || element >= 0 ? "No matching golems"
         : filter == 1                    ? "No golems recruited yet"
                                          : "All golems recruited");
  else if (!list[filtered[selected]].known) {
    crystal(862, 268, 24, violet);
    text(802, 315, 24, dim, "Entry No. " + number(filtered[selected]));
    text(834, 350, 46, gold, "???");
    text(663, 419, 22, dim, "Encounter or recruit this golem to reveal its entry.", 418);
  } else {
    int index = filtered[selected];
    auto& e = list[index];
    text(576, 150, 33, paper, e.name, 338);
    text(935, 156, 20, e.owned ? ice : dim, e.owned ? "Recruited" : "Encountered", 210);
    box(574, 196, 576, 1, edge);
    constexpr Color elementsTint[] = {dim, 0xff5591c8, 0xffffac64, 0xff547aff, ice, gold, violet};
    crystal(944, 223, 7, e.element <= 6 ? elementsTint[e.element] : dim);
    text(961, 212, 21, gold, std::string(e.element <= 6 ? elements[e.element] : "Unknown") +
             "   Lv. " + std::to_string(e.level), 190);
    if (Preview(e.id)) {
      const bool over = hot(567, 209, 350, 360);
      for (int radius : {143, 151})
        dl->AddCircle(p(742, 381), radius * sy, IM_COL32(104, 193, 194, 35), 96);
      dl->AddImage(reinterpret_cast<ImTextureID>(preview.get()), p(569, 209), p(915, 555));
      if (paused || over)
        text(587, 550, 17, gold, paused ? "Drag to turn   Scroll to zoom   Click to spin"
                                        : "Drag to turn   Scroll to zoom   Click to pause", 310);
    } else {
      auto it = portraits.find(e.face);
      ImFontAtlasRect rect;
      if (it != portraits.end() && io.Fonts->GetCustomRect(it->second, &rect)) {
        auto uv = io.Fonts->TexUvScale;
        dl->AddImage(io.Fonts->TexRef, p(595, 309), p(889, 453),
                     {(rect.x + 1) * uv.x, (rect.y + 1) * uv.y},
                     {(rect.x + 99) * uv.x, (rect.y + 49) * uv.y});
      } else
        gem(742, 381, 30, ice);
    }
    constexpr int left = 935;
    if (details && guides.contains(e.id) && guides[e.id].level) {
      auto& g = guides[e.id];
      text(left, 272, 21, ice, "Base stats", 150);
      text(left + 127, 272, 20, dim, "Lv. " + std::to_string(g.level), 108);
      box(left, 299, 1144 - left, 1, edge);
      text(left, 308, 21, paper,
           "HP " + std::to_string(g.hp) + "     EP " + std::to_string(g.ep) + "     VP " +
               std::to_string(g.vp),
           1144 - left);
      text(left, 348, 21, ice, "Synthesis", 230);
      text(left, 376, 20, gold, e.name + " Core   x 1", 1144 - left);
      int line = 401;
      for (auto& item : g.recipe) {
        text(left, line, 19, paper, item, 1144 - left);
        line += 23;
      }
      box(left, 478, 1144 - left, 1, edge);
      text(left, 489, 21, ice, "Locations", 135);
      auto places = g.places;
      for (auto code : sightings[e.id]) {
        auto name = locationNames[(code & 0xffff0000) | 65535];
        if (name.empty()) continue;
        auto room = locationNames[code];
        if (!room.empty()) name += " / " + room;
        if (std::find(places.begin(), places.end(), name) == places.end()) places.push_back(name);
      }
      if (places.empty())
        text(left, 522, 20, dim, "No recorded area", 1144 - left);
      else {
        auto n = placeIndex % places.size();
        if (places.size() > 1)
          text(left + 126, 489, 18, gold,
               std::to_string(n + 1) + " / " + std::to_string(places.size()) + "   >", 90);
        auto& place = places[n];
        auto sep = place.find(" / ");
        text(left, 518, 21, paper, place.substr(0, sep), 1144 - left);
        if (sep != place.npos) text(left, 542, 19, dim, place.substr(sep + 3), 1144 - left);
      }
    } else {
      auto guide = guides.find(e.id);
      if (guide != guides.end() && guide->second.level) {
        const auto& g = guide->second;
        text(left, 260, 19, dim, "Base stats", 210);
        text(left, 288, 21, paper, "HP " + std::to_string(g.hp) + "    EP " + std::to_string(g.ep) +
             "    VP " + std::to_string(g.vp), 218);
      }
      box(left, 327, 216, 1, edge);
      text(left, 345, 20, ice, "Skills");
      int dy = std::min(36, 186 / std::max(1, int(e.skills.size())));
      int y = 378;
      for (auto& skill : e.skills) {
        text(left, y, std::min(22, dy - 1), paper, skill.name, 218);
        y += dy;
      }
      if (e.skills.empty()) text(left, 378, 20, dim, "No skills recorded", 218);
    }
  }
  auto button = [&](int x, int w, bool back = false) {
    bool hover = hot(x, 600, w, 55);
    box(x, 602, w, 44, hover ? edge : back ? bronze : panel, 6);
    frame(x, 602, w, 44, hover ? gold : back ? brass : edge, 6);
  };
  button(115, 130);
  button(405, 130);
  text(129, 612, 21, paper, "< Previous", 105);
  text(435, 612, 21, paper, "Next >");
  text(267, 612, 21, dim,
       std::to_string(filtered.empty() ? 0 : selected + 1) + " / " +
           std::to_string(filtered.size()));
  button(560, 220);
  button(790, 210);
  text(573, 612, 20, ice, element < 0 ? "All elements  >" : std::string(elements[element]) + "  >",
       190);
  text(803, 612, 20, gold,
       (prompts::device == prompts::Pad ? prompts::Label(3) : std::string("Tab")) +
           (details ? "   Show skills" : "   Details"),
       182);
  text(122, 648, 15, dim,
       prompts::Label(2) + "   Filter     " + prompts::Label(6) + " / " + prompts::Label(7) +
           "   Page",
       400);
  if (prompts::device == prompts::Pad)
    text(560, 648, 15, dim,
         prompts::Label(8) + "   Element     " + prompts::Label(9) + "   Location     " +
             prompts::Confirm() + "   Rotate",
         440);
  button(1020, 150, true);
  text(1034, 612, 22, gold, prompts::Back() + "   Back", 122);
}
}  // namespace ea::book

// Discard transient sightings on new game and when reading RENC from a save.
// The game serializes its own discovery records without any changes.
REX_HOOK_RAW(sub_82248AA0) {
  ea::book::ResetDiscoveries();
  __imp__sub_82248AA0(ctx, base);
}
REX_HOOK_RAW(sub_82248B78) {
  ea::book::ResetDiscoveries();
  __imp__sub_82248B78(ctx, base);
}
