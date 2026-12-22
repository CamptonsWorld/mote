// Mote: a small frosted emoji picker for Windows.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#undef _WIN32_WINNT
#define _WIN32_WINNT 0x0A00
#include <windows.h>
#include <windowsx.h>
#include <initguid.h>
#include <d2d1_1.h>
#include <d3d11.h>
#include <dcomp.h>
#include <dwmapi.h>
#include <dwrite.h>
#include <dxgi1_2.h>
#include <oleacc.h>
#include <shellapi.h>
#include <shellscalingapi.h>
#include <shlobj.h>
#include <knownfolders.h>
#include <commctrl.h>
#include <atomic>
#include <cmath>
#include <thread>
#include "core.h"

template <class T> struct Com {
  T* p = nullptr;
  Com() = default;
  Com(const Com& o) : p(o.p) { if (p) p->AddRef(); }
  Com(Com&& o) noexcept : p(o.p) { o.p = nullptr; }
  Com& operator=(Com o) noexcept { std::swap(p, o.p); return *this; }
  ~Com() { reset(); }
  void reset() { if (p) { auto q = p; p = nullptr; q->Release(); } }
  T* operator->() const { return p; }
  T** put() { reset(); return &p; }
  explicit operator bool() const { return p; }
};
static const wchar_t* W(const U16& s) { return (const wchar_t*)s.c_str(); }
static std::wstring wide(SV s) { U16 u = toU16(s); return {(const wchar_t*)u.data(), u.size()}; }

// ---- Sizes, in 96-dpi units
constexpr float PAD = 12, CELL = 42, COLS = 8, WINW = PAD * 2 + CELL * COLS + 4, WINH = 440;
constexpr float SEARCH_Y = 12, SEARCH_H = 38, TABS_Y = 58, TABS_H = 32, GRID_Y = 98, FOOT_H = 46, GRID_H = WINH - GRID_Y - FOOT_H, HEAD = 28;
constexpr UINT WM_OPEN = WM_APP + 1, WM_TRAY = WM_APP + 2;
constexpr wchar_t CLS[] = L"MoteEmojiPicker", VERSION[] = L"1.1.0";

struct Hot { const wchar_t* name; UINT mod, vk; };
static const Hot HOTS[] = {{L"Alt + E", MOD_ALT, 'E'}, {L"Ctrl + Alt + E", MOD_CONTROL | MOD_ALT, 'E'}, {L"Ctrl + Shift + Space", MOD_CONTROL | MOD_SHIFT, VK_SPACE}, {L"Alt + ;", MOD_ALT, VK_OEM_1}, {L"None", 0, 0}};
constexpr int HOT_N = 5;
static const wchar_t* TONES[] = {L"Default skin tone", L"Light skin tone", L"Medium-light skin tone", L"Medium skin tone", L"Medium-dark skin tone", L"Dark skin tone"};

struct Settings { int hotkey = 0, tone = 0; bool mouse = true, startup = true; std::vector<int> favs, recent; std::vector<int> uses = std::vector<int>(EMO_N, 0); } S;
static std::vector<Alias> aliases;
static std::wstring dir;
static FILETIME aliasTime{};

static HWND hwnd, target;
static HINSTANCE inst;
static bool visible, busy, dark = true, glass, aliasMode, holdKey, dragBar;
static int aliasFor = -1, sel = -1, hover = -1;
static float dpi = 96, scroll = 0, scrollTo = 0, dragOff = 0;
static std::string query;
static std::vector<int> queue;
static std::vector<char> ok(EMO_N, 1);
static Grid grid;
static POINT lastMouse{-1, -1};
static UINT msgTaskbar, msgShow, msgQuit;
static std::atomic<bool> hookOn{true};
enum Hit { H_NONE, H_CELL, H_TAB, H_CLEAR, H_TONE, H_MORE, H_BAR };
static Hit hotPart = H_NONE; static int hotTab = -1;

