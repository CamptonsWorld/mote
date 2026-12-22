// Platform-independent parts: search, text helpers, grid layout.
#pragma once
#include "emoji_data.h"
#include <algorithm>
#include <string>
#include <string_view>
#include <vector>
using U16 = std::u16string;
using SV = std::string_view;

inline U16 toU16(SV s) {
  U16 o;
  for (size_t i = 0; i < s.size();) {
    unsigned char c = s[i];
    int n = c < 0x80 ? 1 : (c >> 5) == 6 ? 2 : (c >> 4) == 14 ? 3 : (c >> 3) == 30 ? 4 : 0;
    if (!n || i + n > s.size()) { i++; continue; }
    char32_t cp = n == 1 ? c : c & (0xFF >> (n + 1));
    for (int k = 1; k < n; k++) cp = cp << 6 | (s[i + k] & 0x3F);
    i += n;
    if (cp < 0x10000) o += (char16_t)cp;
    else { cp -= 0x10000; o += (char16_t)(0xD800 + (cp >> 10)); o += (char16_t)(0xDC00 + (cp & 0x3FF)); }
  }
  return o;
}
inline std::string toU8(const U16& s) {
  std::string o;
  for (size_t i = 0; i < s.size(); i++) {
    char32_t c = s[i];
    if (c >= 0xD800 && c < 0xDC00 && i + 1 < s.size()) c = 0x10000 + ((c - 0xD800) << 10) + (s[++i] - 0xDC00);
    if (c < 0x80) o += (char)c;
    else if (c < 0x800) { o += (char)(0xC0 | c >> 6); o += (char)(0x80 | (c & 63)); }
    else if (c < 0x10000) { o += (char)(0xE0 | c >> 12); o += (char)(0x80 | (c >> 6 & 63)); o += (char)(0x80 | (c & 63)); }
    else { o += (char)(0xF0 | c >> 18); o += (char)(0x80 | (c >> 12 & 63)); o += (char)(0x80 | (c >> 6 & 63)); o += (char)(0x80 | (c & 63)); }
  }
  return o;
}
inline std::string lower(std::string s) { for (char& c : s) if (c >= 'A' && c <= 'Z') c += 32; return s; }
inline std::string trim(SV s) {
  size_t a = s.find_first_not_of(" \t\r\n"), b = s.find_last_not_of(" \t\r\n");
  return a == SV::npos ? "" : std::string(s.substr(a, b - a + 1));
}
inline std::vector<std::string> split(SV s, char d) {
  std::vector<std::string> v; size_t p = 0;
  while (p <= s.size()) { size_t q = s.find(d, p); if (q == SV::npos) q = s.size(); if (q > p) v.emplace_back(s.substr(p, q - p)); p = q + 1; }
  return v;
}

struct Alias { std::string word; U16 text; int emo = -1; };  // emo<0: free text, any length

// Finds the table entry for an emoji, ignoring variation selectors and skin tone.
inline int findEmo(const U16& t) {
  auto norm = [](const char16_t* p) {
    U16 r;
    for (; *p; p++) {
      if (*p == 0xFE0F) continue;
      if (*p == 0xD83C && p[1] >= 0xDFFB && p[1] <= 0xDFFF) { p++; continue; }
      r += *p;
    }
    return r;
  };
  U16 n = norm(t.c_str());
  if (n.empty()) return -1;
  for (int i = 0; i < EMO_N; i++) if (norm(EMO[i].s) == n) return i;
  return -1;
}
inline U16 withTone(int i, int tone) { return tone && EMO[i].skin >= 0 ? U16(SKINS[EMO[i].skin][tone - 1]) : U16(EMO[i].s); }