// ---- Files
static std::string readFile(const std::wstring& p) {
  std::string s; HANDLE f = CreateFileW(p.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
  if (f == INVALID_HANDLE_VALUE) return s;
  char b[4096]; DWORD n; while (ReadFile(f, b, sizeof b, &n, nullptr) && n) s.append(b, n);
  CloseHandle(f); if (s.starts_with("\xEF\xBB\xBF")) s.erase(0, 3); return s;
}
static bool writeFile(const std::wstring& p, const std::string& s) {
  std::wstring t = p + L".tmp";
  HANDLE f = CreateFileW(t.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr);
  if (f == INVALID_HANDLE_VALUE) return false;
  DWORD n; bool good = WriteFile(f, s.data(), (DWORD)s.size(), &n, nullptr) && n == s.size(); CloseHandle(f);
  return good && MoveFileExW(t.c_str(), p.c_str(), MOVEFILE_REPLACE_EXISTING);
}
static void saveSettings() {
  auto list = [](const std::vector<int>& v) { std::string o; for (int i : v) { if (!o.empty()) o += '|'; o += toU8(EMO[i].s); } return o; };
  std::string u; for (int i = 0; i < EMO_N; i++) if (S.uses[i]) u += (u.empty() ? "" : "|") + toU8(EMO[i].s) + "," + std::to_string(S.uses[i]);
  writeFile(dir + L"\\settings.txt", "hotkey=" + std::to_string(S.hotkey) + "\ntone=" + std::to_string(S.tone) + "\nmouse=" + (S.mouse ? "1" : "0") + "\nstartup=" + (S.startup ? "1" : "0") + "\nfavorites=" + list(S.favs) + "\nrecent=" + list(S.recent) + "\nuses=" + u + "\n");
}
static bool loadSettings() {
  std::string t = readFile(dir + L"\\settings.txt"); if (t.empty()) return false;
  for (auto& l : split(t, '\n')) {
    size_t e = l.find('='); if (e == std::string::npos) continue;
    std::string k = trim(SV(l).substr(0, e)), v = trim(SV(l).substr(e + 1)); int n = atoi(v.c_str());
    auto list = [&] { std::vector<int> r; for (auto& x : split(v, '|')) { int i = findEmo(toU16(x)); if (i >= 0) r.push_back(i); } return r; };
    if (k == "hotkey") S.hotkey = std::clamp(n, 0, HOT_N - 1);
    else if (k == "tone") S.tone = std::clamp(n, 0, 5);
    else if (k == "mouse") S.mouse = n; else if (k == "startup") S.startup = n;
    else if (k == "favorites") S.favs = list(); else if (k == "recent") S.recent = list();
    else if (k == "uses") for (auto& x : split(v, '|')) { size_t c = x.rfind(','); if (c == std::string::npos) continue; int i = findEmo(toU16(SV(x).substr(0, c))); if (i >= 0) S.uses[i] = std::max(0, atoi(x.c_str() + c + 1)); }
  }
  return true;
}
static std::wstring aliasPath() { return dir + L"\\shortcuts.txt"; }
static void loadAliases() {
  WIN32_FILE_ATTRIBUTE_DATA a;
  if (!GetFileAttributesExW(aliasPath().c_str(), GetFileExInfoStandard, &a)) {
    writeFile(aliasPath(), "# One shortcut per line: word = emoji\r\n# More than one emoji, or plain text, works too.\r\n\r\nship = 🚀\r\n");
    if (!GetFileAttributesExW(aliasPath().c_str(), GetFileExInfoStandard, &a)) return;
  }
  if (!CompareFileTime(&a.ftLastWriteTime, &aliasTime)) return;
  aliasTime = a.ftLastWriteTime; aliases.clear();
  for (auto& l : split(readFile(aliasPath()), '\n')) {
    std::string t = trim(l); size_t e = t.find('='); if (t.empty() || t[0] == '#' || e == std::string::npos) continue;
    std::string w = lower(trim(SV(t).substr(0, e))), v = trim(SV(t).substr(e + 1));
    if (!w.empty() && !v.empty()) { U16 u = toU16(v); aliases.push_back({w, u, findEmo(u)}); }
  }
}
static void applyStartup() {
  HKEY k; if (RegCreateKeyW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Run", &k)) return;
  if (S.startup) { wchar_t p[1024]; GetModuleFileNameW(nullptr, p, 1024); std::wstring v = L"\"" + std::wstring(p) + L"\" --background"; RegSetValueExW(k, L"Mote", 0, REG_SZ, (BYTE*)v.c_str(), (DWORD)(v.size() + 1) * 2); }
  else RegDeleteValueW(k, L"Mote");
  RegCloseKey(k);
}
static bool readDark() {
  DWORD v = 1, n = sizeof v;
  RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize", L"AppsUseLightTheme", RRF_RT_REG_DWORD, nullptr, &v, &n);
  return !v;
}

// ---- Drawing
static Com<ID2D1Factory1> d2f; static Com<IDWriteFactory> dw;
static Com<IDWriteTextFormat> fUi, fSmall, fEmo, fTab, fBig, fIcon;
static Com<ID3D11Device> d3; static Com<IDXGISwapChain1> swap; static Com<ID2D1DeviceContext> dc; static Com<ID2D1Bitmap1> bmp;
static Com<IDCompositionDevice> comp; static Com<IDCompositionTarget> ctarget; static Com<IDCompositionVisual> visual;
static Com<ID2D1SolidColorBrush> br; static Com<IDWriteTextLayout> cache[EMO_N]; static int cacheTone = -1;
static UINT pxW, pxH;

static bool fontExists(const wchar_t* n) { Com<IDWriteFontCollection> c; UINT32 i; BOOL e = FALSE; if (SUCCEEDED(dw->GetSystemFontCollection(c.put()))) c->FindFamilyName(n, &i, &e); return e; }
static void initText() {
  D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, __uuidof(ID2D1Factory1), nullptr, (void**)d2f.put());
  DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory), (IUnknown**)dw.put());
  const wchar_t* ui = fontExists(L"Segoe UI Variable Text") ? L"Segoe UI Variable Text" : L"Segoe UI";
  auto mk = [](const wchar_t* f, float s, DWRITE_FONT_WEIGHT w, bool center) {
    Com<IDWriteTextFormat> t; dw->CreateTextFormat(f, nullptr, w, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, s, L"en-us", t.put());
    if (!t) return t;
    t->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER); t->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
    if (center) t->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
    else { DWRITE_TRIMMING tr{DWRITE_TRIMMING_GRANULARITY_CHARACTER, 0, 0}; Com<IDWriteInlineObject> el; dw->CreateEllipsisTrimmingSign(t.p, el.put()); t->SetTrimming(&tr, el.p); }
    return t; };
  fUi = mk(ui, 14, DWRITE_FONT_WEIGHT_NORMAL, false); fSmall = mk(ui, 12, DWRITE_FONT_WEIGHT_NORMAL, false);
  fEmo = mk(L"Segoe UI Emoji", 25, DWRITE_FONT_WEIGHT_NORMAL, true); fTab = mk(L"Segoe UI Emoji", 15, DWRITE_FONT_WEIGHT_NORMAL, true);
  fBig = mk(L"Segoe UI Emoji", 20, DWRITE_FONT_WEIGHT_NORMAL, true);
  fIcon = mk(fontExists(L"Segoe Fluent Icons") ? L"Segoe Fluent Icons" : L"Segoe MDL2 Assets", 14, DWRITE_FONT_WEIGHT_NORMAL, true);
}
static Com<IDWriteTextLayout> layoutOf(const U16& s, IDWriteTextFormat* f, float w, float h) {
  Com<IDWriteTextLayout> l; dw->CreateTextLayout(W(s), (UINT32)s.size(), f, w, h, l.put()); return l;
}
// Hide emoji this PC's font cannot draw as a single picture. Country flags stay: Windows shows them as letters.
static void findSupported() {
  Com<IDWriteFontCollection> c; Com<IDWriteFontFamily> fam; Com<IDWriteFont> font; UINT32 i; BOOL e = FALSE;
  if (FAILED(dw->GetSystemFontCollection(c.put())) || FAILED(c->FindFamilyName(L"Segoe UI Emoji", &i, &e)) || !e) return;
  c->GetFontFamily(i, fam.put()); fam->GetFirstMatchingFont(DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STRETCH_NORMAL, DWRITE_FONT_STYLE_NORMAL, font.put());
  if (!font) return;
  auto width = [](const char16_t* s) { auto l = layoutOf(s, fEmo.p, 500, 50); DWRITE_TEXT_METRICS m{}; if (l) l->GetMetrics(&m); return m.width; };
  float ref = width(u"\U0001F600"); if (ref <= 0) return;
  for (int k = 0; k < EMO_N; k++) {
    const char16_t* s = EMO[k].s; UINT32 cp = s[0];
    if (cp >= 0xD800 && cp < 0xDC00) cp = 0x10000 + ((cp - 0xD800) << 10) + (s[1] - 0xDC00);
    if (cp >= 0x1F1E6 && cp <= 0x1F1FF) continue;
    BOOL has = FALSE; font->HasCharacter(cp, &has);
    ok[k] = has && (U16(s).find(u'\x200D') == U16::npos || width(s) < ref * 1.5f);
  }
}
static void dropDevice() { br.reset(); bmp.reset(); dc.reset(); visual.reset(); ctarget.reset(); comp.reset(); swap.reset(); d3.reset(); }
static bool targetBitmap() {
  Com<IDXGISurface> s; if (FAILED(swap->GetBuffer(0, __uuidof(IDXGISurface), (void**)s.put()))) return false;
  D2D1_BITMAP_PROPERTIES1 p{{DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED}, 96, 96, D2D1_BITMAP_OPTIONS(D2D1_BITMAP_OPTIONS_TARGET | D2D1_BITMAP_OPTIONS_CANNOT_DRAW), nullptr};
  if (FAILED(dc->CreateBitmapFromDxgiSurface(s.p, &p, bmp.put()))) return false;
  dc->SetTarget(bmp.p); return true;
}
static bool ensureDevice() {
  UINT w = (UINT)lroundf(WINW * dpi / 96), h = (UINT)lroundf(WINH * dpi / 96);
  if (dc && w == pxW && h == pxH) return true;
  if (dc) {
    dc->SetTarget(nullptr); bmp.reset(); pxW = w; pxH = h;
    if (SUCCEEDED(swap->ResizeBuffers(0, w, h, DXGI_FORMAT_UNKNOWN, 0)) && targetBitmap()) return true;
    dropDevice();
  }
  pxW = w; pxH = h;
  HRESULT hr = E_FAIL;
  for (auto t : {D3D_DRIVER_TYPE_HARDWARE, D3D_DRIVER_TYPE_WARP}) if (SUCCEEDED(hr = D3D11CreateDevice(nullptr, t, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT, nullptr, 0, D3D11_SDK_VERSION, d3.put(), nullptr, nullptr))) break;
  if (FAILED(hr)) return false;
  Com<IDXGIDevice> dx; Com<IDXGIAdapter> ad; Com<IDXGIFactory2> fa; Com<ID2D1Device> dd;
  if (FAILED(d3->QueryInterface(__uuidof(IDXGIDevice), (void**)dx.put())) || FAILED(dx->GetAdapter(ad.put())) || FAILED(ad->GetParent(__uuidof(IDXGIFactory2), (void**)fa.put()))) { dropDevice(); return false; }
  DXGI_SWAP_CHAIN_DESC1 sd{}; sd.Width = w; sd.Height = h; sd.Format = DXGI_FORMAT_B8G8R8A8_UNORM; sd.SampleDesc.Count = 1; sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
  sd.BufferCount = 2; sd.Scaling = DXGI_SCALING_STRETCH; sd.SwapEffect = DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL; sd.AlphaMode = DXGI_ALPHA_MODE_PREMULTIPLIED;
  if (FAILED(fa->CreateSwapChainForComposition(d3.p, &sd, nullptr, swap.put())) || FAILED(d2f->CreateDevice(dx.p, dd.put())) || FAILED(dd->CreateDeviceContext(D2D1_DEVICE_CONTEXT_OPTIONS_NONE, dc.put())) || !targetBitmap() ||
      FAILED(DCompositionCreateDevice(dx.p, __uuidof(IDCompositionDevice), (void**)comp.put())) || FAILED(comp->CreateTargetForHwnd(hwnd, TRUE, ctarget.put())) || FAILED(comp->CreateVisual(visual.put()))) { dropDevice(); return false; }
  visual->SetContent(swap.p); ctarget->SetRoot(visual.p); comp->Commit();
  D2D1_COLOR_F c{1, 1, 1, 1}; dc->CreateSolidColorBrush(c, br.put()); return (bool)br;
}
static ID2D1SolidColorBrush* ink(float a) { float v = dark ? 1.f : 0.f; br->SetColor(D2D1_COLOR_F{v, v, v, a}); return br.p; }
constexpr float A_TEXT = 0.92f, A_MUTED = 0.62f;
static void box(D2D1_RECT_F r, float rad, float fill, float line = 0) {
  if (fill > 0) { D2D1_ROUNDED_RECT q{r, rad, rad}; dc->FillRoundedRectangle(&q, ink(fill)); }
  if (line > 0) { D2D1_ROUNDED_RECT q{{r.left + .5f, r.top + .5f, r.right - .5f, r.bottom - .5f}, rad, rad}; dc->DrawRoundedRectangle(&q, ink(line), 1); }
}
static void text(const std::wstring& s, IDWriteTextFormat* f, D2D1_RECT_F r, float a, bool color = false) {
  dc->DrawText(s.c_str(), (UINT32)s.size(), f, &r, ink(a), D2D1_DRAW_TEXT_OPTIONS(D2D1_DRAW_TEXT_OPTIONS_CLIP | (color ? D2D1_DRAW_TEXT_OPTIONS_ENABLE_COLOR_FONT : 0)), DWRITE_MEASURING_MODE_NATURAL);
}
static float textW(const std::wstring& s, IDWriteTextFormat* f) { Com<IDWriteTextLayout> l; dw->CreateTextLayout(s.c_str(), (UINT32)s.size(), f, 4000, 40, l.put()); DWRITE_TEXT_METRICS m{}; if (l) l->GetMetrics(&m); return m.widthIncludingTrailingWhitespace; }
static U16 textOf(int id) { return id >= 0 ? withTone(id, S.tone) : aliases[-id - 1].text; }
static std::wstring wtext(int id) { U16 t = textOf(id); return {(const wchar_t*)t.data(), t.size()}; }

struct Tab { const wchar_t* icon; int tab; };
static const Tab TABS[] = {{L"\U0001F552", -1}, {L"\U0001F600", 0}, {L"\U0001F44B", 1}, {L"\U0001F43B", 3}, {L"\U0001F354", 4}, {L"\u2708", 5}, {L"\u26BD", 6}, {L"\U0001F4A1", 7}, {L"\u2764", 8}, {L"\U0001F3F4", 9}};
constexpr int TAB_N = 10; constexpr float TABW = (CELL * COLS) / TAB_N;
static float maxScroll() { return std::max(0.f, grid.height - GRID_H + 6); }
static int activeTab() {
  if (!query.empty() || aliasMode) return -9; int t = -9;
  for (auto& s : grid.secs) if (s.y <= scroll + 8 || t == -9) t = s.tab;
  return t;
}
static bool barRect(D2D1_RECT_F& r) {
  float m = maxScroll(); if (m <= 0) return false;
  float h = std::max(28.f, GRID_H * GRID_H / (grid.height + 6)), y = GRID_Y + (GRID_H - h) * std::clamp(scroll / m, 0.f, 1.f);
  r = {WINW - 9, y, WINW - 5, y + h}; return true;
}
static D2D1_RECT_F toneRect() { return {WINW - 80, WINH - FOOT_H + 7, WINW - 46, WINH - 7}; }
static D2D1_RECT_F moreRect() { return {WINW - 44, WINH - FOOT_H + 7, WINW - 10, WINH - 7}; }

static void render() {
  if (!ensureDevice()) return;
  if (cacheTone != S.tone) { for (auto& c : cache) c.reset(); cacheTone = S.tone; }
  dc->BeginDraw(); dc->SetTransform(D2D1_MATRIX_3X2_F{1, 0, 0, 1, 0, 0}); dc->SetDpi(dpi, dpi); dc->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
  float ta = glass ? (dark ? .60f : .66f) : 1;
  D2D1_COLOR_F tint = dark ? D2D1_COLOR_F{.098f, .102f, .114f, ta} : D2D1_COLOR_F{.957f, .957f, .965f, ta}; dc->Clear(&tint);

  // Search field
  D2D1_RECT_F sr{PAD, SEARCH_Y, WINW - PAD, SEARCH_Y + SEARCH_H}; box(sr, 9, dark ? .07f : .05f, dark ? .09f : .08f);
  text(aliasMode ? L"\uE70F" : L"\uE721", fIcon.p, {PAD + 4, sr.top, PAD + 34, sr.bottom}, A_MUTED);
  float tx = PAD + 38, tr = sr.right - 34; std::wstring q = wide(query);
  float qw = q.empty() ? 0 : textW(q, fUi.p), shift = std::max(0.f, qw - (tr - tx - 4));
  D2D1_RECT_F clip{tx, sr.top, tr, sr.bottom}; dc->PushAxisAlignedClip(&clip, D2D1_ANTIALIAS_MODE_ALIASED);
  if (q.empty()) text(aliasMode ? L"Shortcut word for " + wtext(aliasFor) + L", then Enter" : L"Search emoji", fUi.p, {tx + 3, sr.top, tr, sr.bottom}, A_MUTED, true);
  else text(q, fUi.p, {tx - shift, sr.top, tx - shift + qw + 20, sr.bottom}, A_TEXT);
  D2D1_RECT_F caret{tx - shift + qw + 1, sr.top + 10, tx - shift + qw + 2.2f, sr.bottom - 10}; dc->FillRectangle(&caret, ink(.85f));
  dc->PopAxisAlignedClip();
  if (!query.empty() || aliasMode) { D2D1_RECT_F c{sr.right - 33, sr.top + 5, sr.right - 5, sr.bottom - 5}; if (hotPart == H_CLEAR) box(c, 7, .09f); text(L"\uE711", fIcon.p, c, A_MUTED); }

  // Category tabs
  int at = activeTab();
  for (int i = 0; i < TAB_N; i++) {
    bool there = false; for (auto& s : grid.secs) there |= s.tab == TABS[i].tab;
    if (!query.empty() || aliasMode) there = true;
    D2D1_RECT_F r{PAD + i * TABW + 1, TABS_Y, PAD + (i + 1) * TABW - 1, TABS_Y + TABS_H};
    if (at == TABS[i].tab) box(r, 8, .13f); else if (hotTab == i && there) box(r, 8, .07f);
    text(TABS[i].icon, fTab.p, r, !there ? .25f : at == TABS[i].tab ? A_TEXT : A_MUTED);
  }

  // Grid
  D2D1_RECT_F gc{0, GRID_Y, WINW, GRID_Y + GRID_H}; dc->PushAxisAlignedClip(&gc, D2D1_ANTIALIAS_MODE_ALIASED);
  for (auto& s : grid.secs) { float y = GRID_Y + s.y - scroll; if (!s.title.empty() && y > GRID_Y - HEAD && y < GRID_Y + GRID_H) text(wide(s.title), fSmall.p, {PAD + 8, y, WINW - 20, y + HEAD - 2}, A_MUTED); }
  for (int i = 0; i < (int)grid.cells.size(); i++) {
    auto& c = grid.cells[i]; float x = PAD + c.x, y = GRID_Y + c.y - scroll; if (y < GRID_Y - CELL || y > GRID_Y + GRID_H) continue;
    if (i == sel) box({x + 1, y + 1, x + CELL - 1, y + CELL - 1}, 9, dark ? .15f : .11f, dark ? .12f : .10f);
    if (c.id < 0) { text(wtext(c.id), fTab.p, {x + 3, y, x + CELL - 3, y + CELL}, 1, true); continue; }
    auto& l = cache[c.id]; if (!l) l = layoutOf(textOf(c.id), fEmo.p, CELL, CELL);
    if (l) dc->DrawTextLayout({x, y}, l.p, ink(A_TEXT), D2D1_DRAW_TEXT_OPTIONS_ENABLE_COLOR_FONT);
  }
  if (grid.cells.empty()) text(L"No emoji match that word", fUi.p, {PAD + 8, GRID_Y + 6, WINW - PAD, GRID_Y + 36}, A_MUTED);
  D2D1_RECT_F b; if (barRect(b)) box(b, 2, dragBar || hotPart == H_BAR ? .40f : .20f);
  dc->PopAxisAlignedClip();

  // Footer
  float fy = WINH - FOOT_H; D2D1_RECT_F ln{0, fy, WINW, fy + 1}; dc->FillRectangle(&ln, ink(.08f));
  D2D1_RECT_F ft{PAD + 40, fy, WINW - 84, WINH};
  if (!queue.empty()) {
    std::wstring s; for (int id : queue) s += wtext(id);
    float w = textW(s, fBig.p), room = 150; D2D1_RECT_F qc{PAD + 4, fy, PAD + 4 + std::min(w + 4, room), WINH};
    dc->PushAxisAlignedClip(&qc, D2D1_ANTIALIAS_MODE_ALIASED); D2D1_RECT_F qr{qc.right - w - 2, fy, qc.right, WINH}; text(s, fBig.p, qr, 1, true); dc->PopAxisAlignedClip();
    text(L"Enter to insert", fSmall.p, {qc.right + 8, fy, WINW - 84, WINH}, A_MUTED);
  } else if (hotPart == H_TONE) { text(TONES[S.tone], fSmall.p, {PAD + 8, fy, WINW - 84, WINH}, A_MUTED);
  } else if (sel >= 0 && sel < (int)grid.cells.size()) {
    int id = grid.cells[sel].id; std::wstring name = id >= 0 ? wide(EMO[id].label) : wide(aliases[-id - 1].word);
    if (id >= 0) text(wtext(id), fBig.p, {PAD + 2, fy, PAD + 36, WINH}, 1, true); else ft.left = PAD + 8;
    text(name, fSmall.p, ft, A_TEXT);
  }
  if (hotPart == H_TONE) box(toneRect(), 8, .09f);
  if (hotPart == H_MORE) box(moreRect(), 8, .09f);
  static const int hand = findEmo(u"\u270B"); U16 h = withTone(hand, S.tone); text({(const wchar_t*)h.data(), h.size()}, fTab.p, toneRect(), 1, true);
  text(L"\uE712", fIcon.p, moreRect(), A_MUTED);

  HRESULT hr = dc->EndDraw(); if (SUCCEEDED(hr)) hr = swap->Present(1, 0);
  if (FAILED(hr)) { dropDevice(); return; }
  float d = scrollTo - scroll;
  if (std::fabs(d) > .4f) { scroll += d * .3f; InvalidateRect(hwnd, nullptr, FALSE); } else if (d != 0) { scroll = scrollTo; InvalidateRect(hwnd, nullptr, FALSE); }
}
static void redraw() { if (visible) InvalidateRect(hwnd, nullptr, FALSE); }