inline bool wordStart(SV hay, SV n) {
  for (size_t p = hay.find(n); p != SV::npos; p = hay.find(n, p + 1))
    if (!p || !((hay[p - 1] >= 'a' && hay[p - 1] <= 'z') || (hay[p - 1] >= '0' && hay[p - 1] <= '9'))) return true;
  return false;
}
inline bool listHas(SV list, SV n, bool prefix) {
  for (size_t p = 0; p <= list.size();) {
    size_t q = list.find('|', p); if (q == SV::npos) q = list.size();
    SV e = list.substr(p, q - p);
    if (prefix ? e.starts_with(n) : e == n) return true;
    p = q + 1;
  }
  return false;
}
inline int tokenScore(const Emo& e, SV t) {
  SV k = e.key, c = e.codes, g = e.tags;
  if (wordStart(k, t)) return 500;
  if (listHas(c, t, true)) return 460;
  if (listHas(g, t, false)) return 420;
  if (wordStart(c, t)) return 380;
  if (wordStart(g, t)) return 320;
  if (t.size() >= 3 && k.find(t) != SV::npos) return 120;
  return 0;
}
inline int score(const Emo& e, const std::string& q, const std::vector<std::string>& toks) {
  int total = 0;
  for (auto& t : toks) { int s = tokenScore(e, t); if (!s) return 0; total += s; }
  total /= (int)toks.size();
  std::string code = q; for (char& c : code) if (c == ' ') c = '_';
  SV k = e.key;
  if (k == q || listHas(e.codes, code, false)) total += 400;
  else if (k.starts_with(q)) total += 160;
  if (total) total -= std::min<int>(60, (int)k.size());
  return total;
}
// What people mean by common words, where the official names point elsewhere, and a nudge for the most used emoji.
inline const std::vector<std::pair<std::string, int>>& common() {
  static const auto v = [] {
    std::vector<std::pair<std::string, int>> r;
    for (auto [w, e] : std::initializer_list<std::pair<const char*, const char*>>{
      {"lol","😂"},{"haha","😂"},{"laugh","😂"},{"sad","😢"},{"happy","😊"},{"smile","😊"},{"love","❤️"},{"check","✅"},{"done","✅"},{"yes","👍"},{"no","👎"},
      {"like","👍"},{"thanks","🙏"},{"please","🙏"},{"hi","👋"},{"bye","👋"},{"angry","😡"},{"wow","😮"},{"cool","😎"},{"sick","🤢"},{"party","🎉"},{"congrats","🎉"},
      {"idea","💡"},{"ok","👌"},{"star","⭐"},{"arrow","➡️"},{"x","❌"},{"wrong","❌"},{"bug","🐛"},{"money","💰"},{"clap","👏"},{"cringe","😬"},{"sun","☀️"},{"dead","💀"}})
      r.push_back({w, findEmo(toU16(e))});
    return r;
  }();
  return v;
}
inline const std::vector<char>& popular() {
  static const auto v = [] {
    std::vector<char> r(EMO_N, 0);
    for (auto& e : split("❤️ 😂 🤣 👍 😭 🙏 😘 🥰 😍 😊 🎉 😁 💕 🥺 😅 🔥 🤦 🤷 🙄 😆 🤗 😉 🎂 🤔 👏 🙂 😳 🥳 😎 👌 💜 😔 💪 ✨ 💖 👀 😋 😏 😢 👉 💗 😩 💯 🌹 💞 🎈 💙 😃 😡 💐 😜 🙈 🤞 😄 🤤 🙌 🤪 ❣️ 😀 💋 💀 👇 💔 😌 💓 🤩 🙃 😬 😱 😴 🤭 😐 🌞 😒 😇 🌸 😈 🎶 ✌️ 🎊 🥵 😞 💚 ☀️ 🖤 💰 😚 👑 🎁 💥 🙋 ☹️ 😑 🥴 👈 💩 ✅ 👋 🤮 😤 🤢 🌟 ❗ 😥 🌈 💛 😝 😫 😲 🖕 ‼️ 🔴 🌻 🤯 💃 👊 🤬 🏃 😕 👁️ ⚡ ☕ 🍀 💦 ⭐ 🦋 🤨 🌺 😹 🤘 🌷 💝 💤 🤝 🐰 😓 💘 🍻 😟 😣 🧐 😠 🤠 😻 🌙 😛 🤙 🙊 🚀 ❌ ⚠️ 💡", ' ')) {
      int i = findEmo(toU16(e)); if (i >= 0) r[i] = 70;
    }
    return r;
  }();
  return v;
}
// Results are emoji indexes, or -(n+1) for free-text shortcut n.
inline std::vector<int> search(const std::string& raw, const std::vector<Alias>& al, const std::vector<int>& uses, const std::vector<char>& ok) {
  std::string q = lower(trim(raw));
  while (!q.empty() && q.front() == ':') q.erase(0, 1);
  while (!q.empty() && q.back() == ':') q.pop_back();
  auto toks = split(q, ' ');
  std::vector<std::pair<int, int>> r;
  if (toks.empty()) return {};
  std::vector<int> boost(EMO_N, 0);
  for (auto& c : common()) if (c.first == q && c.second >= 0) boost[c.second] = 2500;
  for (int a = 0; a < (int)al.size(); a++) {
    int b = al[a].word == q ? 5000 : SV(al[a].word).starts_with(q) ? 900 : 0;
    if (!b) continue;
    if (al[a].emo >= 0) boost[al[a].emo] = std::max(boost[al[a].emo], b);
    else r.push_back({b, -(a + 1)});
  }
  for (int i = 0; i < EMO_N; i++) {
    if (!ok[i]) continue;
    int s = score(EMO[i], q, toks);
    if (s || boost[i]) r.push_back({s + boost[i] + std::min(90, uses[i] * 15) + popular()[i], i});
  }
  std::stable_sort(r.begin(), r.end(), [](auto& a, auto& b) { return a.first > b.first; });
  std::vector<int> out; for (auto& p : r) out.push_back(p.second);
  return out;
}

struct Section { std::string title; int tab; std::vector<int> ids; float y = 0; };
struct Cell { int id; float x, y; int sec; };
struct Grid {
  std::vector<Section> secs; std::vector<Cell> cells; float height = 0;
  void build(int cols, float cell, float head) {
    cells.clear(); float y = 0;
    for (int s = 0; s < (int)secs.size(); s++) {
      secs[s].y = y; if (!secs[s].title.empty()) y += head;
      int n = (int)secs[s].ids.size();
      for (int i = 0; i < n; i++) cells.push_back({secs[s].ids[i], (i % cols) * cell, y + (i / cols) * cell, s});
      y += ((n + cols - 1) / cols) * cell + (secs[s].title.empty() ? 0 : 4);
    }
    height = y;
  }
  // Nearest cell one visual row up or down, keeping the column.
  int vertical(int cur, int dir) const {
    if (cur < 0 || cur >= (int)cells.size()) return cells.empty() ? -1 : 0;
    float y0 = cells[cur].y, x0 = cells[cur].x; int best = cur; float by = 0; bool have = false;
    for (int i = cur; i >= 0 && i < (int)cells.size(); i += dir) {
      if (cells[i].y == y0) continue;
      if (!have) { by = cells[i].y; have = true; best = i; }
      if (cells[i].y != by) break;
      if (std::abs(cells[i].x - x0) < std::abs(cells[best].x - x0)) best = i;
    }
    return best;
  }
};