// ---- Content
static void rebuild(bool keep = false) {
  int old = keep && sel >= 0 && sel < (int)grid.cells.size() ? sel : 0; float os = scrollTo;
  grid.secs.clear();
  if (!query.empty() && !aliasMode) grid.secs.push_back({"", -9, search(query, aliases, S.uses, ok)});
  else {
    if (!S.favs.empty()) grid.secs.push_back({"Favorites", -1, S.favs});
    std::vector<int> r; for (int i : S.recent) if (r.size() < 16 && std::find(S.favs.begin(), S.favs.end(), i) == S.favs.end()) r.push_back(i);
    if (!r.empty()) grid.secs.push_back({"Recent", -1, r});
    static const std::pair<int, const char*> G[] = {{0, "Smileys"}, {1, "People"}, {3, "Animals and nature"}, {4, "Food and drink"}, {5, "Travel and places"}, {6, "Activities"}, {7, "Objects"}, {8, "Symbols"}, {9, "Flags"}};
    for (auto& g : G) { Section s{g.second, g.first, {}}; for (int i = 0; i < EMO_N; i++) if (EMO[i].group == g.first && ok[i]) s.ids.push_back(i); if (!s.ids.empty()) grid.secs.push_back(s); }
  }
  if (grid.secs.size() == 1 && grid.secs[0].ids.empty()) grid.secs.clear();
  grid.build((int)COLS, CELL, HEAD);
  sel = grid.cells.empty() ? -1 : std::min(old, (int)grid.cells.size() - 1); hover = -1;
  if (keep) { scrollTo = std::min(os, maxScroll()); scroll = std::min(scroll, maxScroll()); } else scroll = scrollTo = 0;
  redraw();
}
static void scrollBy(float to) {
  scrollTo = std::clamp(to, 0.f, maxScroll()); BOOL an = TRUE; SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &an, 0); if (!an) scroll = scrollTo; redraw();
}
static void reveal() {
  if (sel < 0) return; auto& c = grid.cells[sel]; float top = c.y - (grid.secs[c.sec].title.empty() ? 0 : (c.y - grid.secs[c.sec].y <= HEAD ? HEAD : 0));
  if (top < scrollTo) scrollBy(top); else if (c.y + CELL > scrollTo + GRID_H) scrollBy(c.y + CELL - GRID_H + 4); redraw();
}
static void toClipboard(const U16& t) {
  if (!OpenClipboard(hwnd)) return; EmptyClipboard();
  HGLOBAL m = GlobalAlloc(GMEM_MOVEABLE, (t.size() + 1) * 2); if (m) { memcpy(GlobalLock(m), t.c_str(), (t.size() + 1) * 2); GlobalUnlock(m); if (!SetClipboardData(CF_UNICODETEXT, m)) GlobalFree(m); }
  CloseClipboard();
}

// ---- Tray
static void tray(DWORD op, const wchar_t* note = nullptr) {
  NOTIFYICONDATAW n{}; n.cbSize = sizeof n; n.hWnd = hwnd; n.uID = 1; n.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP; n.uCallbackMessage = WM_TRAY;
  n.hIcon = (HICON)LoadImageW(inst, MAKEINTRESOURCEW(1), IMAGE_ICON, GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), LR_SHARED);
  std::wstring tip = L"Mote emoji picker"; if (HOTS[S.hotkey].vk) tip += L" (" + std::wstring(HOTS[S.hotkey].name) + L")"; lstrcpynW(n.szTip, tip.c_str(), 128);
  if (note) { n.uFlags |= NIF_INFO; lstrcpynW(n.szInfoTitle, L"Mote", 64); lstrcpynW(n.szInfo, note, 256); n.dwInfoFlags = NIIF_NONE; }
  Shell_NotifyIconW(op, &n);
}
static bool setHotkey(int i) {
  UnregisterHotKey(hwnd, 1); S.hotkey = i;
  return !HOTS[i].vk || RegisterHotKey(hwnd, 1, HOTS[i].mod | MOD_NOREPEAT, HOTS[i].vk);
}

// ---- Inserting
static bool elevated(DWORD pid) {
  HANDLE p = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid), t; if (!p) return false; bool r = false;
  if (OpenProcessToken(p, TOKEN_QUERY, &t)) { TOKEN_ELEVATION e{}; DWORD n; if (GetTokenInformation(t, TokenElevation, &e, sizeof e, &n)) r = e.TokenIsElevated; CloseHandle(t); }
  CloseHandle(p); return r;
}
static bool isShell(HWND h) {
  wchar_t c[64] = L""; GetClassNameW(h, c, 64); for (auto s : {L"Progman", L"WorkerW", L"Shell_TrayWnd", L"Shell_SecondaryTrayWnd"}) if (!lstrcmpW(c, s)) return true; return false;
}
static void hide() { if (!visible) return; visible = false; ShowWindow(hwnd, SW_HIDE); queue.clear(); aliasMode = false; if (GetCapture() == hwnd) ReleaseCapture(); dragBar = false; }
static void insert(std::vector<int> ids) {
  if (ids.empty()) return;
  U16 t; for (int id : ids) {
    t += textOf(id); int e = id >= 0 ? id : aliases[-id - 1].emo; if (e < 0) continue;
    S.uses[e]++; S.recent.erase(std::remove(S.recent.begin(), S.recent.end(), e), S.recent.end()); S.recent.insert(S.recent.begin(), e); if (S.recent.size() > 32) S.recent.resize(32);
  }
  saveSettings();
  HWND to = target; DWORD pid = 0, me = 0; if (to) GetWindowThreadProcessId(to, &pid);
  bool usable = to && IsWindow(to) && !isShell(to);
  bool blocked = usable && elevated(pid) && !elevated(GetCurrentProcessId());
  busy = true; if (usable) SetForegroundWindow(to); hide(); busy = false;
  if (usable && !blocked) { for (int i = 0; i < 60 && GetForegroundWindow() != to; i++) Sleep(5); GetWindowThreadProcessId(GetForegroundWindow(), &me); blocked = me != pid; }
  if (!usable || blocked) { toClipboard(t); tray(NIM_MODIFY, L"Copied. This app does not accept typed emoji, so press Ctrl + V to paste."); return; }
  Sleep(40);
  std::vector<INPUT> in;
  for (WORD k : {VK_LSHIFT, VK_RSHIFT, VK_LCONTROL, VK_RCONTROL, VK_LMENU, VK_RMENU}) if (GetAsyncKeyState(k) & 0x8000) { INPUT i{}; i.type = INPUT_KEYBOARD; i.ki.wVk = k; i.ki.dwFlags = KEYEVENTF_KEYUP; in.push_back(i); }
  for (char16_t c : t) for (DWORD up : {0ul, (DWORD)KEYEVENTF_KEYUP}) { INPUT i{}; i.type = INPUT_KEYBOARD; i.ki.wScan = c; i.ki.dwFlags = KEYEVENTF_UNICODE | up; in.push_back(i); }
  SendInput((UINT)in.size(), in.data(), sizeof(INPUT));
}
static void choose(int cell, bool add) {
  if (cell < 0 || cell >= (int)grid.cells.size()) return; int id = grid.cells[cell].id;
  if (add) { queue.push_back(id); redraw(); return; }
  auto v = queue; v.push_back(id); insert(v);
}

// ---- Opening
static void applyTheme() {
  dark = readDark(); BOOL d = dark; DwmSetWindowAttribute(hwnd, 20, &d, sizeof d);
  int bd = 3; glass = SUCCEEDED(DwmSetWindowAttribute(hwnd, 38, &bd, sizeof bd));  // acrylic, Windows 11 22H2 and later
  int corner = 2; DwmSetWindowAttribute(hwnd, 33, &corner, sizeof corner);
  COLORREF line = dark ? RGB(70, 72, 78) : RGB(205, 206, 211); DwmSetWindowAttribute(hwnd, 34, &line, sizeof line);
  MARGINS m{-1, -1, -1, -1}; DwmExtendFrameIntoClientArea(hwnd, &m);
}
static bool caretRect(HWND fg, RECT& r) {
  GUITHREADINFO g{}; g.cbSize = sizeof g; if (!fg || IsHungAppWindow(fg) || !GetGUIThreadInfo(GetWindowThreadProcessId(fg, nullptr), &g)) return false;
  if (g.hwndCaret && g.rcCaret.bottom > g.rcCaret.top) { r = g.rcCaret; MapWindowPoints(g.hwndCaret, nullptr, (POINT*)&r, 2); return true; }
  Com<IAccessible> a; if (!g.hwndFocus || FAILED(AccessibleObjectFromWindow(g.hwndFocus, OBJID_CARET, IID_IAccessible, (void**)a.put())) || !a) return false;
  VARIANT v; v.vt = VT_I4; v.lVal = CHILDID_SELF; LONG x = 0, y = 0, w = 0, h = 0; if (FAILED(a->accLocation(&x, &y, &w, &h, v)) || h <= 0 || h > 400) return false;
  RECT o{}, k; GetWindowRect(fg, &o); r = {x, y, x + std::max(w, 1L), y + h}; return IntersectRect(&k, &o, &r);
}
static void openAt(bool mouse, POINT pt) {
  HWND fg = GetForegroundWindow(); if (fg == hwnd) fg = target; target = fg;
  if (mouse) { HWND u = GetAncestor(WindowFromPoint(pt), GA_ROOT); if (u && u != hwnd && !isShell(u)) target = u; }
  RECT a{pt.x, pt.y, pt.x, pt.y}; if (!mouse && !caretRect(fg, a)) { GetCursorPos(&pt); a = {pt.x, pt.y, pt.x, pt.y}; }
  POINT an{a.left, a.bottom}; HMONITOR mon = MonitorFromPoint(an, MONITOR_DEFAULTTONEAREST); MONITORINFO mi{}; mi.cbSize = sizeof mi; GetMonitorInfoW(mon, &mi);
  UINT dx = 96, dy = 96; GetDpiForMonitor(mon, MDT_EFFECTIVE_DPI, &dx, &dy); dpi = (float)dx;
  int w = (int)lroundf(WINW * dpi / 96), h = (int)lroundf(WINH * dpi / 96), gap = (int)(8 * dpi / 96); RECT k = mi.rcWork;
  int x = a.left + (mouse ? gap : 0), y = a.bottom + gap; if (y + h > k.bottom - gap) y = a.top - gap - h; 
  x = std::clamp<int>(x, k.left + gap, std::max<int>(k.left + gap, k.right - w - gap)); y = std::clamp<int>(y, k.top + gap, std::max<int>(k.top + gap, k.bottom - h - gap));
  loadAliases(); applyTheme(); query.clear(); queue.clear(); aliasMode = false; hotPart = H_NONE; hotTab = -1; GetCursorPos(&lastMouse); rebuild();
  SetWindowPos(hwnd, HWND_TOPMOST, x, y, w, h, SWP_NOACTIVATE | SWP_FRAMECHANGED); render();
  busy = true; visible = true; ShowWindow(hwnd, SW_SHOWNA);
  INPUT nudge{}; nudge.type = INPUT_MOUSE; SendInput(1, &nudge, sizeof nudge);  // lets a background app take focus
  if (!SetForegroundWindow(hwnd) || GetForegroundWindow() != hwnd) {
    DWORD ft = GetWindowThreadProcessId(GetForegroundWindow(), nullptr), mt = GetCurrentThreadId(); AttachThreadInput(mt, ft, TRUE); SetForegroundWindow(hwnd); BringWindowToTop(hwnd); AttachThreadInput(mt, ft, FALSE);
  }
  SetFocus(hwnd); busy = false; redraw();
}

// ---- Menus
static void appMenu(POINT p) {
  HMENU m = CreatePopupMenu(), hk = CreatePopupMenu();
  for (int i = 0; i < HOT_N; i++) AppendMenuW(hk, MF_STRING | (i == S.hotkey ? MF_CHECKED : 0), 100 + i, HOTS[i].name);
  if (!visible) { AppendMenuW(m, MF_STRING, 1, L"Open emoji picker"); AppendMenuW(m, MF_SEPARATOR, 0, nullptr); }
  AppendMenuW(m, MF_POPUP, (UINT_PTR)hk, L"Keyboard shortcut");
  AppendMenuW(m, MF_STRING | (S.mouse ? MF_CHECKED : 0), 2, L"Open with Ctrl + right-click");
  AppendMenuW(m, MF_STRING | (S.startup ? MF_CHECKED : 0), 3, L"Start with Windows");
  AppendMenuW(m, MF_STRING, 4, L"Edit shortcut words"); if (!S.recent.empty()) AppendMenuW(m, MF_STRING, 5, L"Clear recent emoji");
  AppendMenuW(m, MF_SEPARATOR, 0, nullptr); AppendMenuW(m, MF_STRING, 9, L"Quit Mote");
  if (!visible) SetForegroundWindow(hwnd);
  int c = TrackPopupMenu(m, TPM_RETURNCMD | TPM_NONOTIFY | TPM_RIGHTBUTTON, p.x, p.y, 0, hwnd, nullptr); DestroyMenu(m); PostMessageW(hwnd, WM_NULL, 0, 0);
  if (c == 1) { POINT q; GetCursorPos(&q); openAt(false, q); }
  else if (c == 2) { S.mouse = !S.mouse; hookOn = S.mouse; saveSettings(); }
  else if (c == 3) { S.startup = !S.startup; applyStartup(); saveSettings(); }
  else if (c == 4) { hide(); loadAliases(); ShellExecuteW(nullptr, L"open", L"notepad.exe", (L"\"" + aliasPath() + L"\"").c_str(), nullptr, SW_SHOWNORMAL); }
  else if (c == 5) { S.recent.clear(); std::fill(S.uses.begin(), S.uses.end(), 0); saveSettings(); rebuild(); }
  else if (c == 9) DestroyWindow(hwnd);
  else if (c >= 100) { int old = S.hotkey; if (!setHotkey(c - 100)) { setHotkey(old); tray(NIM_MODIFY, L"Another app already uses that shortcut, so the old one was kept."); } else tray(NIM_MODIFY); saveSettings(); }
}
static void cellMenu(int cell, POINT p) {
  int id = grid.cells[cell].id; sel = cell; redraw(); int e = id >= 0 ? id : -1; auto f = std::find(S.favs.begin(), S.favs.end(), e); bool fav = f != S.favs.end();
  HMENU m = CreatePopupMenu(); if (e >= 0) { AppendMenuW(m, MF_STRING, 1, fav ? L"Remove from favorites" : L"Add to favorites"); AppendMenuW(m, MF_STRING, 2, L"Add shortcut word"); }
  AppendMenuW(m, MF_STRING, 3, L"Copy");
  int c = TrackPopupMenu(m, TPM_RETURNCMD | TPM_NONOTIFY | TPM_RIGHTBUTTON, p.x, p.y, 0, hwnd, nullptr); DestroyMenu(m);
  if (c == 1) { if (fav) S.favs.erase(f); else S.favs.push_back(e); saveSettings(); rebuild(true); }
  else if (c == 2) { aliasFor = e; aliasMode = true; query.clear(); rebuild(); }
  else if (c == 3) { toClipboard(textOf(id)); hide(); }
}
static void saveAlias() {
  std::string w = lower(trim(query)); w.erase(std::remove(w.begin(), w.end(), '='), w.end()); while (!w.empty() && w[0] == '#') w.erase(0, 1);
  if (w.empty()) return; std::string t = readFile(aliasPath()); if (!t.empty() && t.back() != '\n') t += "\r\n";
  writeFile(aliasPath(), t + w + " = " + toU8(EMO[aliasFor].s) + "\r\n"); aliasTime = {}; loadAliases(); aliasMode = false; query = w; rebuild();
}

// ---- Input
static Hit hitTest(float x, float y, int& i) {
  i = -1; auto in = [&](D2D1_RECT_F r) { return x >= r.left && x < r.right && y >= r.top && y < r.bottom; };
  if ((!query.empty() || aliasMode) && in({WINW - PAD - 36, SEARCH_Y, WINW - PAD, SEARCH_Y + SEARCH_H})) return H_CLEAR;
  if (in(toneRect())) return H_TONE; if (in(moreRect())) return H_MORE;
  if (y >= TABS_Y && y < TABS_Y + TABS_H && x >= PAD) { i = (int)((x - PAD) / TABW); if (i < TAB_N) return H_TAB; }
  if (y >= GRID_Y && y < GRID_Y + GRID_H) {
    if (x >= WINW - 12) return H_BAR;
    float gx = x - PAD, gy = y - GRID_Y + scroll; for (int k = 0; k < (int)grid.cells.size(); k++) { auto& c = grid.cells[k]; if (gx >= c.x && gx < c.x + CELL && gy >= c.y && gy < c.y + CELL) { i = k; return H_CELL; } }
  }
  return H_NONE;
}
static void goTab(int i) {
  if (!query.empty() || aliasMode) { query.clear(); aliasMode = false; rebuild(); }
  for (auto& s : grid.secs) if (s.tab == TABS[i].tab) { for (int k = 0; k < (int)grid.cells.size(); k++) if (&grid.secs[grid.cells[k].sec] == &s) { sel = k; break; } scrollBy(s.y); return; }
}
static void onKey(WPARAM k, bool shift, bool ctrl) {
  int n = (int)grid.cells.size(), was = sel;
  switch (k) {
    case VK_ESCAPE: if (aliasMode || !query.empty()) { aliasMode = false; query.clear(); rebuild(); } else { HWND t = target; busy = true; if (t && IsWindow(t)) SetForegroundWindow(t); hide(); busy = false; } return;
    case VK_RETURN: if (aliasMode) { saveAlias(); return; } if (shift) { choose(sel, true); return; } if (!queue.empty() && query.empty()) { insert(queue); return; } choose(sel, false); return;
    case VK_LEFT: sel--; break; case VK_RIGHT: sel++; break;
    case VK_UP: sel = grid.vertical(sel, -1); break; case VK_DOWN: sel = grid.vertical(sel, 1); break;
    case VK_PRIOR: for (int i = 0; i < 6; i++) sel = grid.vertical(sel, -1); break; case VK_NEXT: for (int i = 0; i < 6; i++) sel = grid.vertical(sel, 1); break;
    case VK_HOME: sel = 0; break; case VK_END: sel = n - 1; break;
    case VK_TAB: { int c = 0, t = activeTab(); for (int i = 0; i < TAB_N; i++) if (TABS[i].tab == t) c = i;
      for (int s = 1; s <= TAB_N; s++) { int i = (c + (shift ? TAB_N - s : s)) % TAB_N; for (auto& q : grid.secs) if (q.tab == TABS[i].tab) { goTab(i); return; } } return; }
    default: return;
  }
  if (n) { sel = std::clamp(sel, 0, n - 1); if (sel != was) reveal(); }
}
static void onChar(wchar_t c) {
  static wchar_t hi = 0;
  if (c == 3) { if (sel >= 0 && !aliasMode) { toClipboard(textOf(grid.cells[sel].id)); hide(); } return; }
  U16 q = toU16(query);
  if (c == 8) { if (q.empty()) { if (!queue.empty()) { queue.pop_back(); redraw(); } return; } bool lo = q.back() >= 0xDC00 && q.back() < 0xE000; q.pop_back(); if (lo && !q.empty()) q.pop_back(); }
  else if (c == 0x7F) { while (!q.empty() && q.back() == ' ') q.pop_back(); while (!q.empty() && q.back() != ' ') q.pop_back(); }
  else if (c == 0x16) { if (OpenClipboard(hwnd)) { if (HANDLE h = GetClipboardData(CF_UNICODETEXT)) { auto p = (const wchar_t*)GlobalLock(h); for (int i = 0; p && p[i] >= 32 && i < 60; i++) q += (char16_t)p[i]; GlobalUnlock(h); } CloseClipboard(); } }
  else if (c < 32) return;
  else if (c >= 0xD800 && c < 0xDC00) { hi = c; return; }
  else { if (c == ' ' && q.empty()) return; if (c >= 0xDC00 && c < 0xE000) q += (char16_t)hi; if (q.size() < 80) q += (char16_t)c; }
  query = toU8(q); if (aliasMode) redraw(); else rebuild();
}

static LRESULT CALLBACK proc(HWND h, UINT m, WPARAM w, LPARAM l) {
  if (m == msgTaskbar && msgTaskbar) { tray(NIM_ADD); return 0; }
  if (m == msgShow && msgShow) { POINT p; GetCursorPos(&p); if (!visible) openAt(true, p); return 0; }
  if (m == msgQuit && msgQuit) { DestroyWindow(h); return 0; }
  float px = GET_X_LPARAM(l) * 96 / dpi, py = GET_Y_LPARAM(l) * 96 / dpi; int i;
  switch (m) {
    case WM_NCCALCSIZE: if (w) return 0; break;
    case WM_NCHITTEST: return HTCLIENT;
    case WM_NCACTIVATE: return DefWindowProcW(h, m, w, -1);
    case WM_GETMINMAXINFO: ((MINMAXINFO*)l)->ptMinTrackSize = {1, 1}; return 0;
    case WM_ERASEBKGND: return 1;
    case WM_DPICHANGED: return 0;
    case WM_PAINT: ValidateRect(h, nullptr); if (visible) render(); return 0;
    case WM_ACTIVATE: if (LOWORD(w) == WA_INACTIVE && !busy) hide(); return 0;
    case WM_SETTINGCHANGE: if (visible) { applyTheme(); redraw(); } return 0;
    case WM_SYSCOMMAND: if ((w & 0xFFF0) == SC_KEYMENU || (w & 0xFFF0) == SC_MOVE || (w & 0xFFF0) == SC_SIZE) return 0; break;
    case WM_HOTKEY: if (visible) hide(); else { POINT p; GetCursorPos(&p); holdKey = true; openAt(false, p); } return 0;
    case WM_OPEN: { POINT p{(LONG)(int)w, (LONG)(int)l}; if (visible) hide(); holdKey = false; openAt(true, p); return 0; }
    case WM_TRAY: if (LOWORD(l) == WM_LBUTTONUP) { POINT p; GetCursorPos(&p); if (!visible) openAt(true, p); } else if (LOWORD(l) == WM_RBUTTONUP) { POINT p; GetCursorPos(&p); appMenu(p); } return 0;
    case WM_SYSCHAR: return 0;
    case WM_KEYUP: case WM_SYSKEYUP: if (w == HOTS[S.hotkey].vk) holdKey = false; break;
    case WM_KEYDOWN: if (!(l & (1 << 30))) holdKey = false; if (!holdKey) onKey(w, GetKeyState(VK_SHIFT) < 0, GetKeyState(VK_CONTROL) < 0); return 0;
    case WM_CHAR: if (!holdKey) onChar((wchar_t)w); return 0;
    case WM_MOUSEWHEEL: { if (dragBar) return 0; UINT n = 3; SystemParametersInfoW(SPI_GETWHEELSCROLLLINES, 0, &n, 0); scrollBy(scrollTo - GET_WHEEL_DELTA_WPARAM(w) / 120.f * CELL * .75f * std::clamp<UINT>(n, 1, 10)); return 0; }
    case WM_MOUSEMOVE: {
      if (dragBar) { D2D1_RECT_F b; if (barRect(b)) { scroll = scrollTo = std::clamp((py - dragOff - GRID_Y) / (GRID_H - (b.bottom - b.top)), 0.f, 1.f) * maxScroll(); redraw(); } return 0; }
      POINT p; GetCursorPos(&p); if (p.x == lastMouse.x && p.y == lastMouse.y) return 0; lastMouse = p;
      TRACKMOUSEEVENT t{sizeof t, TME_LEAVE, h, 0}; TrackMouseEvent(&t);
      Hit k = hitTest(px, py, i); int tb = k == H_TAB ? i : -1; if (k == H_CELL && i != sel) { sel = i; redraw(); } if (k != hotPart || tb != hotTab) { hotPart = k; hotTab = tb; redraw(); } return 0; }
    case WM_MOUSELEAVE: hotPart = H_NONE; hotTab = -1; redraw(); return 0;
    case WM_LBUTTONDOWN: { Hit k = hitTest(px, py, i); D2D1_RECT_F b;
      if (k == H_BAR && barRect(b)) { dragBar = true; dragOff = py >= b.top && py < b.bottom ? py - b.top : (b.bottom - b.top) / 2; SetCapture(h); lastMouse = {-1, -1}; SendMessageW(h, WM_MOUSEMOVE, w, l); }
      else if (k == H_TAB) goTab(i); return 0; }
    case WM_LBUTTONUP: { if (dragBar) { dragBar = false; ReleaseCapture(); redraw(); return 0; }
      Hit k = hitTest(px, py, i); if (k == H_CELL) choose(i, w & MK_SHIFT); else if (k == H_CLEAR) { aliasMode = false; query.clear(); rebuild(); }
      else if (k == H_TONE) { S.tone = (S.tone + 1) % 6; saveSettings(); redraw(); } else if (k == H_MORE) { POINT p; GetCursorPos(&p); appMenu(p); } return 0; }
    case WM_RBUTTONUP: { POINT p; GetCursorPos(&p); if (hitTest(px, py, i) == H_CELL) cellMenu(i, p); return 0; }
    case WM_SETCURSOR: SetCursor(LoadCursorW(nullptr, IDC_ARROW)); return TRUE;
    case WM_CLOSE: hide(); return 0;
    case WM_DESTROY: tray(NIM_DELETE); PostQuitMessage(0); return 0;
  }
  return DefWindowProcW(h, m, w, l);
}

// ---- Ctrl + right-click, watched on its own thread so the mouse never waits on drawing
static bool fullscreenApp() {
  HWND f = GetForegroundWindow(); if (!f || isShell(f) || (GetWindowLongW(f, GWL_STYLE) & WS_CAPTION) == WS_CAPTION) return false;
  RECT r; MONITORINFO mi{}; mi.cbSize = sizeof mi; GetWindowRect(f, &r); GetMonitorInfoW(MonitorFromWindow(f, MONITOR_DEFAULTTONEAREST), &mi);
  return r.left <= mi.rcMonitor.left && r.top <= mi.rcMonitor.top && r.right >= mi.rcMonitor.right && r.bottom >= mi.rcMonitor.bottom;
}
static LRESULT CALLBACK mouseHook(int n, WPARAM w, LPARAM l) {
  static bool eat = false;
  if (n == HC_ACTION && (w == WM_RBUTTONDOWN || w == WM_RBUTTONUP)) {
    auto d = [](int k) { return (GetAsyncKeyState(k) & 0x8000) != 0; }; POINT p = ((MSLLHOOKSTRUCT*)l)->pt;
    if (w == WM_RBUTTONDOWN && hookOn && d(VK_CONTROL) && !d(VK_SHIFT) && !d(VK_MENU) && !fullscreenApp() && GetAncestor(WindowFromPoint(p), GA_ROOT) != hwnd) { eat = true; return 1; }
    if (w == WM_RBUTTONUP && eat) { eat = false; PostMessageW(hwnd, WM_OPEN, (WPARAM)(INT_PTR)p.x, (LPARAM)p.y); return 1; }
  }
  return CallNextHookEx(nullptr, n, w, l);
}

// ---- Install, update and uninstall. Everything lives in the user's own folders, so no admin rights are needed.
constexpr wchar_t UNKEY[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\Mote";
static std::wstring known(REFKNOWNFOLDERID id) { PWSTR p = nullptr; std::wstring r; if (SUCCEEDED(SHGetKnownFolderPath(id, KF_FLAG_CREATE, nullptr, &p))) r = p; CoTaskMemFree(p); return r; }
static std::wstring selfPath() { wchar_t p[2048]; DWORD n = GetModuleFileNameW(nullptr, p, 2048); return {p, n}; }
static std::wstring installDir() { return known(FOLDERID_UserProgramFiles) + L"\\Mote"; }
static std::wstring installExe() { return installDir() + L"\\Mote.exe"; }
static std::wstring linkPath() { return known(FOLDERID_Programs) + L"\\Mote.lnk"; }
static bool registered() { HKEY k; if (RegOpenKeyW(HKEY_CURRENT_USER, UNKEY, &k)) return false; RegCloseKey(k); return true; }
static void quitRunning() {
  for (int i = 0; i < 5; i++) {
    HWND w = FindWindowW(CLS, nullptr); if (!w) return; DWORD pid = 0; GetWindowThreadProcessId(w, &pid);
    HANDLE p = OpenProcess(SYNCHRONIZE | PROCESS_TERMINATE, FALSE, pid); PostMessageW(w, msgQuit, 0, 0);
    if (!p) { Sleep(500); continue; }
    if (WaitForSingleObject(p, 2000) == WAIT_TIMEOUT) { TerminateProcess(p, 0); WaitForSingleObject(p, 2000); }
    CloseHandle(p);
  }
}
static bool addToWindows() {
  Com<IShellLinkW> l; Com<IPersistFile> f; bool good = false;
  if (SUCCEEDED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_IShellLinkW, (void**)l.put()))) {
    l->SetPath(installExe().c_str()); l->SetWorkingDirectory(installDir().c_str()); l->SetDescription(L"Emoji picker that opens at your cursor");
    good = SUCCEEDED(l->QueryInterface(IID_IPersistFile, (void**)f.put())) && SUCCEEDED(f->Save(linkPath().c_str(), TRUE));
  }
  HKEY k; if (RegCreateKeyW(HKEY_CURRENT_USER, UNKEY, &k)) return false;
  auto set = [&](const wchar_t* n, const std::wstring& v) { good &= !RegSetValueExW(k, n, 0, REG_SZ, (const BYTE*)v.c_str(), (DWORD)(v.size() + 1) * 2); };
  auto num = [&](const wchar_t* n, DWORD v) { RegSetValueExW(k, n, 0, REG_DWORD, (const BYTE*)&v, 4); };
  std::wstring q = L"\"" + installExe() + L"\"";
  set(L"DisplayName", L"Mote"); set(L"DisplayVersion", VERSION); set(L"Publisher", L"CamptonsWorld"); set(L"DisplayIcon", installExe()); set(L"InstallLocation", installDir());
  set(L"UninstallString", q + L" --uninstall"); set(L"QuietUninstallString", q + L" --uninstall --quiet"); set(L"URLInfoAbout", L"https://github.com/CamptonsWorld/mote");
  num(L"NoModify", 1); num(L"NoRepair", 1); num(L"EstimatedSize", 680); RegCloseKey(k); return good;
}
static bool copySelf() {
  std::wstring to = installExe(), tmp = to + L".new"; CreateDirectoryW(installDir().c_str(), nullptr);
  HANDLE a = CreateFileW(selfPath().c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr); if (a == INVALID_HANDLE_VALUE) return false;
  HANDLE b = CreateFileW(tmp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr); if (b == INVALID_HANDLE_VALUE) { CloseHandle(a); return false; }
  std::vector<char> buf(1 << 16); DWORD n = 0, w = 0; bool good = true;
  while ((good = ReadFile(a, buf.data(), (DWORD)buf.size(), &n, nullptr)) && n) if (!WriteFile(b, buf.data(), n, &w, nullptr) || w != n) { good = false; break; }
  CloseHandle(a); CloseHandle(b);
  for (int i = 0; good && i < 20; i++) { if (MoveFileExW(tmp.c_str(), to.c_str(), MOVEFILE_REPLACE_EXISTING)) return true; Sleep(200); }
  DeleteFileW(tmp.c_str()); return false;
}
static bool start(const std::wstring& exe, std::wstring args, DWORD flags = 0) {
  std::wstring c = L"\"" + exe + L"\" " + args; STARTUPINFOW si{}; si.cb = sizeof si; PROCESS_INFORMATION pi{};
  if (!CreateProcessW(exe.c_str(), c.data(), nullptr, nullptr, FALSE, flags, nullptr, known(FOLDERID_Profile).c_str(), &si, &pi)) return false;
  AllowSetForegroundWindow(pi.dwProcessId); CloseHandle(pi.hThread); CloseHandle(pi.hProcess); return true;
}
static int ask(const wchar_t* title, const std::wstring& text, const wchar_t* yes, const wchar_t* other, const wchar_t* check, BOOL* checked) {
  TASKDIALOG_BUTTON b[] = {{100, yes}, {101, other}}; TASKDIALOGCONFIG c{}; c.cbSize = sizeof c; c.hInstance = inst; c.dwFlags = TDF_ALLOW_DIALOG_CANCELLATION | (*checked ? TDF_VERIFICATION_FLAG_CHECKED : 0);
  c.pszWindowTitle = L"Mote"; c.pszMainIcon = MAKEINTRESOURCEW(1); c.pszMainInstruction = title; c.pszContent = text.c_str(); c.pButtons = b; c.cButtons = other ? 2 : 1; c.dwCommonButtons = TDCBF_CANCEL_BUTTON; c.pszVerificationText = check;
  int r = IDCANCEL; TaskDialogIndirect(&c, &r, nullptr, checked); return r;
}
static int install(bool quiet) {
  bool had = loadSettings();
  if (!quiet) {
    bool update = registered(); BOOL on = S.startup;
    int r = ask(update ? L"Update Mote?" : L"Install Mote?", std::wstring(L"Version ") + VERSION + (update ? L". Your favorites, recent emoji and shortcut words stay as they are." : L". It goes in your own user folder and gets a Start menu entry. No admin rights needed, and you can uninstall it from Windows Settings."),
                update ? L"Update" : L"Install", update ? nullptr : L"Run without installing", L"Start with Windows", &on);
    if (r == 101) return -1; if (r != 100) return 0; S.startup = on;
  }
  quitRunning();
  if (!copySelf()) { if (!quiet) MessageBoxW(nullptr, L"Mote could not copy itself into your Programs folder. Close Mote if it is running, then try again.", L"Mote", MB_OK | MB_ICONWARNING); return 2; }
  bool good = addToWindows(); if (!quiet || !had) saveSettings();
  if (!start(installExe(), quiet ? L"--background" : L"")) return 3;
  return good ? 0 : 4;
}
static int uninstall(bool quiet) {
  BOOL wipe = FALSE; if (!quiet && ask(L"Uninstall Mote?", L"This removes Mote from this PC.", L"Uninstall", nullptr, L"Also delete my favorites, recent emoji and shortcut words", &wipe) != 100) return 0;
  quitRunning(); HKEY k;
  if (!RegOpenKeyExW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Run", 0, KEY_SET_VALUE, &k)) { RegDeleteValueW(k, L"Mote"); RegCloseKey(k); }
  RegDeleteKeyW(HKEY_CURRENT_USER, UNKEY); DeleteFileW(linkPath().c_str());
  if (wipe) { DeleteFileW((dir + L"\\settings.txt").c_str()); DeleteFileW(aliasPath().c_str()); RemoveDirectoryW(dir.c_str()); }
  if (lstrcmpiW(selfPath().c_str(), installExe().c_str())) { DeleteFileW(installExe().c_str()); RemoveDirectoryW(installDir().c_str()); return 0; }
  // A running program cannot delete itself, so a hidden command does it a moment later.
  wchar_t sys[MAX_PATH]; GetSystemDirectoryW(sys, MAX_PATH);
  start(std::wstring(sys) + L"\\cmd.exe", L"/d /c \"ping -n 3 127.0.0.1 >nul & del /q \"" + installExe() + L"\" & rmdir \"" + installDir() + L"\"\"", CREATE_NO_WINDOW); return 0;
}

int WINAPI wWinMain(HINSTANCE hi, HINSTANCE, LPWSTR cmd, int) {
  inst = hi; msgShow = RegisterWindowMessageW(L"Mote.Show"); msgQuit = RegisterWindowMessageW(L"Mote.Quit");
  auto arg = [&](const wchar_t* a) { return cmd && wcsstr(cmd, a); }; bool bg = arg(L"--background"), portable = arg(L"--portable"), quiet = arg(L"--quiet");
  SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2); CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
  if (HMODULE ux = LoadLibraryExW(L"uxtheme.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32)) if (auto f = (int(WINAPI*)(int))(void*)GetProcAddress(ux, MAKEINTRESOURCEA(135))) f(1);  // menus follow dark mode
  dir = known(FOLDERID_RoamingAppData) + L"\\Mote"; CreateDirectoryW(dir.c_str(), nullptr);
  bool home = !lstrcmpiW(selfPath().c_str(), installExe().c_str());
  if (arg(L"--uninstall")) return uninstall(quiet);
  if (arg(L"--install") || (!home && !portable && !bg)) { int r = install(quiet); if (r >= 0) return r; portable = true; }
  CreateMutexW(nullptr, FALSE, L"Local\\MoteEmojiPicker");
  if (GetLastError() == ERROR_ALREADY_EXISTS) { if (!bg) if (HWND o = FindWindowW(CLS, nullptr)) { AllowSetForegroundWindow(ASFW_ANY); PostMessageW(o, msgShow, 0, 0); } return 0; }
  if (home) addToWindows();
  bool had = loadSettings(); loadAliases(); hookOn = S.mouse; if (home) applyStartup(); if (!had) saveSettings();
  msgTaskbar = RegisterWindowMessageW(L"TaskbarCreated");
  WNDCLASSEXW c{}; c.cbSize = sizeof c; c.lpfnWndProc = proc; c.hInstance = hi; c.lpszClassName = CLS; c.hCursor = LoadCursorW(nullptr, IDC_ARROW); c.hIcon = LoadIconW(hi, MAKEINTRESOURCEW(1)); RegisterClassExW(&c);
  hwnd = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_TOPMOST | WS_EX_NOREDIRECTIONBITMAP, CLS, L"Mote", WS_POPUP | WS_CAPTION | WS_THICKFRAME, 0, 0, 100, 100, nullptr, nullptr, hi, nullptr);
  if (!hwnd) return 1;
  initText(); if (!d2f || !dw || !fUi || !fEmo || !fIcon) { MessageBoxW(nullptr, L"Mote could not load the Windows fonts or graphics it needs.", L"Mote", MB_OK); return 1; }
  findSupported(); applyTheme();
  bool hk = false; int want = S.hotkey; for (int i = 0; i < HOT_N && !hk; i++) hk = setHotkey((want + i) % HOT_N);
  tray(NIM_ADD); if (S.hotkey != want) { std::wstring t = L"Another app uses " + std::wstring(HOTS[want].name) + L". Mote is using " + HOTS[S.hotkey].name + L" instead."; tray(NIM_MODIFY, t.c_str()); }
  std::thread([] { SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_TIME_CRITICAL); SetWindowsHookExW(WH_MOUSE_LL, mouseHook, inst, 0); MSG m; while (GetMessageW(&m, nullptr, 0, 0) > 0) DispatchMessageW(&m); }).detach();
  if (!bg) PostMessageW(hwnd, msgShow, 0, 0);
  MSG m; while (GetMessageW(&m, nullptr, 0, 0) > 0) { TranslateMessage(&m); DispatchMessageW(&m); }
  ExitProcess(0);
}
