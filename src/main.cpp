// L4D2 Platform Installer - Win32 GUI (dark theme)
#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif
#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX// L4D2 Platform Installer - Win32 GUI (dark theme)
#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif
#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <windowsx.h>
#include <commctrl.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <uxtheme.h>

#include <algorithm>
#include <atomic>
#include <functional>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

#include "core.hpp"

using namespace l4d2;

namespace {

// ---- palette ------------------------------------------------------------------
const COLORREF C_BG = RGB(18, 20, 24);
const COLORREF C_PANEL = RGB(28, 32, 38);
const COLORREF C_INPUT = RGB(20, 23, 28);
const COLORREF C_BORDER = RGB(50, 56, 66);
const COLORREF C_TEXT = RGB(232, 235, 240);
const COLORREF C_MUTED = RGB(138, 146, 158);
const COLORREF C_ACCENT = RGB(67, 185, 106);
const COLORREF C_BLUE = RGB(86, 156, 240);
const COLORREF C_AMBER = RGB(235, 176, 60);
const COLORREF C_RED = RGB(228, 92, 92);

// ---- ids / messages --------------------------------------------------------------
enum : int {
    ID_SELECT_DIR = 101, ID_USERNAME, ID_URLS, ID_DETAIL, ID_ADD, ID_ADDFILES, ID_LIST, ID_REMOVE, ID_CLEAR,
    ID_SITE_WORKSHOP, ID_SITE_GB, ID_SITE_GM, ID_SITE_MDB, ID_HELP, ID_INSTALL, ID_VANILLA, ID_LOG,
};
constexpr UINT WM_APP_LOG = WM_APP + 1;       // lParam = new std::wstring*
constexpr UINT WM_APP_DONE = WM_APP + 2;      // wParam = success, lParam = new std::wstring*
constexpr UINT WM_APP_PROGRESS = WM_APP + 3;  // lParam = new Progress*
constexpr UINT WM_APP_ADDED = WM_APP + 4;     // lParam = new AddResult*

struct AddResult {
    std::vector<ModSource> mods;
    std::vector<std::string> notes;
};

struct Item {
    ModSource src;
    ModState state = ModState::Queued;
    std::string note;
};

struct LabelInfo { int kind; bool onCard; };  // kind: 0 normal, 1 section header, 2 hint, 3 path
struct BtnInfo { int kind; bool onCard; };    // kind: 0 secondary, 1 primary, 2 danger

// ---- state --------------------------------------------------------------------------
HINSTANCE g_inst;
HWND g_detail, g_wnd, g_pathLabel, g_user, g_urls, g_add, g_addFiles, g_list, g_remove, g_clear, g_install,
    g_vanilla, g_log, g_select, g_modsLabel, g_help;
HWND g_siteBtns[4];
HFONT g_fBase, g_fBold, g_fSection, g_fSmall, g_fTitle, g_fSub, g_fMono;
HBRUSH g_brBg, g_brPanel, g_brInput;
int g_dpi = 96;
fs::path g_gameDir;
bool g_pathOk = false;
std::map<std::string, std::string> g_cfg;
std::atomic<bool> g_busy{false};
std::vector<Item> g_items;
std::unordered_map<HWND, LabelInfo> g_labels;
std::unordered_map<HWND, BtnInfo> g_btns;
HWND g_hot = nullptr;
std::vector<RECT> g_cards;  // pixels
RECT g_progRect{}, g_statusRect{};
double g_progress = 0;
std::wstring g_status = L"Ready";

int S(int v) { return MulDiv(v, g_dpi, 96); }
int U(int px) { return MulDiv(px, 96, g_dpi); }  // pixels -> logical

// ---- string helpers ---------------------------------------------------------------------
std::wstring widen(const std::string& s) {
    if (s.empty()) return L"";
    int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0);
    std::wstring w(n, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), w.data(), n);
    return w;
}
std::string narrow(const std::wstring& w) {
    if (w.empty()) return "";
    int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), nullptr, 0, nullptr, nullptr);
    std::string s(n, '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), s.data(), n, nullptr, nullptr);
    return s;
}
std::wstring getText(HWND h) {
    int len = GetWindowTextLengthW(h);
    std::wstring s(len + 1, L'\0');
    GetWindowTextW(h, s.data(), len + 1);
    s.resize(len);
    return s;
}

void appendLog(const std::wstring& msg) {
    int len = GetWindowTextLengthW(g_log);
    SendMessageW(g_log, EM_SETSEL, len, len);
    std::wstring line = msg + L"\r\n";
    SendMessageW(g_log, EM_REPLACESEL, FALSE, (LPARAM)line.c_str());
    SendMessageW(g_log, EM_SCROLLCARET, 0, 0);
}
void postLog(const std::string& msg) {
    PostMessageW(g_wnd, WM_APP_LOG, 0, (LPARAM) new std::wstring(widen(msg)));
}

void invalidateProgress() {
    RECT r = g_progRect;
    r.bottom = g_statusRect.bottom;
    InvalidateRect(g_wnd, &r, FALSE);
}
void setStatus(const std::wstring& s, double progress = -1) {
    g_status = s;
    if (progress >= 0) g_progress = progress;
    invalidateProgress();
}

// ---- drawing helpers -----------------------------------------------------------------------
void fillRound(HDC dc, const RECT& r, int radius, COLORREF fill, COLORREF border, bool hasBorder) {
    HBRUSH b = CreateSolidBrush(fill);
    HPEN p = hasBorder ? CreatePen(PS_SOLID, 1, border) : (HPEN)GetStockObject(NULL_PEN);
    HGDIOBJ ob = SelectObject(dc, b), op = SelectObject(dc, p);
    RoundRect(dc, r.left, r.top, r.right + (hasBorder ? 0 : 1), r.bottom + (hasBorder ? 0 : 1), radius,
              radius);
    SelectObject(dc, ob);
    SelectObject(dc, op);
    DeleteObject(b);
    if (hasBorder) DeleteObject(p);
}
void drawText(HDC dc, const std::wstring& t, RECT r, COLORREF c, HFONT f, UINT flags) {
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, c);
    HGDIOBJ of = SelectObject(dc, f);
    DrawTextW(dc, t.c_str(), (int)t.size(), &r, flags | DT_NOPREFIX);
    SelectObject(dc, of);
}

void paintAll(HDC hdc, int w, int h) {
    HDC dc = CreateCompatibleDC(hdc);
    HBITMAP bmp = CreateCompatibleBitmap(hdc, w, h);
    HGDIOBJ old = SelectObject(dc, bmp);
    RECT all{0, 0, w, h};
    FillRect(dc, &all, g_brBg);

    // header
    int hh = S(76);
    TRIVERTEX v[2] = {{0, 0, 0x1400, 0x1700, 0x1C00, 0}, {w, hh, 0x1E00, 0x2800, 0x2F00, 0}};
    GRADIENT_RECT gr{0, 1};
    GradientFill(dc, v, 2, &gr, 1, GRADIENT_FILL_RECT_H);
    RECT line{0, hh - S(2), w, hh};
    HBRUSH acc = CreateSolidBrush(C_ACCENT);
    FillRect(dc, &line, acc);
    DeleteObject(acc);

    // header glyph (matches the app icon)
    {
        int sz = S(46), gx = S(24), gy = S(14);
        RECT tile{gx, gy, gx + sz, gy + sz};
        fillRound(dc, tile, S(12), RGB(26, 30, 36), RGB(58, 66, 78), true);
        auto P = [&](double x, double y) { return POINT{gx + (LONG)(x * sz / 100.0), gy + (LONG)(y * sz / 100.0)}; };
        HBRUSH g = CreateSolidBrush(C_ACCENT);
        HPEN np = (HPEN)GetStockObject(NULL_PEN);
        HGDIOBJ ob = SelectObject(dc, g), op = SelectObject(dc, np);
        POINT sh[4] = {P(43, 16), P(57, 16), P(57, 48), P(43, 48)};
        Polygon(dc, sh, 4);
        POINT hd[3] = {P(26, 44), P(74, 44), P(50, 68)};
        Polygon(dc, hd, 3);
        SelectObject(dc, ob);
        SelectObject(dc, op);
        DeleteObject(g);
        HPEN tp = CreatePen(PS_SOLID, std::max(2, S(3)), RGB(200, 208, 218));
        HGDIOBJ otp = SelectObject(dc, tp);
        POINT tray[4] = {P(24, 64), P(24, 80), P(76, 80), P(76, 64)};
        Polyline(dc, tray, 4);
        SelectObject(dc, otp);
        DeleteObject(tp);
    }
    drawText(dc, L"L4D2 Platform Installer", RECT{S(84), S(10), w - S(80), S(44)}, C_TEXT, g_fTitle,
             DT_LEFT | DT_SINGLELINE | DT_VCENTER);
    drawText(dc, L"Workshop, GameBanana, GameMaps and ModDB mods - packed for Versus servers",
             RECT{S(84), S(44), w - S(80), S(66)}, C_MUTED, g_fSub, DT_LEFT | DT_SINGLELINE | DT_VCENTER);
    drawText(dc, L"v4.0", RECT{w - S(80), S(14), w - S(24), S(40)}, C_MUTED, g_fSmall,
             DT_RIGHT | DT_SINGLELINE | DT_VCENTER);

    // cards
    for (const RECT& r : g_cards) fillRound(dc, r, S(12), C_PANEL, C_BORDER, true);

    // input borders
    HWND inputs[] = {g_user, g_urls, g_list, g_detail, g_log};
    for (HWND ctl : inputs) {
        RECT r;
        GetWindowRect(ctl, &r);
        MapWindowPoints(nullptr, g_wnd, (POINT*)&r, 2);
        InflateRect(&r, 1, 1);
        fillRound(dc, r, S(6), C_INPUT, C_BORDER, true);
    }

    // progress bar + status
    {
        RECT tr = g_progRect;
        fillRound(dc, tr, tr.bottom - tr.top, RGB(34, 38, 45), RGB(34, 38, 45), false);
        int fillW = (int)((tr.right - tr.left) * std::min(1.0, std::max(0.0, g_progress)));
        if (fillW > 0) {
            RECT fr{tr.left, tr.top, tr.left + std::max<int>(fillW, tr.bottom - tr.top), tr.bottom};
            fillRound(dc, fr, fr.bottom - fr.top, C_ACCENT, C_ACCENT, false);
        }
        RECT sr = g_statusRect;
        RECT left = sr;
        left.right -= S(70);
        drawText(dc, g_status, left, C_TEXT, g_fBase, DT_LEFT | DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS);
        RECT right = sr;
        right.left = sr.right - S(64);
        wchar_t pct[16];
        swprintf(pct, 16, L"%d%%", (int)(std::min(1.0, std::max(0.0, g_progress)) * 100 + 0.5));
        drawText(dc, pct, right, C_MUTED, g_fBase, DT_RIGHT | DT_SINGLELINE | DT_VCENTER);
    }

    BitBlt(hdc, 0, 0, w, h, dc, 0, 0, SRCCOPY);
    SelectObject(dc, old);
    DeleteObject(bmp);
    DeleteDC(dc);
}

// ---- owner-drawn button ---------------------------------------------------------------------
void drawButton(const DRAWITEMSTRUCT* d) {
    auto it = g_btns.find(d->hwndItem);
    BtnInfo bi = it != g_btns.end() ? it->second : BtnInfo{0, true};
    HDC dc = d->hDC;
    RECT rc = d->rcItem;
    FillRect(dc, &rc, bi.onCard ? g_brPanel : g_brBg);

    bool disabled = (d->itemState & ODS_DISABLED) != 0;
    bool pressed = (d->itemState & ODS_SELECTED) != 0;
    bool hot = (g_hot == d->hwndItem);
    COLORREF fill, text;
    switch (bi.kind) {
        case 1:  // primary
            fill = pressed ? RGB(52, 150, 86) : hot ? RGB(88, 208, 128) : C_ACCENT;
            text = RGB(8, 26, 14);
            break;
        case 2:  // danger
            fill = pressed ? RGB(70, 34, 38) : hot ? RGB(104, 48, 54) : RGB(82, 40, 45);
            text = RGB(255, 196, 196);
            break;
        default:
            fill = pressed ? RGB(36, 41, 49) : hot ? RGB(58, 65, 78) : RGB(45, 51, 61);
            text = C_TEXT;
    }
    if (disabled) {
        fill = RGB(34, 38, 45);
        text = RGB(96, 103, 114);
    }
    fillRound(dc, rc, S(10), fill, fill, false);
    if ((d->itemState & ODS_FOCUS) && !disabled) {
        RECT fr = rc;
        InflateRect(&fr, -1, -1);
        HBRUSH nb = (HBRUSH)GetStockObject(NULL_BRUSH);
        HPEN p = CreatePen(PS_SOLID, 1, bi.kind == 1 ? RGB(190, 240, 205) : C_ACCENT);
        HGDIOBJ ob = SelectObject(dc, nb), op = SelectObject(dc, p);
        RoundRect(dc, fr.left, fr.top, fr.right, fr.bottom, S(10), S(10));
        SelectObject(dc, ob);
        SelectObject(dc, op);
        DeleteObject(p);
    }
    std::wstring t = getText(d->hwndItem);
    drawText(dc, t, rc, text, bi.kind == 1 ? g_fBold : g_fBase,
             DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
}

LRESULT CALLBACK BtnProc(HWND h, UINT m, WPARAM w, LPARAM l, UINT_PTR, DWORD_PTR) {
    switch (m) {
        case WM_MOUSEMOVE:
            if (g_hot != h) {
                HWND old = g_hot;
                g_hot = h;
                TRACKMOUSEEVENT tme{sizeof tme, TME_LEAVE, h, 0};
                TrackMouseEvent(&tme);
                InvalidateRect(h, nullptr, FALSE);
                if (old) InvalidateRect(old, nullptr, FALSE);
            }
            break;
        case WM_MOUSELEAVE:
            if (g_hot == h) {
                g_hot = nullptr;
                InvalidateRect(h, nullptr, FALSE);
            }
            break;
    }
    return DefSubclassProc(h, m, w, l);
}

static std::wstring clipboardText() {
    std::wstring s;
    if (OpenClipboard(g_wnd)) {
        if (HANDLE h = GetClipboardData(CF_UNICODETEXT)) {
            if (auto* p = (const wchar_t*)GlobalLock(h)) { s = p; GlobalUnlock(h); }
        }
        CloseClipboard();
    }
    return s;
}

// single-line link box: Enter adds, pasted line breaks become spaces
LRESULT CALLBACK UrlProc(HWND h, UINT m, WPARAM w, LPARAM l, UINT_PTR, DWORD_PTR) {
    if (m == WM_CHAR && w == VK_RETURN) {
        PostMessageW(g_wnd, WM_COMMAND, MAKEWPARAM(ID_ADD, BN_CLICKED), (LPARAM)g_add);
        return 0;
    }
    if (m == WM_PASTE) {
        std::wstring t = clipboardText();
        for (auto& c : t) if (c == L'\r' || c == L'\n' || c == L'\t') c = L' ';
        SendMessageW(h, EM_REPLACESEL, TRUE, (LPARAM)t.c_str());
        return 0;
    }
    return DefSubclassProc(h, m, w, l);
}

// detail panel
std::wstring stripBBCode(const std::string& s8) {
    std::wstring s = widen(s8), o;
    bool in = false;
    for (size_t i = 0; i < s.size(); ++i) {
        wchar_t c = s[i];
        if (c == L'[') {
            size_t j = s.find(L']', i);
            if (j != std::wstring::npos && j - i < 80) {
                std::wstring tag = s.substr(i + 1, j - i - 1);
                if (tag == L"*" ) o += L"\n - ";
                else if (tag == L"/h1" || tag == L"/h2" || tag == L"/h3" || tag == L"/list" || tag == L"br") o += L"\n";
                i = j;
                continue;
            }
        }
        (void)in;
        if (c == L'\r') continue;
        if (c == L'\n') { o += L"\r\n"; continue; }
        o += c;
    }
    return o;
}

void updateDetail() {
    int sel = (int)SendMessageW(g_list, LB_GETCURSEL, 0, 0);
    int n = (int)SendMessageW(g_list, LB_GETSELCOUNT, 0, 0);
    if (n > 1) { SetWindowTextW(g_detail, (std::to_wstring(n) + L" mods selected.").c_str()); return; }
    if (n < 1 || sel < 0 || sel >= (int)g_items.size()) {
        SetWindowTextW(g_detail, L"Select a mod to see its details.");
        return;
    }
    const ModSource& s = g_items[sel].src;
    std::wstring t = widen(s.label()) + L"\r\n";
    if (s.isWorkshop()) {
        t += L"Workshop ID " + widen(s.id);
        if (s.fileSize > 0) {
            wchar_t b[48];
            swprintf(b, 48, L"   -   %.1f MB", s.fileSize / 1048576.0);
            t += b;
        }
        t += L"\r\nhttps://steamcommunity.com/sharedfiles/filedetails/?id=" + widen(s.id) + L"\r\n\r\n";
        t += s.desc.empty() ? std::wstring(L"(No description available.)") : stripBBCode(s.desc);
    } else {
        t += L"Local file: " + s.file.wstring();
    }
    SetWindowTextW(g_detail, t.c_str());
}

// empty-list placeholder
LRESULT CALLBACK ListProc(HWND h, UINT m, WPARAM w, LPARAM l, UINT_PTR, DWORD_PTR) {
    if (m == WM_KEYDOWN && w == 'V' && (GetKeyState(VK_CONTROL) & 0x8000)) {
        PostMessageW(g_wnd, WM_COMMAND, MAKEWPARAM(ID_ADD, BN_CLICKED), (LPARAM)g_add);
        return 0;
    }
    LRESULT r = DefSubclassProc(h, m, w, l);
    if (m == WM_PAINT && ListBox_GetCount(h) == 0) {
        HDC dc = GetDC(h);
        RECT rc;
        GetClientRect(h, &rc);
        FillRect(dc, &rc, g_brInput);
        drawText(dc, L"No mods yet\nPaste Workshop links in the box above, then click Add Links.\nYou can also drop files here or use Add Files...", rc, C_MUTED,
                 g_fBase, DT_CENTER | DT_VCENTER | DT_WORDBREAK);
        ReleaseDC(h, dc);
    }
    return r;
}

// ---- mod list ------------------------------------------------------------------------------------
const wchar_t* stateName(ModState s) {
    switch (s) {
        case ModState::Queued: return L"Queued";
        case ModState::Downloading: return L"Downloading";
        case ModState::Unpacking: return L"Unpacking";
        case ModState::Done: return L"Installed";
        case ModState::Failed: return L"Failed";
    }
    return L"";
}
COLORREF stateColor(ModState s) {
    switch (s) {
        case ModState::Queued: return C_MUTED;
        case ModState::Downloading: return C_BLUE;
        case ModState::Unpacking: return C_AMBER;
        case ModState::Done: return C_ACCENT;
        case ModState::Failed: return C_RED;
    }
    return C_MUTED;
}

void drawListItem(const DRAWITEMSTRUCT* d) {
    if (d->itemID == (UINT)-1 || d->itemID >= g_items.size()) return;
    const Item& it = g_items[d->itemID];
    HDC dc = d->hDC;
    RECT rc = d->rcItem;
    bool sel = (d->itemState & ODS_SELECTED) != 0;
    HBRUSH bg = CreateSolidBrush(sel ? RGB(40, 47, 57) : C_INPUT);
    FillRect(dc, &rc, bg);
    DeleteObject(bg);
    // separator
    RECT sep{rc.left + S(10), rc.bottom - 1, rc.right - S(10), rc.bottom};
    HBRUSH sb = CreateSolidBrush(RGB(34, 39, 46));
    FillRect(dc, &sep, sb);
    DeleteObject(sb);

    // status dot
    int dot = S(10), cy = (rc.top + rc.bottom) / 2;
    RECT dr{rc.left + S(14), cy - dot / 2, rc.left + S(14) + dot, cy + dot / 2};
    fillRound(dc, dr, dot, stateColor(it.state), stateColor(it.state), false);

    // right: state text
    RECT stR{rc.right - S(110), rc.top, rc.right - S(12), rc.bottom};
    drawText(dc, stateName(it.state), stR, stateColor(it.state), g_fSmall, DT_RIGHT | DT_SINGLELINE | DT_VCENTER);

    int tx = rc.left + S(36);
    RECT t1{tx, rc.top + S(6), rc.right - S(116), rc.top + S(26)};
    drawText(dc, widen(it.src.label()), t1, C_TEXT, g_fBold, DT_LEFT | DT_SINGLELINE | DT_END_ELLIPSIS);
    std::wstring sub;
    COLORREF subc = C_MUTED;
    if (it.state == ModState::Failed && !it.note.empty()) {
        sub = widen(it.note);
        subc = RGB(240, 140, 140);
    } else if (it.src.isWorkshop()) {
        sub = L"Steam Workshop  \u00B7  ID " + widen(it.src.id);
    } else {
        sub = L"File  \u00B7  " + it.src.file.wstring();
    }
    RECT t2{tx, rc.top + S(26), rc.right - S(116), rc.bottom - S(4)};
    drawText(dc, sub, t2, subc, g_fSmall, DT_LEFT | DT_SINGLELINE | DT_END_ELLIPSIS);
}

void updateDetail();
static void updateDetailLater() { updateDetail(); }
void refreshList() {
    SendMessageW(g_list, WM_SETREDRAW, FALSE, 0);
    SendMessageW(g_list, LB_RESETCONTENT, 0, 0);
    for (size_t i = 0; i < g_items.size(); ++i) SendMessageW(g_list, LB_ADDSTRING, 0, (LPARAM)L"");
    SendMessageW(g_list, WM_SETREDRAW, TRUE, 0);
    InvalidateRect(g_list, nullptr, TRUE);
    updateDetailLater();
    SetWindowTextW(g_modsLabel, (L"MODS TO INSTALL  (" + std::to_wstring(g_items.size()) + L")").c_str());
}

void setBusy(bool busy) {
    g_busy = busy;
    bool haveDir = !g_gameDir.empty();
    EnableWindow(g_install, !busy && haveDir);
    EnableWindow(g_vanilla, !busy && haveDir);
    EnableWindow(g_select, !busy);
    EnableWindow(g_add, !busy);
    EnableWindow(g_addFiles, !busy);
    EnableWindow(g_remove, !busy);
    EnableWindow(g_clear, !busy);
}

bool addItem(const ModSource& m) {
    for (const auto& it : g_items) {
        if (m.isWorkshop() && it.src.id == m.id) return false;
        if (!m.isWorkshop() && !it.src.isWorkshop() &&
            _wcsicmp(it.src.file.wstring().c_str(), m.file.wstring().c_str()) == 0)
            return false;
    }
    Item item;
    item.src = m;
    g_items.push_back(item);
    return true;
}

void addFiles(const std::vector<std::wstring>& paths) {
    int added = 0;
    for (const auto& p : paths) {
        fs::path fp(p);
        if (!isSupportedModFile(fp)) {
            appendLog(L"Skipped (not .vpk/.zip/.7z/.rar): " + p);
            continue;
        }
        ModSource m;
        m.file = fp;
        m.title = fp.filename().u8string();
        if (addItem(m)) ++added;
        else appendLog(L"Already in the list: " + fp.filename().wstring());
    }
    refreshList();
    if (added) setStatus(L"Added " + std::to_wstring(added) + L" file(s)");
}

// ---- file / folder pickers (File Explorer dialogs) -------------------------------------------------
bool pickFolder(HWND owner, const fs::path& start, std::wstring& out) {
    IFileOpenDialog* dlg = nullptr;
    if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dlg))))
        return false;
    DWORD opts = 0;
    dlg->GetOptions(&opts);
    dlg->SetOptions(opts | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM | FOS_PATHMUSTEXIST);
    dlg->SetTitle(L"Select the 'platform' folder inside your Left 4 Dead 2 folder");
    dlg->SetOkButtonLabel(L"Select Folder");
    if (!start.empty()) {
        IShellItem* item = nullptr;
        if (SUCCEEDED(SHCreateItemFromParsingName(start.wstring().c_str(), nullptr, IID_PPV_ARGS(&item)))) {
            dlg->SetFolder(item);
            item->Release();
        }
    }
    bool ok = false;
    if (SUCCEEDED(dlg->Show(owner))) {
        IShellItem* res = nullptr;
        if (SUCCEEDED(dlg->GetResult(&res))) {
            PWSTR p = nullptr;
            if (SUCCEEDED(res->GetDisplayName(SIGDN_FILESYSPATH, &p))) {
                out = p;
                CoTaskMemFree(p);
                ok = true;
            }
            res->Release();
        }
    }
    dlg->Release();
    return ok;
}

bool pickFiles(HWND owner, std::vector<std::wstring>& out) {
    IFileOpenDialog* dlg = nullptr;
    if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dlg))))
        return false;
    DWORD opts = 0;
    dlg->GetOptions(&opts);
    dlg->SetOptions(opts | FOS_ALLOWMULTISELECT | FOS_FORCEFILESYSTEM | FOS_FILEMUSTEXIST);
    dlg->SetTitle(L"Add mod files (.vpk, .zip, .7z, .rar)");
    COMDLG_FILTERSPEC spec[] = {{L"Mod files (*.vpk, *.zip, *.7z, *.rar)", L"*.vpk;*.zip;*.7z;*.rar"},
                                {L"All files", L"*.*"}};
    dlg->SetFileTypes(2, spec);
    dlg->SetFileTypeIndex(1);
    PWSTR dl = nullptr;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Downloads, 0, nullptr, &dl))) {
        IShellItem* item = nullptr;
        if (SUCCEEDED(SHCreateItemFromParsingName(dl, nullptr, IID_PPV_ARGS(&item)))) {
            dlg->SetDefaultFolder(item);
            item->Release();
        }
        CoTaskMemFree(dl);
    }
    bool ok = false;
    if (SUCCEEDED(dlg->Show(owner))) {
        IShellItemArray* arr = nullptr;
        if (SUCCEEDED(dlg->GetResults(&arr))) {
            DWORD n = 0;
            arr->GetCount(&n);
            for (DWORD i = 0; i < n; ++i) {
                IShellItem* it = nullptr;
                if (FAILED(arr->GetItemAt(i, &it))) continue;
                PWSTR p = nullptr;
                if (SUCCEEDED(it->GetDisplayName(SIGDN_FILESYSPATH, &p))) {
                    out.push_back(p);
                    CoTaskMemFree(p);
                    ok = true;
                }
                it->Release();
            }
            arr->Release();
        }
    }
    dlg->Release();
    return ok;
}

// ---- game folder ---------------------------------------------------------------------------------------
void setGameDir(const fs::path& dir) {
    g_gameDir = dir;
    g_pathOk = true;
    SetWindowTextW(g_pathLabel, (dir / "platform").wstring().c_str());
    setBusy(false);
}

void saveConfigNow() { saveConfig(configFilePath(), g_cfg); }

void useGameDir(const fs::path& dir, const wchar_t* how) {
    setGameDir(dir);
    g_cfg["l4d2_path"] = dir.u8string();
    saveConfigNow();
    appendLog(std::wstring(how) + L": " + dir.wstring());
    appendLog(L"Platform folder: " + (dir / "platform").wstring());
    fs::path vpkExe = findVpkExe(dir);
    if (vpkExe.empty())
        appendLog(L"[WARNING] vpk.exe was not found at " + (dir / "bin" / "vpk.exe").wstring() +
                  L" - installing will fail until it exists (verify game files in Steam).");
    else
        appendLog(L"Using vpk.exe: " + vpkExe.wstring());
}

void loadSaved() {
    g_cfg = loadConfig(configFilePath());
    if (g_cfg.count("steam_username")) SetWindowTextW(g_user, widen(g_cfg["steam_username"]).c_str());
    if (g_cfg.count("l4d2_path")) {
        fs::path p = resolveGameDir(fs::u8path(g_cfg["l4d2_path"]));
        if (!p.empty()) {
            setGameDir(p);
            appendLog(L"Loaded saved platform folder successfully.");
            return;
        }
    }
    appendLog(L"Searching for Left 4 Dead 2...");
    auto found = findGameDirs();
    if (!found.empty()) {
        useGameDir(found.front(), L"Auto-detected");
        return;
    }
    appendLog(L"Could not find it automatically. Click \"Find L4D2 Platform Folder\" and select it.");
}

void onSelectDir() {
    fs::path start;
    std::error_code ec;
    if (!g_gameDir.empty()) {
        start = g_gameDir / "platform";
    } else {
        auto found = findGameDirs();
        if (!found.empty()) start = found.front() / "platform";
    }
    if (!start.empty() && !fs::is_directory(start, ec)) start = start.parent_path();

    std::wstring picked;
    if (!pickFolder(g_wnd, start, picked)) return;
    fs::path dir = resolveGameDir(fs::path(picked));
    if (dir.empty()) {
        MessageBoxW(g_wnd,
                    (L"That doesn't look like the platform folder.\n\nYou selected:\n" + picked +
                     L"\n\nSelect the folder named 'platform' inside Left 4 Dead 2, e.g.\n"
                     L"...\\steamapps\\common\\Left 4 Dead 2\\platform")
                        .c_str(),
                    L"Platform folder not found", MB_OK | MB_ICONERROR);
        return;
    }
    useGameDir(dir, L"Verified and saved");
}


// ---- help / FAQ window ----------------------------------------------------------------------------
const wchar_t* kHelpText =
L"HOW TO USE\r\n"
L"\r\n"
L"1. Find the platform folder.\r\n"
L"   The app looks for Left 4 Dead 2 automatically. If it can't, click \"Find L4D2 Platform Folder...\" and pick the\r\n"
L"   \"platform\" folder inside your Left 4 Dead 2 install (usually ...\\steamapps\\common\\Left 4 Dead 2\\platform).\r\n"
L"\r\n"
L"2. Add your mods.\r\n"
L"   - Steam Workshop: paste a link or ID into the box and press Enter. Collections are expanded into their items.\r\n"
L"   - Other sites (GameBanana, GameMaps, ModDB): download the file, then drop it onto the window or use Add Files.\r\n"
L"     .vpk, .zip, .7z and .rar files are supported.\r\n"
L"   Click a mod in the list to see its description.\r\n"
L"\r\n"
L"3. Enter your Steam account name (only needed for Workshop items).\r\n"
L"   SteamCMD will open its own window and ask for your password and Steam Guard code. The app never sees or saves them.\r\n"
L"\r\n"
L"4. Click Install.\r\n"
L"   The app downloads and extracts every mod, merges them into a pak01_dir folder inside platform, and packs it\r\n"
L"   with vpk.exe into pak01_dir.vpk. Start the game and join a Versus server.\r\n"
L"\r\n"
L"5. Delete / Disable / Restore Addons: reverts to a clean game (keeping a backup) or restores your mods. It can also delete ALL\r\n"
L"   mod PAKs, including the backup, from your computer (you must paste the links and install again to get them back).\r\n"
L"   Do this before joining competitive servers.\r\n"
L"\r\n"
L"\r\n"
L"FAQ\r\n"
L"\r\n"
L"Q: Why does it need my Steam account?\r\n"
L"A: Workshop downloads go through SteamCMD, which needs an account that owns Left 4 Dead 2. Items from other sites don't need one.\r\n"
L"\r\n"
L"Q: Is my password stored?\r\n"
L"A: No. You type it into SteamCMD's own window. Only your account name is saved.\r\n"
L"\r\n"
L"Q: Will this work on any Versus server?\r\n"
L"A: Mods packed into pak01_dir load on your own game. Servers that check file consistency may still refuse some mods.\r\n"
L"\r\n"
L"Q: How do I play on a competitive server?\r\n"
L"A: Click Delete / Disable / Restore Addons and choose Delete ALL mod PAKs. This removes the PAKs from your computer, so to use addons again you paste the links and install again.\r\n"
L"\r\n"
L"Q: Do I lose my old mods when I install again?\r\n"
L"A: You choose. Merge keeps what is already in pak01_dir and adds the new mods. Replace starts fresh. The old pack is\r\n"
L"   only replaced after the new one is built successfully.\r\n"
L"\r\n"
L"Q: A Workshop link was skipped. Why?\r\n"
L"A: It may be private or deleted, or belong to a different game. The activity log says which.\r\n"
L"\r\n"
L"Q: Can I install a whole Workshop collection?\r\n"
L"A: Yes. Paste the collection link and every item in it is added to the list.\r\n"
L"\r\n"
L"Q: The game updated and my mods stopped working.\r\n"
L"A: A game update can overwrite pak01_dir.vpk. Just click Install again.\r\n"
;

LRESULT CALLBACK HelpProc(HWND h, UINT msg, WPARAM w, LPARAM l) {
    static HWND ed = nullptr;
    switch (msg) {
        case WM_CREATE: {
            ed = CreateWindowExW(0, L"EDIT", kHelpText,
                                 WS_CHILD | WS_VISIBLE | WS_VSCROLL | ES_MULTILINE | ES_READONLY | ES_AUTOVSCROLL,
                                 0, 0, 10, 10, h, nullptr, GetModuleHandleW(nullptr), nullptr);
            SendMessageW(ed, WM_SETFONT, (WPARAM)g_fBase, TRUE);
            SendMessageW(ed, EM_SETMARGINS, EC_LEFTMARGIN | EC_RIGHTMARGIN, MAKELPARAM(S(16), S(16)));
            SetWindowTheme(ed, L"DarkMode_Explorer", nullptr);
            return 0;
        }
        case WM_SIZE:
            if (ed) MoveWindow(ed, 0, 0, LOWORD(l), HIWORD(l), TRUE);
            return 0;
        case WM_CTLCOLORSTATIC:
        case WM_CTLCOLOREDIT: {
            HDC dc = (HDC)w;
            SetTextColor(dc, C_TEXT);
            SetBkColor(dc, C_INPUT);
            return (LRESULT)g_brInput;
        }
        case WM_SETFOCUS:
            if (ed) SetFocus(ed);
            return 0;
        case WM_CLOSE:
            DestroyWindow(h);
            return 0;
    }
    return DefWindowProcW(h, msg, w, l);
}

void showHelp() {
    static HWND win = nullptr;
    if (win && IsWindow(win)) {
        SetForegroundWindow(win);
        return;
    }
    static bool reg = false;
    if (!reg) {
        WNDCLASSW wc{};
        wc.lpfnWndProc = HelpProc;
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.hbrBackground = g_brInput;
        wc.lpszClassName = L"L4D2HelpWnd";
        wc.hIcon = LoadIconW(wc.hInstance, MAKEINTRESOURCEW(1));
        RegisterClassW(&wc);
        reg = true;
    }
    RECT pr;
    GetWindowRect(g_wnd, &pr);
    win = CreateWindowExW(0, L"L4D2HelpWnd", L"Help / FAQ", WS_OVERLAPPEDWINDOW, pr.left + S(30), pr.top + S(30),
                          pr.right - pr.left, pr.bottom - pr.top, g_wnd, nullptr, GetModuleHandleW(nullptr), nullptr);
    BOOL dark = TRUE;
    if (HMODULE dwm = LoadLibraryW(L"dwmapi.dll")) {
        using Fn = HRESULT(WINAPI*)(HWND, DWORD, LPCVOID, DWORD);
        if (auto fn = (Fn)GetProcAddress(dwm, "DwmSetWindowAttribute"))
            if (FAILED(fn(win, 20, &dark, sizeof dark))) fn(win, 19, &dark, sizeof dark);
    }
    ShowWindow(win, SW_SHOW);
}

// ---- adding Workshop links / collections -----------------------------------------------------------------
void onAddFromText() {
    if (g_busy) return;
    std::string text = narrow(getText(g_urls));
    for (char& c : text) if (c == ' ' || c == '\t' || c == ',') c = '\n';
    if (parseModIds(text).empty()) text = narrow(clipboardText());
    auto ids = parseModIds(text);
    if (ids.empty()) {
        MessageBoxW(g_wnd,
                    L"No Steam Workshop links or IDs found.\n\nCopy links like\n"
                    L"https://steamcommunity.com/sharedfiles/filedetails/?id=1234567890\n"
                    L"(items or collections) and click Add Links.\n\nFiles from other sites: use Add Files.",
                    L"Nothing to add", MB_OK | MB_ICONINFORMATION);
        return;
    }
    setBusy(true);
    setStatus(L"Looking up " + std::to_wstring(ids.size()) + L" link(s) on Steam...", 0);

    std::thread([ids]() {
        auto* res = new AddResult;
        std::vector<WorkshopInfo> infos;
        std::string err;
        bool online = fetchWorkshopInfo(ids, infos, err);
        std::map<std::string, WorkshopInfo> info;
        for (auto& i : infos) info[i.id] = i;
        if (!online)
            res->notes.push_back("Could not reach Steam (" + err +
                                 ") - items were added without names and collections can't be expanded.");
        std::set<std::string> seen;
        std::function<void(const std::string&, int)> visit = [&](const std::string& id, int depth) {
            if (!seen.insert(id).second) return;
            auto it = info.find(id);
            if (it == info.end()) {
                ModSource m;
                m.id = id;
                res->mods.push_back(m);
                return;
            }
            const WorkshopInfo& w = it->second;
            if (!w.found) {
                res->notes.push_back("ID " + id + " was not found on Steam (private or deleted?) - skipped.");
                return;
            }
            if (w.appId != 0 && w.appId != 550) {
                res->notes.push_back("\"" + w.title + "\" (" + id + ") is for a different game - skipped.");
                return;
            }
            if (w.isCollection()) {
                if (depth >= 2) return;
                std::vector<std::string> kids;
                std::string e2;
                if (!fetchCollectionChildren(id, kids, e2)) {
                    res->notes.push_back("Could not read collection " + id + ": " + e2);
                    return;
                }
                std::vector<WorkshopInfo> kinfo;
                std::string e3;
                if (fetchWorkshopInfo(kids, kinfo, e3))
                    for (auto& k : kinfo) info[k.id] = k;
                res->notes.push_back("Collection \"" + w.title + "\": " + std::to_string(kids.size()) + " item(s).");
                for (auto& k : kids) visit(k, depth + 1);
                return;
            }
            ModSource m;
            m.id = id;
            m.title = w.title;
            m.desc = w.desc;
            m.fileSize = w.fileSize;
            res->mods.push_back(m);
        };
        for (auto& id : ids) visit(id, 0);
        PostMessageW(g_wnd, WM_APP_ADDED, 0, (LPARAM)res);
    }).detach();
}

void onAddFiles() {
    if (g_busy) return;
    std::vector<std::wstring> paths;
    if (pickFiles(g_wnd, paths)) addFiles(paths);
}

void onRemove() {
    if (g_busy) return;
    int n = (int)SendMessageW(g_list, LB_GETSELCOUNT, 0, 0);
    if (n <= 0) return;
    std::vector<int> sel(n);
    SendMessageW(g_list, LB_GETSELITEMS, n, (LPARAM)sel.data());
    std::sort(sel.begin(), sel.end(), std::greater<int>());
    for (int i : sel)
        if (i >= 0 && i < (int)g_items.size()) g_items.erase(g_items.begin() + i);
    refreshList();
}

void onClear() {
    if (g_busy || g_items.empty()) return;
    g_items.clear();
    refreshList();
    setStatus(L"Ready", 0);
}

void openSite(const wchar_t* url) { ShellExecuteW(g_wnd, L"open", url, nullptr, nullptr, SW_SHOWNORMAL); }

// ---- install -----------------------------------------------------------------------------------------------
void onInstall() {
    if (g_busy || g_gameDir.empty()) return;
    if (g_items.empty()) {
        MessageBoxW(g_wnd, L"The mod list is empty. Add a Workshop link, ID or file first.", L"Nothing to install",
                    MB_OK | MB_ICONINFORMATION);
        return;
    }
    InstallOptions opt;
    opt.l4d2Dir = g_gameDir;
    bool anyWorkshop = false;
    for (const auto& it : g_items) {
        opt.mods.push_back(it.src);
        anyWorkshop = anyWorkshop || it.src.isWorkshop();
    }
    if (anyWorkshop) {
        opt.username = narrow(getText(g_user));
        while (!opt.username.empty() && opt.username.back() == ' ') opt.username.pop_back();
        if (opt.username.empty()) {
            MessageBoxW(g_wnd, L"Please enter your Steam username.\n\nThe account MUST own Left 4 Dead 2.",
                        L"Steam username required", MB_OK | MB_ICONWARNING);
            SetFocus(g_user);
            return;
        }
    }

    if (fs::exists(platformVpk(g_gameDir))) {
        int r = MessageBoxW(g_wnd,
                            L"An existing 'pak01_dir.vpk' was detected in your platform folder.\n\n"
                            L"Yes  = Merge your new addons into the existing ones\n"
                            L"No   = Replace it entirely with a new mod pack\n"
                            L"Cancel = Stop",
                            L"Existing Mod Pack Detected", MB_YESNOCANCEL | MB_ICONQUESTION);
        if (r == IDCANCEL) {
            appendLog(L"Install cancelled by user selection.");
            return;
        }
        opt.mode = (r == IDYES) ? PackMode::Merge : PackMode::Replace;
    }

    if (anyWorkshop) {
        if (MessageBoxW(g_wnd,
                        L"A SteamCMD window will open now.\n\n"
                        L"Type your Steam password there when asked (it is never stored by this app).\n"
                        L"If your account uses Steam Guard, check your Steam mobile app or email and "
                        L"enter the code in that same window.",
                        L"Steam login", MB_OKCANCEL | MB_ICONINFORMATION) != IDOK) {
            appendLog(L"Install cancelled.");
            return;
        }
        g_cfg["steam_username"] = opt.username;
        saveConfigNow();
    }

    for (auto& it : g_items) {
        it.state = ModState::Queued;
        it.note.clear();
    }
    InvalidateRect(g_list, nullptr, TRUE);
    setStatus(L"Starting...", 0);
    setBusy(true);
    opt.progress = [](const Progress& p) {
        PostMessageW(g_wnd, WM_APP_PROGRESS, 0, (LPARAM) new Progress(p));
    };

    std::thread([opt, anyWorkshop]() mutable {
        auto log = [](const std::string& m) { postLog(m); };
        std::string error;
        bool ok = false;
        if (anyWorkshop) {
            opt.steamcmd = ensureSteamcmd(log);
            if (opt.steamcmd.empty())
                error = "SteamCMD could not be found or installed automatically.\n\nOpen Command Prompt and run:\n"
                        "winget install Valve.SteamCMD";
        }
        if (error.empty()) ok = installMods(opt, log, error);
        std::string msg = ok ? "All selected mods compiled and installed successfully!" : error;
        PostMessageW(g_wnd, WM_APP_DONE, ok, (LPARAM) new std::wstring(widen(msg)));
    }).detach();
}

// Permanently deletes every mod PAK (active + backup). The caller has already shown the confirmation.
void deleteAllPaksNow() {
    int removed = 0;
    std::string err;
    if (deleteAllModpacks(g_gameDir, removed, err)) {
        appendLog(L"Deleted all mod PAKs (" + std::to_wstring(removed) + L" item(s)). Game is now clean vanilla. Paste the links again to reinstall addons.");
        setStatus(L"All mod PAKs deleted - safe for competitive servers", 0);
        MessageBoxW(g_wnd,
                    removed > 0 ? L"All mod PAKs were deleted from your computer (active and backup). Your game is clean vanilla.\n\nTo use addons again, paste their links and install them again."
                                : L"There were no mod PAKs to delete. Your game is already clean vanilla.",
                    L"PAKs Deleted", MB_OK | MB_ICONINFORMATION);
    } else {
        MessageBoxW(g_wnd, widen(err).c_str(), L"Error", MB_OK | MB_ICONERROR);
    }
}

const wchar_t* kDeleteWarn =
    L"This permanently deletes ALL mod PAKs from your computer - the active pak01_dir.vpk and its backup. "
    L"It cannot be undone, and if you want your addons again you will need to paste their links and install them again. "
    L"We recommend it if you plan to play on a competitive server.";

enum { CH_DISABLE = 1001, CH_DELETE, CH_RESTORE };

static HRESULT CALLBACK ChoiceCb(HWND hwnd, UINT msg, WPARAM, LPARAM, LONG_PTR data) {
    if (msg == TDN_DIALOG_CONSTRUCTED) {
        int state = (int)data;  // 0 modded, 1 vanilla+backup
        SendMessageW(hwnd, TDM_ENABLE_BUTTON, CH_DISABLE, state == 0);
        SendMessageW(hwnd, TDM_ENABLE_BUTTON, CH_RESTORE, state == 1);
    }
    return S_OK;
}

// Shows Disable / Delete / Restore / Cancel. Returns CH_* or 0 for cancel.
int askAddonAction(VanillaState st) {
    TASKDIALOG_BUTTON btns[] = {
        {CH_DISABLE, L"Disable\nTurn addons off but keep a backup, so you can restore them later"},
        {CH_DELETE, L"Delete\nPermanently remove ALL mod PAKs (active + backup) from your computer. "
                    L"To get addons back you must paste the links and install again. "
                    L"Recommended if you plan to play on a competitive server"},
        {CH_RESTORE, L"Restore\nTurn your backed up addons back on"},
    };
    TASKDIALOGCONFIG cfg{};
    cfg.cbSize = sizeof cfg;
    cfg.hwndParent = g_wnd;
    cfg.dwFlags = TDF_USE_COMMAND_LINKS | TDF_ALLOW_DIALOG_CANCELLATION;
    cfg.dwCommonButtons = TDCBF_CANCEL_BUTTON;
    cfg.pszWindowTitle = L"Delete / Disable / Restore Addons";
    cfg.pszMainInstruction = st == VanillaState::Modded ? L"Your addons are currently ON"
                                                        : L"Your addons are currently OFF (backup found)";
    cfg.pszMainIcon = TD_INFORMATION_ICON;
    cfg.pButtons = btns;
    cfg.cButtons = 3;
    cfg.nDefaultButton = IDCANCEL;
    cfg.pfCallback = ChoiceCb;
    cfg.lpCallbackData = (LONG_PTR)(st == VanillaState::Modded ? 0 : 1);
    int pressed = 0;
    // resolved at run time so the app still starts if comctl32 v6 is somehow not active
    using TdFn = HRESULT(WINAPI*)(const TASKDIALOGCONFIG*, int*, int*, BOOL*);
    TdFn td = nullptr;
    if (HMODULE cc = GetModuleHandleW(L"comctl32.dll")) td = (TdFn)GetProcAddress(cc, "TaskDialogIndirect");
    if (!td || FAILED(td(&cfg, &pressed, nullptr, nullptr))) {
        // fallback: plain message box (Yes = disable/restore, No = delete)
        bool mod = st == VanillaState::Modded;
        int c = MessageBoxW(g_wnd,
                            mod ? L"YES - Disable addons (keeps a backup)\nNO - Delete ALL mod PAKs from your computer\nCANCEL - nothing"
                                : L"YES - Restore addons from backup\nNO - Delete ALL mod PAKs from your computer\nCANCEL - nothing",
                            L"Delete / Disable / Restore Addons", MB_YESNOCANCEL | MB_ICONQUESTION);
        if (c == IDYES) return mod ? CH_DISABLE : CH_RESTORE;
        return c == IDNO ? CH_DELETE : 0;
    }
    return (pressed == CH_DISABLE || pressed == CH_DELETE || pressed == CH_RESTORE) ? pressed : 0;
}

bool confirmDelete() {
    return MessageBoxW(g_wnd, (std::wstring(kDeleteWarn) + L"\n\nDelete them now?").c_str(), L"Delete All PAKs?",
                       MB_YESNO | MB_ICONWARNING | MB_DEFBUTTON2) == IDYES;
}

void onVanilla() {
    if (g_busy || g_gameDir.empty()) return;
    std::string err;
    VanillaState st = vanillaState(g_gameDir);
    if (st == VanillaState::VanillaNoBackup) {
        MessageBoxW(g_wnd, L"No custom mod packs were detected in your platform directory.", L"Already Vanilla",
                    MB_OK | MB_ICONINFORMATION);
        return;
    }
    switch (askAddonAction(st)) {
        case CH_DELETE:
            if (confirmDelete()) deleteAllPaksNow();
            break;
        case CH_DISABLE: {
            bool overwrite = false;
            if (fs::exists(platformBackup(g_gameDir))) {
                if (MessageBoxW(g_wnd,
                                L"A previous backup already exists. Do you want to overwrite it with your "
                                L"current mod pack?",
                                L"Backup Overwrite", MB_YESNO | MB_ICONQUESTION) != IDYES)
                    return;
                overwrite = true;
            }
            if (disableModpack(g_gameDir, overwrite, err)) {
                appendLog(L"Success: Moved modpack to 'pak01_dir.vpk.backup'. Addons are now disabled.");
                setStatus(L"Addons disabled (mod pack backed up)", 0);
                MessageBoxW(g_wnd, L"Addons disabled! Your mod pack was backed up, so you can restore it later.",
                            L"Addons Disabled", MB_OK | MB_ICONINFORMATION);
            } else {
                MessageBoxW(g_wnd, widen(err).c_str(), L"Error", MB_OK | MB_ICONERROR);
            }
            break;
        }
        case CH_RESTORE:
            if (restoreModpack(g_gameDir, err)) {
                appendLog(L"Success: Restored 'pak01_dir.vpk' from backup.");
                setStatus(L"Addons restored from backup", 0);
                MessageBoxW(g_wnd, L"Your addons have been restored!", L"Addons Restored", MB_OK | MB_ICONINFORMATION);
            } else {
                MessageBoxW(g_wnd, widen(err).c_str(), L"Error", MB_OK | MB_ICONERROR);
            }
            break;
        default: break;
    }
}

// ---- window / layout -------------------------------------------------------------------------------------------
HFONT mkFont(int px, int weight, const wchar_t* face) {
    return CreateFontW(-S(px), 0, 0, 0, weight, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, face);
}

HWND mkCtl(const wchar_t* cls, const wchar_t* text, DWORD style, int id, DWORD ex = 0) {
    return CreateWindowExW(ex, cls, text, WS_CHILD | WS_VISIBLE | style, 0, 0, 10, 10, g_wnd,
                           (HMENU)(INT_PTR)id, g_inst, nullptr);
}
HWND mkLabel(const wchar_t* text, int kind, bool onCard) {
    HWND h = mkCtl(L"STATIC", text, SS_LEFT | SS_NOPREFIX | (kind == 3 ? SS_PATHELLIPSIS : 0), -1);
    g_labels[h] = {kind, onCard};
    SendMessageW(h, WM_SETFONT, (WPARAM)(kind == 1 ? g_fSection : kind == 2 ? g_fSmall : g_fBase), TRUE);
    return h;
}
HWND mkBtn(const wchar_t* text, int id, int kind, bool onCard = true) {
    HWND h = mkCtl(L"BUTTON", text, BS_OWNERDRAW | WS_TABSTOP, id);
    g_btns[h] = {kind, onCard};
    SetWindowSubclass(h, BtnProc, 1, 0);
    return h;
}
HWND mkEdit(DWORD style, int id) {
    HWND h = mkCtl(L"EDIT", L"", style, id);
    SendMessageW(h, WM_SETFONT, (WPARAM)g_fBase, TRUE);
    SendMessageW(h, EM_SETMARGINS, EC_LEFTMARGIN | EC_RIGHTMARGIN, MAKELPARAM(S(8), S(8)));
    SetWindowTheme(h, L"DarkMode_Explorer", nullptr);
    return h;
}

HWND g_lbl[8];  // static labels needing layout

void mv(HWND h, int x, int y, int w, int hh) { MoveWindow(h, S(x), S(y), S(w), S(hh), TRUE); }
RECT lrect(int x, int y, int w, int h) { return RECT{S(x), S(y), S(x + w), S(y + h)}; }

void layout() {
    if (!g_wnd || !g_select) return;
    RECT rc;
    GetClientRect(g_wnd, &rc);
    int W = U(rc.right), H = U(rc.bottom);
    const int M = 24, GAP = 12, HEADER = 76;
    int btnY = H - 18 - 44;
    int statusY = btnY - 10 - 20;
    int progY = statusY - 6 - 10;
    int top = HEADER + 16, bottom = progY - 16;
    int CH = bottom - top;
    const int LW = 440;
    int rx = M + LW + 16, RW = W - rx - M;

    g_cards.clear();
    // ---- left column: settings, find-more, activity log
    int aY = top, aH = 160, cH = 104;
    int cY = aY + aH + GAP;
    int lY = cY + cH + GAP, lH = bottom - lY;
    g_cards.push_back(lrect(M, aY, LW, aH));
    g_cards.push_back(lrect(M, cY, LW, cH));
    g_cards.push_back(lrect(M, lY, LW, lH));
    int ix = M + 16, iw = LW - 32;

    mv(g_lbl[0], ix, aY + 12, iw, 16);
    mv(g_select, ix, aY + 32, iw, 32);
    mv(g_pathLabel, ix, aY + 70, iw, 18);
    mv(g_lbl[1], ix, aY + 98, iw, 16);
    mv(g_user, ix + 1, aY + 119, iw - 2, 26);

    mv(g_lbl[4], ix, cY + 12, iw, 16);
    int bw = (iw - 24) / 4;
    for (int i = 0; i < 4; ++i) mv(g_siteBtns[i], ix + i * (bw + 8), cY + 32, bw, 34);
    mv(g_lbl[5], ix, cY + 32 + 34 + 8, iw, 16);

    mv(g_lbl[6], ix, lY + 12, iw, 16);
    mv(g_log, ix + 1, lY + 33, iw - 2, std::max(40, lH - 33 - 12) - 2);

    // ---- right column: one mods box
    g_cards.push_back(lrect(rx, top, RW, CH));
    int rix = rx + 16, riw = RW - 32;
    mv(g_modsLabel, rix, top + 12, riw, 16);
    int rbY = top + CH - 12 - 34;
    const int DH = 120;
    mv(g_urls, rix + 1, top + 33, riw - 2, 28);
    int lTop = top + 33 + 28 + 8;
    int dTop = rbY - 8 - DH;
    mv(g_list, rix + 1, lTop, riw - 2, std::max(60, dTop - 8 - lTop) - 2);
    mv(g_detail, rix + 1, dTop, riw - 2, DH - 2);
    int q = (riw - 24) / 4;
    mv(g_add, rix, rbY, q, 34);
    mv(g_addFiles, rix + (q + 8), rbY, q, 34);
    mv(g_remove, rix + 2 * (q + 8), rbY, q, 34);
    mv(g_clear, rix + 3 * (q + 8), rbY, q, 34);

    // ---- bottom
    g_progRect = lrect(M, progY, W - 2 * M, 10);
    g_statusRect = lrect(M, statusY, W - 2 * M, 20);
    int instW = (W - 2 * M) * 66 / 100;
    mv(g_install, M, btnY, instW, 44);
    mv(g_help, W - 24 - 84, 42, 84, 28);
    mv(g_vanilla, M + instW + 12, btnY, W - 2 * M - instW - 12, 44);
    InvalidateRect(g_wnd, nullptr, FALSE);
}

void createControls() {
    g_fBase = mkFont(15, FW_NORMAL, L"Segoe UI");
    g_fBold = mkFont(15, FW_SEMIBOLD, L"Segoe UI");
    g_fSection = mkFont(12, FW_SEMIBOLD, L"Segoe UI");
    g_fSmall = mkFont(13, FW_NORMAL, L"Segoe UI");
    g_fTitle = mkFont(26, FW_SEMIBOLD, L"Segoe UI");
    g_fSub = mkFont(14, FW_NORMAL, L"Segoe UI");
    g_fMono = mkFont(13, FW_NORMAL, L"Consolas");
    g_brBg = CreateSolidBrush(C_BG);
    g_brPanel = CreateSolidBrush(C_PANEL);
    g_brInput = CreateSolidBrush(C_INPUT);

    g_lbl[0] = mkLabel(L"PLATFORM FOLDER", 1, true);
    g_select = mkBtn(L"Find L4D2 Platform Folder...", ID_SELECT_DIR, 0);
    g_pathLabel = mkLabel(L"No platform folder selected", 3, true);
    g_lbl[1] = mkLabel(L"STEAM ACCOUNT  (only needed for Workshop items)", 1, true);
    g_user = mkEdit(ES_AUTOHSCROLL | WS_TABSTOP, ID_USERNAME);

    g_add = mkBtn(L"Add Links", ID_ADD, 1);
    g_addFiles = mkBtn(L"Add Files...", ID_ADDFILES, 0);

    g_lbl[4] = mkLabel(L"FIND MORE MODS  (opens your browser)", 1, true);
    g_siteBtns[0] = mkBtn(L"Workshop", ID_SITE_WORKSHOP, 0);
    g_siteBtns[1] = mkBtn(L"GameBanana", ID_SITE_GB, 0);
    g_siteBtns[2] = mkBtn(L"GameMaps", ID_SITE_GM, 0);
    g_siteBtns[3] = mkBtn(L"ModDB", ID_SITE_MDB, 0);
    g_help = mkBtn(L"Help / FAQ", ID_HELP, 0, false);
    g_lbl[5] = mkLabel(L"Download there, then drop the file onto this window.", 2, true);

    g_urls = mkEdit(ES_AUTOHSCROLL | WS_TABSTOP, ID_URLS);
    SendMessageW(g_urls, EM_LIMITTEXT, 0, 0);  // no character limit
    SendMessageW(g_urls, EM_SETCUEBANNER, TRUE, (LPARAM)L"Paste a Workshop link or ID here, then press Enter");
    SetWindowSubclass(g_urls, UrlProc, 3, 0);
    g_detail = mkEdit(ES_MULTILINE | ES_READONLY | ES_AUTOVSCROLL | WS_VSCROLL, ID_DETAIL);
    SetWindowTextW(g_detail, L"Select a mod to see its details.");
    g_modsLabel = mkLabel(L"MODS TO INSTALL  (0)", 1, true);
    g_list = mkCtl(L"LISTBOX", L"", LBS_OWNERDRAWFIXED | LBS_EXTENDEDSEL | LBS_NOINTEGRALHEIGHT | LBS_NOTIFY |
                                        WS_VSCROLL | WS_TABSTOP,
                   ID_LIST);
    SendMessageW(g_list, WM_SETFONT, (WPARAM)g_fBase, TRUE);
    SetWindowTheme(g_list, L"DarkMode_Explorer", nullptr);
    SetWindowSubclass(g_list, ListProc, 2, 0);
    g_remove = mkBtn(L"Remove Selected", ID_REMOVE, 0);
    g_clear = mkBtn(L"Clear List", ID_CLEAR, 0);

    g_lbl[6] = mkLabel(L"ACTIVITY LOG", 1, true);
    g_log = mkEdit(ES_MULTILINE | ES_READONLY | ES_AUTOVSCROLL | WS_VSCROLL, ID_LOG);
    SendMessageW(g_log, WM_SETFONT, (WPARAM)g_fMono, TRUE);

    g_install = mkBtn(L"Download, Pack & Install", ID_INSTALL, 1, false);
    g_vanilla = mkBtn(L"Delete / Disable / Restore Addons", ID_VANILLA, 2, false);

    SendMessageW(g_list, LB_SETITEMHEIGHT, 0, S(48));
    layout();
    setBusy(false);
    refreshList();
}

LRESULT CALLBACK WndProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    switch (m) {
        case WM_CREATE: {
            g_wnd = h;
            HDC sdc = GetDC(nullptr);
            g_dpi = GetDeviceCaps(sdc, LOGPIXELSX);
            ReleaseDC(nullptr, sdc);
            BOOL dark = TRUE;
            if (HMODULE dwm = LoadLibraryW(L"dwmapi.dll")) {
                using Fn = HRESULT(WINAPI*)(HWND, DWORD, LPCVOID, DWORD);
                if (auto fn = (Fn)GetProcAddress(dwm, "DwmSetWindowAttribute")) {
                    if (FAILED(fn(h, 20, &dark, sizeof dark))) fn(h, 19, &dark, sizeof dark);
                }
            }
            DragAcceptFiles(h, TRUE);
            createControls();
            loadSaved();
            return 0;
        }
        case WM_SIZE:
            layout();
            return 0;
        case WM_GETMINMAXINFO: {
            RECT r{0, 0, S(940), S(650)};
            AdjustWindowRect(&r, (DWORD)GetWindowLongPtrW(h, GWL_STYLE), FALSE);
            auto* mm = (MINMAXINFO*)l;
            mm->ptMinTrackSize.x = r.right - r.left;
            mm->ptMinTrackSize.y = r.bottom - r.top;
            return 0;
        }
        case WM_ERASEBKGND:
            return 1;
        case WM_PAINT: {
            PAINTSTRUCT ps;
            HDC dc = BeginPaint(h, &ps);
            RECT rc;
            GetClientRect(h, &rc);
            paintAll(dc, rc.right, rc.bottom);
            EndPaint(h, &ps);
            return 0;
        }
        case WM_CTLCOLOREDIT: {
            HDC dc = (HDC)w;
            SetTextColor(dc, C_TEXT);
            SetBkColor(dc, C_INPUT);
            return (LRESULT)g_brInput;
        }
        case WM_CTLCOLORLISTBOX: {
            HDC dc = (HDC)w;
            SetTextColor(dc, C_TEXT);
            SetBkColor(dc, C_INPUT);
            return (LRESULT)g_brInput;
        }
        case WM_CTLCOLORSTATIC: {
            HDC dc = (HDC)w;
            HWND c = (HWND)l;
            if (c == g_log || c == g_detail) {
                SetTextColor(dc, RGB(176, 208, 186));
                SetBkColor(dc, C_INPUT);
                return (LRESULT)g_brInput;
            }
            auto it = g_labels.find(c);
            LabelInfo li = it != g_labels.end() ? it->second : LabelInfo{0, true};
            COLORREF col = C_TEXT;
            if (li.kind == 1 || li.kind == 2) col = C_MUTED;
            if (li.kind == 3) col = g_pathOk ? RGB(150, 214, 170) : C_MUTED;
            SetTextColor(dc, col);
            SetBkColor(dc, li.onCard ? C_PANEL : C_BG);
            return (LRESULT)(li.onCard ? g_brPanel : g_brBg);
        }
        case WM_MEASUREITEM: {
            auto* mi = (MEASUREITEMSTRUCT*)l;
            if (mi->CtlType == ODT_LISTBOX) {
                mi->itemHeight = S(48);
                return TRUE;
            }
            break;
        }
        case WM_DRAWITEM: {
            auto* di = (DRAWITEMSTRUCT*)l;
            if (di->CtlType == ODT_BUTTON) drawButton(di);
            else if (di->CtlType == ODT_LISTBOX) drawListItem(di);
            return TRUE;
        }
        case WM_COMMAND:
            if (LOWORD(w) == ID_LIST && HIWORD(w) == LBN_SELCHANGE) updateDetail();
            if (HIWORD(w) == BN_CLICKED) {
                switch (LOWORD(w)) {
                    case ID_SELECT_DIR: onSelectDir(); break;
                    case ID_ADD: onAddFromText(); break;
                    case ID_ADDFILES: onAddFiles(); break;
                    case ID_REMOVE: onRemove(); break;
                    case ID_CLEAR: onClear(); break;
                    case ID_INSTALL: onInstall(); break;
                    case ID_VANILLA: onVanilla(); break;
                    case ID_SITE_WORKSHOP: openSite(L"https://steamcommunity.com/app/550/workshop/"); break;
                    case ID_SITE_GB: openSite(L"https://gamebanana.com/mods/games/3456"); break;
                    case ID_SITE_GM: openSite(L"https://www.gamemaps.com/"); break;
                    case ID_HELP: showHelp(); break;
                    case ID_SITE_MDB: openSite(L"https://www.moddb.com/games/left-4-dead-2/addons"); break;
                }
            }
            return 0;
        case WM_DROPFILES: {
            HDROP drop = (HDROP)w;
            UINT n = DragQueryFileW(drop, 0xFFFFFFFF, nullptr, 0);
            std::vector<std::wstring> paths;
            for (UINT i = 0; i < n; ++i) {
                UINT len = DragQueryFileW(drop, i, nullptr, 0);
                std::wstring p(len + 1, L'\0');
                DragQueryFileW(drop, i, p.data(), len + 1);
                p.resize(len);
                paths.push_back(p);
            }
            DragFinish(drop);
            if (!g_busy) addFiles(paths);
            return 0;
        }
        case WM_APP_LOG: {
            std::unique_ptr<std::wstring> s((std::wstring*)l);
            appendLog(*s);
            return 0;
        }
        case WM_APP_PROGRESS: {
            std::unique_ptr<Progress> p((Progress*)l);
            if (p->modIndex >= 0 && p->modIndex < (int)g_items.size()) {
                g_items[p->modIndex].state = p->state;
                if (!p->note.empty()) g_items[p->modIndex].note = p->note;
                InvalidateRect(g_list, nullptr, FALSE);
            }
            if (!p->stage.empty()) g_status = widen(p->stage);
            if (p->fraction >= 0) g_progress = p->fraction;
            invalidateProgress();
            return 0;
        }
        case WM_APP_ADDED: {
            std::unique_ptr<AddResult> r((AddResult*)l);
            int added = 0, dup = 0;
            for (auto& mod : r->mods) {
                if (addItem(mod)) ++added;
                else ++dup;
            }
            for (auto& n : r->notes) appendLog(widen(n));
            refreshList();
            setBusy(false);
            if (added > 0) SetWindowTextW(g_urls, L"");
                    std::wstring s = L"Added " + std::to_wstring(added) + L" mod(s)";
            if (dup) s += L"  (" + std::to_wstring(dup) + L" already in the list)";
            setStatus(s, 0);
            appendLog(s + L".");
            return 0;
        }
        case WM_APP_DONE: {
            std::unique_ptr<std::wstring> s((std::wstring*)l);
            setBusy(false);
            if (w) {
                setStatus(L"Done - saved to platform\\pak01_dir.vpk", 1.0);
                std::wstring full = *s +
                    L"\n\nWARNING: Joining competitive servers with addons installed this way may stop you from "
                    L"joining those servers, or can get you banned outright.\n\n"
                    L"If you plan to play on a competitive server, we recommend deleting all mod PAKs first.\n\n"
                    L"Delete all mod PAKs now? This removes them from your computer for good (active and backup). "
                    L"To use addons again you will need to paste the links and install again.\n"
                    L"Choose No to keep your mods.";
                if (MessageBoxW(h, full.c_str(), L"Done!", MB_YESNO | MB_ICONWARNING | MB_DEFBUTTON2) == IDYES) {
                    deleteAllPaksNow();
                }
            } else {
                std::wstring first = s->substr(0, s->find(L'\n'));
                setStatus(L"Failed: " + first);
                appendLog(L"[ERROR] " + *s);
                MessageBoxW(h, s->c_str(), L"Error", MB_OK | MB_ICONERROR);
            }
            return 0;
        }
        case WM_CLOSE:
            if (g_busy && MessageBoxW(h, L"Work is still running. Quit anyway?", L"Busy",
                                      MB_YESNO | MB_ICONWARNING) != IDYES)
                return 0;
            break;
        case WM_DESTROY:
            PostQuitMessage(0);
            return 0;
    }
    return DefWindowProcW(h, m, w, l);
}

}  // namespace

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE, PWSTR, int show) {
    g_inst = inst;
    OleInitialize(nullptr);
    INITCOMMONCONTROLSEX icc{sizeof icc, ICC_STANDARD_CLASSES | ICC_LISTVIEW_CLASSES};
    InitCommonControlsEx(&icc);

    HDC sdc = GetDC(nullptr);
    g_dpi = GetDeviceCaps(sdc, LOGPIXELSX);
    ReleaseDC(nullptr, sdc);

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof wc;
    wc.lpfnWndProc = WndProc;
    wc.hInstance = inst;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = nullptr;
    wc.hIcon = LoadIconW(inst, MAKEINTRESOURCEW(1));
    wc.hIconSm = (HICON)LoadImageW(inst, MAKEINTRESOURCEW(1), IMAGE_ICON, GetSystemMetrics(SM_CXSMICON),
                                   GetSystemMetrics(SM_CYSMICON), 0);
    wc.lpszClassName = L"L4D2AddonInstallerWnd";
    RegisterClassExW(&wc);

    const DWORD style = WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN;
    // Default client size 1000x700 (logical), shrunk to fit small screens.
    RECT work;
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
    int cw = S(1000), ch = S(700);
    RECT rc{0, 0, cw, ch};
    AdjustWindowRect(&rc, style, FALSE);
    int ww = std::min<int>(rc.right - rc.left, work.right - work.left);
    int wh = std::min<int>(rc.bottom - rc.top, work.bottom - work.top);
    int x = work.left + (work.right - work.left - ww) / 2, y = work.top + (work.bottom - work.top - wh) / 2;

    HWND hwnd = CreateWindowExW(0, wc.lpszClassName, L"L4D2 Platform Installer", style, x, y, ww, wh, nullptr, nullptr,
                                inst, nullptr);
    if (!hwnd) return 1;
    ShowWindow(hwnd, show);
    UpdateWindow(hwnd);

    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        if (!IsDialogMessageW(hwnd, &msg)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }
    OleUninitialize();
    return (int)msg.wParam;
}

#define NOMINMAX
#endif
#include <windows.h>
#include <windowsx.h>
#include <commctrl.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <uxtheme.h>

#include <algorithm>
#include <atomic>
#include <functional>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

#include "core.hpp"

using namespace l4d2;

namespace {

// ---- palette ------------------------------------------------------------------
const COLORREF C_BG = RGB(18, 20, 24);
const COLORREF C_PANEL = RGB(28, 32, 38);
const COLORREF C_INPUT = RGB(20, 23, 28);
const COLORREF C_BORDER = RGB(50, 56, 66);
const COLORREF C_TEXT = RGB(232, 235, 240);
const COLORREF C_MUTED = RGB(138, 146, 158);
const COLORREF C_ACCENT = RGB(67, 185, 106);
const COLORREF C_BLUE = RGB(86, 156, 240);
const COLORREF C_AMBER = RGB(235, 176, 60);
const COLORREF C_RED = RGB(228, 92, 92);

// ---- ids / messages --------------------------------------------------------------
enum : int {
    ID_SELECT_DIR = 101, ID_USERNAME, ID_URLS, ID_DETAIL, ID_ADD, ID_ADDFILES, ID_LIST, ID_REMOVE, ID_CLEAR,
    ID_SITE_WORKSHOP, ID_SITE_GB, ID_SITE_GM, ID_SITE_MDB, ID_HELP, ID_INSTALL, ID_VANILLA, ID_LOG,
};
constexpr UINT WM_APP_LOG = WM_APP + 1;       // lParam = new std::wstring*
constexpr UINT WM_APP_DONE = WM_APP + 2;      // wParam = success, lParam = new std::wstring*
constexpr UINT WM_APP_PROGRESS = WM_APP + 3;  // lParam = new Progress*
constexpr UINT WM_APP_ADDED = WM_APP + 4;     // lParam = new AddResult*

struct AddResult {
    std::vector<ModSource> mods;
    std::vector<std::string> notes;
};

struct Item {
    ModSource src;
    ModState state = ModState::Queued;
    std::string note;
};

struct LabelInfo { int kind; bool onCard; };  // kind: 0 normal, 1 section header, 2 hint, 3 path
struct BtnInfo { int kind; bool onCard; };    // kind: 0 secondary, 1 primary, 2 danger

// ---- state --------------------------------------------------------------------------
HINSTANCE g_inst;
HWND g_detail, g_wnd, g_pathLabel, g_user, g_urls, g_add, g_addFiles, g_list, g_remove, g_clear, g_install,
    g_vanilla, g_log, g_select, g_modsLabel, g_help;
HWND g_siteBtns[4];
HFONT g_fBase, g_fBold, g_fSection, g_fSmall, g_fTitle, g_fSub, g_fMono;
HBRUSH g_brBg, g_brPanel, g_brInput;
int g_dpi = 96;
fs::path g_gameDir;
bool g_pathOk = false;
std::map<std::string, std::string> g_cfg;
std::atomic<bool> g_busy{false};
std::vector<Item> g_items;
std::unordered_map<HWND, LabelInfo> g_labels;
std::unordered_map<HWND, BtnInfo> g_btns;
HWND g_hot = nullptr;
std::vector<RECT> g_cards;  // pixels
RECT g_progRect{}, g_statusRect{};
double g_progress = 0;
std::wstring g_status = L"Ready";

int S(int v) { return MulDiv(v, g_dpi, 96); }
int U(int px) { return MulDiv(px, 96, g_dpi); }  // pixels -> logical

// ---- string helpers ---------------------------------------------------------------------
std::wstring widen(const std::string& s) {
    if (s.empty()) return L"";
    int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0);
    std::wstring w(n, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), w.data(), n);
    return w;
}
std::string narrow(const std::wstring& w) {
    if (w.empty()) return "";
    int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), nullptr, 0, nullptr, nullptr);
    std::string s(n, '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), s.data(), n, nullptr, nullptr);
    return s;
}
std::wstring getText(HWND h) {
    int len = GetWindowTextLengthW(h);
    std::wstring s(len + 1, L'\0');
    GetWindowTextW(h, s.data(), len + 1);
    s.resize(len);
    return s;
}

void appendLog(const std::wstring& msg) {
    int len = GetWindowTextLengthW(g_log);
    SendMessageW(g_log, EM_SETSEL, len, len);
    std::wstring line = msg + L"\r\n";
    SendMessageW(g_log, EM_REPLACESEL, FALSE, (LPARAM)line.c_str());
    SendMessageW(g_log, EM_SCROLLCARET, 0, 0);
}
void postLog(const std::string& msg) {
    PostMessageW(g_wnd, WM_APP_LOG, 0, (LPARAM) new std::wstring(widen(msg)));
}

void invalidateProgress() {
    RECT r = g_progRect;
    r.bottom = g_statusRect.bottom;
    InvalidateRect(g_wnd, &r, FALSE);
}
void setStatus(const std::wstring& s, double progress = -1) {
    g_status = s;
    if (progress >= 0) g_progress = progress;
    invalidateProgress();
}

// ---- drawing helpers -----------------------------------------------------------------------
void fillRound(HDC dc, const RECT& r, int radius, COLORREF fill, COLORREF border, bool hasBorder) {
    HBRUSH b = CreateSolidBrush(fill);
    HPEN p = hasBorder ? CreatePen(PS_SOLID, 1, border) : (HPEN)GetStockObject(NULL_PEN);
    HGDIOBJ ob = SelectObject(dc, b), op = SelectObject(dc, p);
    RoundRect(dc, r.left, r.top, r.right + (hasBorder ? 0 : 1), r.bottom + (hasBorder ? 0 : 1), radius,
              radius);
    SelectObject(dc, ob);
    SelectObject(dc, op);
    DeleteObject(b);
    if (hasBorder) DeleteObject(p);
}
void drawText(HDC dc, const std::wstring& t, RECT r, COLORREF c, HFONT f, UINT flags) {
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, c);
    HGDIOBJ of = SelectObject(dc, f);
    DrawTextW(dc, t.c_str(), (int)t.size(), &r, flags | DT_NOPREFIX);
    SelectObject(dc, of);
}

void paintAll(HDC hdc, int w, int h) {
    HDC dc = CreateCompatibleDC(hdc);
    HBITMAP bmp = CreateCompatibleBitmap(hdc, w, h);
    HGDIOBJ old = SelectObject(dc, bmp);
    RECT all{0, 0, w, h};
    FillRect(dc, &all, g_brBg);

    // header
    int hh = S(76);
    TRIVERTEX v[2] = {{0, 0, 0x1400, 0x1700, 0x1C00, 0}, {w, hh, 0x1E00, 0x2800, 0x2F00, 0}};
    GRADIENT_RECT gr{0, 1};
    GradientFill(dc, v, 2, &gr, 1, GRADIENT_FILL_RECT_H);
    RECT line{0, hh - S(2), w, hh};
    HBRUSH acc = CreateSolidBrush(C_ACCENT);
    FillRect(dc, &line, acc);
    DeleteObject(acc);

    // header glyph (matches the app icon)
    {
        int sz = S(46), gx = S(24), gy = S(14);
        RECT tile{gx, gy, gx + sz, gy + sz};
        fillRound(dc, tile, S(12), RGB(26, 30, 36), RGB(58, 66, 78), true);
        auto P = [&](double x, double y) { return POINT{gx + (LONG)(x * sz / 100.0), gy + (LONG)(y * sz / 100.0)}; };
        HBRUSH g = CreateSolidBrush(C_ACCENT);
        HPEN np = (HPEN)GetStockObject(NULL_PEN);
        HGDIOBJ ob = SelectObject(dc, g), op = SelectObject(dc, np);
        POINT sh[4] = {P(43, 16), P(57, 16), P(57, 48), P(43, 48)};
        Polygon(dc, sh, 4);
        POINT hd[3] = {P(26, 44), P(74, 44), P(50, 68)};
        Polygon(dc, hd, 3);
        SelectObject(dc, ob);
        SelectObject(dc, op);
        DeleteObject(g);
        HPEN tp = CreatePen(PS_SOLID, std::max(2, S(3)), RGB(200, 208, 218));
        HGDIOBJ otp = SelectObject(dc, tp);
        POINT tray[4] = {P(24, 64), P(24, 80), P(76, 80), P(76, 64)};
        Polyline(dc, tray, 4);
        SelectObject(dc, otp);
        DeleteObject(tp);
    }
    drawText(dc, L"L4D2 Platform Installer", RECT{S(84), S(10), w - S(80), S(44)}, C_TEXT, g_fTitle,
             DT_LEFT | DT_SINGLELINE | DT_VCENTER);
    drawText(dc, L"Workshop, GameBanana, GameMaps and ModDB mods - packed for Versus servers",
             RECT{S(84), S(44), w - S(80), S(66)}, C_MUTED, g_fSub, DT_LEFT | DT_SINGLELINE | DT_VCENTER);
    drawText(dc, L"v4.0", RECT{w - S(80), S(14), w - S(24), S(40)}, C_MUTED, g_fSmall,
             DT_RIGHT | DT_SINGLELINE | DT_VCENTER);

    // cards
    for (const RECT& r : g_cards) fillRound(dc, r, S(12), C_PANEL, C_BORDER, true);

    // input borders
    HWND inputs[] = {g_user, g_urls, g_list, g_detail, g_log};
    for (HWND ctl : inputs) {
        RECT r;
        GetWindowRect(ctl, &r);
        MapWindowPoints(nullptr, g_wnd, (POINT*)&r, 2);
        InflateRect(&r, 1, 1);
        fillRound(dc, r, S(6), C_INPUT, C_BORDER, true);
    }

    // progress bar + status
    {
        RECT tr = g_progRect;
        fillRound(dc, tr, tr.bottom - tr.top, RGB(34, 38, 45), RGB(34, 38, 45), false);
        int fillW = (int)((tr.right - tr.left) * std::min(1.0, std::max(0.0, g_progress)));
        if (fillW > 0) {
            RECT fr{tr.left, tr.top, tr.left + std::max<int>(fillW, tr.bottom - tr.top), tr.bottom};
            fillRound(dc, fr, fr.bottom - fr.top, C_ACCENT, C_ACCENT, false);
        }
        RECT sr = g_statusRect;
        RECT left = sr;
        left.right -= S(70);
        drawText(dc, g_status, left, C_TEXT, g_fBase, DT_LEFT | DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS);
        RECT right = sr;
        right.left = sr.right - S(64);
        wchar_t pct[16];
        swprintf(pct, 16, L"%d%%", (int)(std::min(1.0, std::max(0.0, g_progress)) * 100 + 0.5));
        drawText(dc, pct, right, C_MUTED, g_fBase, DT_RIGHT | DT_SINGLELINE | DT_VCENTER);
    }

    BitBlt(hdc, 0, 0, w, h, dc, 0, 0, SRCCOPY);
    SelectObject(dc, old);
    DeleteObject(bmp);
    DeleteDC(dc);
}

// ---- owner-drawn button ---------------------------------------------------------------------
void drawButton(const DRAWITEMSTRUCT* d) {
    auto it = g_btns.find(d->hwndItem);
    BtnInfo bi = it != g_btns.end() ? it->second : BtnInfo{0, true};
    HDC dc = d->hDC;
    RECT rc = d->rcItem;
    FillRect(dc, &rc, bi.onCard ? g_brPanel : g_brBg);

    bool disabled = (d->itemState & ODS_DISABLED) != 0;
    bool pressed = (d->itemState & ODS_SELECTED) != 0;
    bool hot = (g_hot == d->hwndItem);
    COLORREF fill, text;
    switch (bi.kind) {
        case 1:  // primary
            fill = pressed ? RGB(52, 150, 86) : hot ? RGB(88, 208, 128) : C_ACCENT;
            text = RGB(8, 26, 14);
            break;
        case 2:  // danger
            fill = pressed ? RGB(70, 34, 38) : hot ? RGB(104, 48, 54) : RGB(82, 40, 45);
            text = RGB(255, 196, 196);
            break;
        default:
            fill = pressed ? RGB(36, 41, 49) : hot ? RGB(58, 65, 78) : RGB(45, 51, 61);
            text = C_TEXT;
    }
    if (disabled) {
        fill = RGB(34, 38, 45);
        text = RGB(96, 103, 114);
    }
    fillRound(dc, rc, S(10), fill, fill, false);
    if ((d->itemState & ODS_FOCUS) && !disabled) {
        RECT fr = rc;
        InflateRect(&fr, -1, -1);
        HBRUSH nb = (HBRUSH)GetStockObject(NULL_BRUSH);
        HPEN p = CreatePen(PS_SOLID, 1, bi.kind == 1 ? RGB(190, 240, 205) : C_ACCENT);
        HGDIOBJ ob = SelectObject(dc, nb), op = SelectObject(dc, p);
        RoundRect(dc, fr.left, fr.top, fr.right, fr.bottom, S(10), S(10));
        SelectObject(dc, ob);
        SelectObject(dc, op);
        DeleteObject(p);
    }
    std::wstring t = getText(d->hwndItem);
    drawText(dc, t, rc, text, bi.kind == 1 ? g_fBold : g_fBase,
             DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
}

LRESULT CALLBACK BtnProc(HWND h, UINT m, WPARAM w, LPARAM l, UINT_PTR, DWORD_PTR) {
    switch (m) {
        case WM_MOUSEMOVE:
            if (g_hot != h) {
                HWND old = g_hot;
                g_hot = h;
                TRACKMOUSEEVENT tme{sizeof tme, TME_LEAVE, h, 0};
                TrackMouseEvent(&tme);
                InvalidateRect(h, nullptr, FALSE);
                if (old) InvalidateRect(old, nullptr, FALSE);
            }
            break;
        case WM_MOUSELEAVE:
            if (g_hot == h) {
                g_hot = nullptr;
                InvalidateRect(h, nullptr, FALSE);
            }
            break;
    }
    return DefSubclassProc(h, m, w, l);
}

static std::wstring clipboardText() {
    std::wstring s;
    if (OpenClipboard(g_wnd)) {
        if (HANDLE h = GetClipboardData(CF_UNICODETEXT)) {
            if (auto* p = (const wchar_t*)GlobalLock(h)) { s = p; GlobalUnlock(h); }
        }
        CloseClipboard();
    }
    return s;
}

// single-line link box: Enter adds, pasted line breaks become spaces
LRESULT CALLBACK UrlProc(HWND h, UINT m, WPARAM w, LPARAM l, UINT_PTR, DWORD_PTR) {
    if (m == WM_CHAR && w == VK_RETURN) {
        PostMessageW(g_wnd, WM_COMMAND, MAKEWPARAM(ID_ADD, BN_CLICKED), (LPARAM)g_add);
        return 0;
    }
    if (m == WM_PASTE) {
        std::wstring t = clipboardText();
        for (auto& c : t) if (c == L'\r' || c == L'\n' || c == L'\t') c = L' ';
        SendMessageW(h, EM_REPLACESEL, TRUE, (LPARAM)t.c_str());
        return 0;
    }
    return DefSubclassProc(h, m, w, l);
}

// detail panel
std::wstring stripBBCode(const std::string& s8) {
    std::wstring s = widen(s8), o;
    bool in = false;
    for (size_t i = 0; i < s.size(); ++i) {
        wchar_t c = s[i];
        if (c == L'[') {
            size_t j = s.find(L']', i);
            if (j != std::wstring::npos && j - i < 80) {
                std::wstring tag = s.substr(i + 1, j - i - 1);
                if (tag == L"*" ) o += L"\n - ";
                else if (tag == L"/h1" || tag == L"/h2" || tag == L"/h3" || tag == L"/list" || tag == L"br") o += L"\n";
                i = j;
                continue;
            }
        }
        (void)in;
        if (c == L'\r') continue;
        if (c == L'\n') { o += L"\r\n"; continue; }
        o += c;
    }
    return o;
}

void updateDetail() {
    int sel = (int)SendMessageW(g_list, LB_GETCURSEL, 0, 0);
    int n = (int)SendMessageW(g_list, LB_GETSELCOUNT, 0, 0);
    if (n > 1) { SetWindowTextW(g_detail, (std::to_wstring(n) + L" mods selected.").c_str()); return; }
    if (n < 1 || sel < 0 || sel >= (int)g_items.size()) {
        SetWindowTextW(g_detail, L"Select a mod to see its details.");
        return;
    }
    const ModSource& s = g_items[sel].src;
    std::wstring t = widen(s.label()) + L"\r\n";
    if (s.isWorkshop()) {
        t += L"Workshop ID " + widen(s.id);
        if (s.fileSize > 0) {
            wchar_t b[48];
            swprintf(b, 48, L"   -   %.1f MB", s.fileSize / 1048576.0);
            t += b;
        }
        t += L"\r\nhttps://steamcommunity.com/sharedfiles/filedetails/?id=" + widen(s.id) + L"\r\n\r\n";
        t += s.desc.empty() ? std::wstring(L"(No description available.)") : stripBBCode(s.desc);
    } else {
        t += L"Local file: " + s.file.wstring();
    }
    SetWindowTextW(g_detail, t.c_str());
}

// empty-list placeholder
LRESULT CALLBACK ListProc(HWND h, UINT m, WPARAM w, LPARAM l, UINT_PTR, DWORD_PTR) {
    if (m == WM_KEYDOWN && w == 'V' && (GetKeyState(VK_CONTROL) & 0x8000)) {
        PostMessageW(g_wnd, WM_COMMAND, MAKEWPARAM(ID_ADD, BN_CLICKED), (LPARAM)g_add);
        return 0;
    }
    LRESULT r = DefSubclassProc(h, m, w, l);
    if (m == WM_PAINT && ListBox_GetCount(h) == 0) {
        HDC dc = GetDC(h);
        RECT rc;
        GetClientRect(h, &rc);
        FillRect(dc, &rc, g_brInput);
        drawText(dc, L"No mods yet\nPaste Workshop links in the box above, then click Add Links.\nYou can also drop files here or use Add Files...", rc, C_MUTED,
                 g_fBase, DT_CENTER | DT_VCENTER | DT_WORDBREAK);
        ReleaseDC(h, dc);
    }
    return r;
}

// ---- mod list ------------------------------------------------------------------------------------
const wchar_t* stateName(ModState s) {
    switch (s) {
        case ModState::Queued: return L"Queued";
        case ModState::Downloading: return L"Downloading";
        case ModState::Unpacking: return L"Unpacking";
        case ModState::Done: return L"Installed";
        case ModState::Failed: return L"Failed";
    }
    return L"";
}
COLORREF stateColor(ModState s) {
    switch (s) {
        case ModState::Queued: return C_MUTED;
        case ModState::Downloading: return C_BLUE;
        case ModState::Unpacking: return C_AMBER;
        case ModState::Done: return C_ACCENT;
        case ModState::Failed: return C_RED;
    }
    return C_MUTED;
}

void drawListItem(const DRAWITEMSTRUCT* d) {
    if (d->itemID == (UINT)-1 || d->itemID >= g_items.size()) return;
    const Item& it = g_items[d->itemID];
    HDC dc = d->hDC;
    RECT rc = d->rcItem;
    bool sel = (d->itemState & ODS_SELECTED) != 0;
    HBRUSH bg = CreateSolidBrush(sel ? RGB(40, 47, 57) : C_INPUT);
    FillRect(dc, &rc, bg);
    DeleteObject(bg);
    // separator
    RECT sep{rc.left + S(10), rc.bottom - 1, rc.right - S(10), rc.bottom};
    HBRUSH sb = CreateSolidBrush(RGB(34, 39, 46));
    FillRect(dc, &sep, sb);
    DeleteObject(sb);

    // status dot
    int dot = S(10), cy = (rc.top + rc.bottom) / 2;
    RECT dr{rc.left + S(14), cy - dot / 2, rc.left + S(14) + dot, cy + dot / 2};
    fillRound(dc, dr, dot, stateColor(it.state), stateColor(it.state), false);

    // right: state text
    RECT stR{rc.right - S(110), rc.top, rc.right - S(12), rc.bottom};
    drawText(dc, stateName(it.state), stR, stateColor(it.state), g_fSmall, DT_RIGHT | DT_SINGLELINE | DT_VCENTER);

    int tx = rc.left + S(36);
    RECT t1{tx, rc.top + S(6), rc.right - S(116), rc.top + S(26)};
    drawText(dc, widen(it.src.label()), t1, C_TEXT, g_fBold, DT_LEFT | DT_SINGLELINE | DT_END_ELLIPSIS);
    std::wstring sub;
    COLORREF subc = C_MUTED;
    if (it.state == ModState::Failed && !it.note.empty()) {
        sub = widen(it.note);
        subc = RGB(240, 140, 140);
    } else if (it.src.isWorkshop()) {
        sub = L"Steam Workshop  \u00B7  ID " + widen(it.src.id);
    } else {
        sub = L"File  \u00B7  " + it.src.file.wstring();
    }
    RECT t2{tx, rc.top + S(26), rc.right - S(116), rc.bottom - S(4)};
    drawText(dc, sub, t2, subc, g_fSmall, DT_LEFT | DT_SINGLELINE | DT_END_ELLIPSIS);
}

void updateDetail();
static void updateDetailLater() { updateDetail(); }
void refreshList() {
    SendMessageW(g_list, WM_SETREDRAW, FALSE, 0);
    SendMessageW(g_list, LB_RESETCONTENT, 0, 0);
    for (size_t i = 0; i < g_items.size(); ++i) SendMessageW(g_list, LB_ADDSTRING, 0, (LPARAM)L"");
    SendMessageW(g_list, WM_SETREDRAW, TRUE, 0);
    InvalidateRect(g_list, nullptr, TRUE);
    updateDetailLater();
    SetWindowTextW(g_modsLabel, (L"MODS TO INSTALL  (" + std::to_wstring(g_items.size()) + L")").c_str());
}

void setBusy(bool busy) {
    g_busy = busy;
    bool haveDir = !g_gameDir.empty();
    EnableWindow(g_install, !busy && haveDir);
    EnableWindow(g_vanilla, !busy && haveDir);
    EnableWindow(g_select, !busy);
    EnableWindow(g_add, !busy);
    EnableWindow(g_addFiles, !busy);
    EnableWindow(g_remove, !busy);
    EnableWindow(g_clear, !busy);
}

bool addItem(const ModSource& m) {
    for (const auto& it : g_items) {
        if (m.isWorkshop() && it.src.id == m.id) return false;
        if (!m.isWorkshop() && !it.src.isWorkshop() &&
            _wcsicmp(it.src.file.wstring().c_str(), m.file.wstring().c_str()) == 0)
            return false;
    }
    Item item;
    item.src = m;
    g_items.push_back(item);
    return true;
}

void addFiles(const std::vector<std::wstring>& paths) {
    int added = 0;
    for (const auto& p : paths) {
        fs::path fp(p);
        if (!isSupportedModFile(fp)) {
            appendLog(L"Skipped (not .vpk/.zip/.7z/.rar): " + p);
            continue;
        }
        ModSource m;
        m.file = fp;
        m.title = fp.filename().u8string();
        if (addItem(m)) ++added;
        else appendLog(L"Already in the list: " + fp.filename().wstring());
    }
    refreshList();
    if (added) setStatus(L"Added " + std::to_wstring(added) + L" file(s)");
}

// ---- file / folder pickers (File Explorer dialogs) -------------------------------------------------
bool pickFolder(HWND owner, const fs::path& start, std::wstring& out) {
    IFileOpenDialog* dlg = nullptr;
    if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dlg))))
        return false;
    DWORD opts = 0;
    dlg->GetOptions(&opts);
    dlg->SetOptions(opts | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM | FOS_PATHMUSTEXIST);
    dlg->SetTitle(L"Select the 'platform' folder inside your Left 4 Dead 2 folder");
    dlg->SetOkButtonLabel(L"Select Folder");
    if (!start.empty()) {
        IShellItem* item = nullptr;
        if (SUCCEEDED(SHCreateItemFromParsingName(start.wstring().c_str(), nullptr, IID_PPV_ARGS(&item)))) {
            dlg->SetFolder(item);
            item->Release();
        }
    }
    bool ok = false;
    if (SUCCEEDED(dlg->Show(owner))) {
        IShellItem* res = nullptr;
        if (SUCCEEDED(dlg->GetResult(&res))) {
            PWSTR p = nullptr;
            if (SUCCEEDED(res->GetDisplayName(SIGDN_FILESYSPATH, &p))) {
                out = p;
                CoTaskMemFree(p);
                ok = true;
            }
            res->Release();
        }
    }
    dlg->Release();
    return ok;
}

bool pickFiles(HWND owner, std::vector<std::wstring>& out) {
    IFileOpenDialog* dlg = nullptr;
    if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dlg))))
        return false;
    DWORD opts = 0;
    dlg->GetOptions(&opts);
    dlg->SetOptions(opts | FOS_ALLOWMULTISELECT | FOS_FORCEFILESYSTEM | FOS_FILEMUSTEXIST);
    dlg->SetTitle(L"Add mod files (.vpk, .zip, .7z, .rar)");
    COMDLG_FILTERSPEC spec[] = {{L"Mod files (*.vpk, *.zip, *.7z, *.rar)", L"*.vpk;*.zip;*.7z;*.rar"},
                                {L"All files", L"*.*"}};
    dlg->SetFileTypes(2, spec);
    dlg->SetFileTypeIndex(1);
    PWSTR dl = nullptr;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Downloads, 0, nullptr, &dl))) {
        IShellItem* item = nullptr;
        if (SUCCEEDED(SHCreateItemFromParsingName(dl, nullptr, IID_PPV_ARGS(&item)))) {
            dlg->SetDefaultFolder(item);
            item->Release();
        }
        CoTaskMemFree(dl);
    }
    bool ok = false;
    if (SUCCEEDED(dlg->Show(owner))) {
        IShellItemArray* arr = nullptr;
        if (SUCCEEDED(dlg->GetResults(&arr))) {
            DWORD n = 0;
            arr->GetCount(&n);
            for (DWORD i = 0; i < n; ++i) {
                IShellItem* it = nullptr;
                if (FAILED(arr->GetItemAt(i, &it))) continue;
                PWSTR p = nullptr;
                if (SUCCEEDED(it->GetDisplayName(SIGDN_FILESYSPATH, &p))) {
                    out.push_back(p);
                    CoTaskMemFree(p);
                    ok = true;
                }
                it->Release();
            }
            arr->Release();
        }
    }
    dlg->Release();
    return ok;
}

// ---- game folder ---------------------------------------------------------------------------------------
void setGameDir(const fs::path& dir) {
    g_gameDir = dir;
    g_pathOk = true;
    SetWindowTextW(g_pathLabel, (dir / "platform").wstring().c_str());
    setBusy(false);
}

void saveConfigNow() { saveConfig(configFilePath(), g_cfg); }

void useGameDir(const fs::path& dir, const wchar_t* how) {
    setGameDir(dir);
    g_cfg["l4d2_path"] = dir.u8string();
    saveConfigNow();
    appendLog(std::wstring(how) + L": " + dir.wstring());
    appendLog(L"Platform folder: " + (dir / "platform").wstring());
    fs::path vpkExe = findVpkExe(dir);
    if (vpkExe.empty())
        appendLog(L"[WARNING] vpk.exe was not found at " + (dir / "bin" / "vpk.exe").wstring() +
                  L" - installing will fail until it exists (verify game files in Steam).");
    else
        appendLog(L"Using vpk.exe: " + vpkExe.wstring());
}

void loadSaved() {
    g_cfg = loadConfig(configFilePath());
    if (g_cfg.count("steam_username")) SetWindowTextW(g_user, widen(g_cfg["steam_username"]).c_str());
    if (g_cfg.count("l4d2_path")) {
        fs::path p = resolveGameDir(fs::u8path(g_cfg["l4d2_path"]));
        if (!p.empty()) {
            setGameDir(p);
            appendLog(L"Loaded saved platform folder successfully.");
            return;
        }
    }
    appendLog(L"Searching for Left 4 Dead 2...");
    auto found = findGameDirs();
    if (!found.empty()) {
        useGameDir(found.front(), L"Auto-detected");
        return;
    }
    appendLog(L"Could not find it automatically. Click \"Find L4D2 Platform Folder\" and select it.");
}

void onSelectDir() {
    fs::path start;
    std::error_code ec;
    if (!g_gameDir.empty()) {
        start = g_gameDir / "platform";
    } else {
        auto found = findGameDirs();
        if (!found.empty()) start = found.front() / "platform";
    }
    if (!start.empty() && !fs::is_directory(start, ec)) start = start.parent_path();

    std::wstring picked;
    if (!pickFolder(g_wnd, start, picked)) return;
    fs::path dir = resolveGameDir(fs::path(picked));
    if (dir.empty()) {
        MessageBoxW(g_wnd,
                    (L"That doesn't look like the platform folder.\n\nYou selected:\n" + picked +
                     L"\n\nSelect the folder named 'platform' inside Left 4 Dead 2, e.g.\n"
                     L"...\\steamapps\\common\\Left 4 Dead 2\\platform")
                        .c_str(),
                    L"Platform folder not found", MB_OK | MB_ICONERROR);
        return;
    }
    useGameDir(dir, L"Verified and saved");
}


// ---- help / FAQ window ----------------------------------------------------------------------------
const wchar_t* kHelpText =
L"HOW TO USE\r\n"
L"\r\n"
L"1. Find the platform folder.\r\n"
L"   The app looks for Left 4 Dead 2 automatically. If it can't, click \"Find L4D2 Platform Folder...\" and pick the\r\n"
L"   \"platform\" folder inside your Left 4 Dead 2 install (usually ...\\steamapps\\common\\Left 4 Dead 2\\platform).\r\n"
L"\r\n"
L"2. Add your mods.\r\n"
L"   - Steam Workshop: paste a link or ID into the box and press Enter. Collections are expanded into their items.\r\n"
L"   - Other sites (GameBanana, GameMaps, ModDB): download the file, then drop it onto the window or use Add Files.\r\n"
L"     .vpk, .zip, .7z and .rar files are supported.\r\n"
L"   Click a mod in the list to see its description.\r\n"
L"\r\n"
L"3. Enter your Steam account name (only needed for Workshop items).\r\n"
L"   SteamCMD will open its own window and ask for your password and Steam Guard code. The app never sees or saves them.\r\n"
L"\r\n"
L"4. Click Install.\r\n"
L"   The app downloads and extracts every mod, merges them into a pak01_dir folder inside platform, and packs it\r\n"
L"   with vpk.exe into pak01_dir.vpk. Start the game and join a Versus server.\r\n"
L"\r\n"
L"5. To go back to a clean game, click Revert to Vanilla. Click it again to restore your mods.\r\n"
L"\r\n"
L"\r\n"
L"FAQ\r\n"
L"\r\n"
L"Q: Why does it need my Steam account?\r\n"
L"A: Workshop downloads go through SteamCMD, which needs an account that owns Left 4 Dead 2. Items from other sites don't need one.\r\n"
L"\r\n"
L"Q: Is my password stored?\r\n"
L"A: No. You type it into SteamCMD's own window. Only your account name is saved.\r\n"
L"\r\n"
L"Q: Will this work on any Versus server?\r\n"
L"A: Mods packed into pak01_dir load on your own game. Servers that check file consistency may still refuse some mods.\r\n"
L"\r\n"
L"Q: Do I lose my old mods when I install again?\r\n"
L"A: You choose. Merge keeps what is already in pak01_dir and adds the new mods. Replace starts fresh. The old pack is\r\n"
L"   only replaced after the new one is built successfully.\r\n"
L"\r\n"
L"Q: A Workshop link was skipped. Why?\r\n"
L"A: It may be private or deleted, or belong to a different game. The activity log says which.\r\n"
L"\r\n"
L"Q: Can I install a whole Workshop collection?\r\n"
L"A: Yes. Paste the collection link and every item in it is added to the list.\r\n"
L"\r\n"
L"Q: The game updated and my mods stopped working.\r\n"
L"A: A game update can overwrite pak01_dir.vpk. Just click Install again.\r\n"
;

LRESULT CALLBACK HelpProc(HWND h, UINT msg, WPARAM w, LPARAM l) {
    static HWND ed = nullptr;
    switch (msg) {
        case WM_CREATE: {
            ed = CreateWindowExW(0, L"EDIT", kHelpText,
                                 WS_CHILD | WS_VISIBLE | WS_VSCROLL | ES_MULTILINE | ES_READONLY | ES_AUTOVSCROLL,
                                 0, 0, 10, 10, h, nullptr, GetModuleHandleW(nullptr), nullptr);
            SendMessageW(ed, WM_SETFONT, (WPARAM)g_fBase, TRUE);
            SendMessageW(ed, EM_SETMARGINS, EC_LEFTMARGIN | EC_RIGHTMARGIN, MAKELPARAM(S(16), S(16)));
            SetWindowTheme(ed, L"DarkMode_Explorer", nullptr);
            return 0;
        }
        case WM_SIZE:
            if (ed) MoveWindow(ed, 0, 0, LOWORD(l), HIWORD(l), TRUE);
            return 0;
        case WM_CTLCOLORSTATIC:
        case WM_CTLCOLOREDIT: {
            HDC dc = (HDC)w;
            SetTextColor(dc, C_TEXT);
            SetBkColor(dc, C_INPUT);
            return (LRESULT)g_brInput;
        }
        case WM_SETFOCUS:
            if (ed) SetFocus(ed);
            return 0;
        case WM_CLOSE:
            DestroyWindow(h);
            return 0;
    }
    return DefWindowProcW(h, msg, w, l);
}

void showHelp() {
    static HWND win = nullptr;
    if (win && IsWindow(win)) {
        SetForegroundWindow(win);
        return;
    }
    static bool reg = false;
    if (!reg) {
        WNDCLASSW wc{};
        wc.lpfnWndProc = HelpProc;
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.hbrBackground = g_brInput;
        wc.lpszClassName = L"L4D2HelpWnd";
        wc.hIcon = LoadIconW(wc.hInstance, MAKEINTRESOURCEW(1));
        RegisterClassW(&wc);
        reg = true;
    }
    RECT pr;
    GetWindowRect(g_wnd, &pr);
    win = CreateWindowExW(0, L"L4D2HelpWnd", L"Help / FAQ", WS_OVERLAPPEDWINDOW, pr.left + S(30), pr.top + S(30),
                          pr.right - pr.left, pr.bottom - pr.top, g_wnd, nullptr, GetModuleHandleW(nullptr), nullptr);
    BOOL dark = TRUE;
    if (HMODULE dwm = LoadLibraryW(L"dwmapi.dll")) {
        using Fn = HRESULT(WINAPI*)(HWND, DWORD, LPCVOID, DWORD);
        if (auto fn = (Fn)GetProcAddress(dwm, "DwmSetWindowAttribute"))
            if (FAILED(fn(win, 20, &dark, sizeof dark))) fn(win, 19, &dark, sizeof dark);
    }
    ShowWindow(win, SW_SHOW);
}

// ---- adding Workshop links / collections -----------------------------------------------------------------
void onAddFromText() {
    if (g_busy) return;
    std::string text = narrow(getText(g_urls));
    for (char& c : text) if (c == ' ' || c == '\t' || c == ',') c = '\n';
    if (parseModIds(text).empty()) text = narrow(clipboardText());
    auto ids = parseModIds(text);
    if (ids.empty()) {
        MessageBoxW(g_wnd,
                    L"No Steam Workshop links or IDs found.\n\nCopy links like\n"
                    L"https://steamcommunity.com/sharedfiles/filedetails/?id=1234567890\n"
                    L"(items or collections) and click Add Links.\n\nFiles from other sites: use Add Files.",
                    L"Nothing to add", MB_OK | MB_ICONINFORMATION);
        return;
    }
    setBusy(true);
    setStatus(L"Looking up " + std::to_wstring(ids.size()) + L" link(s) on Steam...", 0);

    std::thread([ids]() {
        auto* res = new AddResult;
        std::vector<WorkshopInfo> infos;
        std::string err;
        bool online = fetchWorkshopInfo(ids, infos, err);
        std::map<std::string, WorkshopInfo> info;
        for (auto& i : infos) info[i.id] = i;
        if (!online)
            res->notes.push_back("Could not reach Steam (" + err +
                                 ") - items were added without names and collections can't be expanded.");
        std::set<std::string> seen;
        std::function<void(const std::string&, int)> visit = [&](const std::string& id, int depth) {
            if (!seen.insert(id).second) return;
            auto it = info.find(id);
            if (it == info.end()) {
                ModSource m;
                m.id = id;
                res->mods.push_back(m);
                return;
            }
            const WorkshopInfo& w = it->second;
            if (!w.found) {
                res->notes.push_back("ID " + id + " was not found on Steam (private or deleted?) - skipped.");
                return;
            }
            if (w.appId != 0 && w.appId != 550) {
                res->notes.push_back("\"" + w.title + "\" (" + id + ") is for a different game - skipped.");
                return;
            }
            if (w.isCollection()) {
                if (depth >= 2) return;
                std::vector<std::string> kids;
                std::string e2;
                if (!fetchCollectionChildren(id, kids, e2)) {
                    res->notes.push_back("Could not read collection " + id + ": " + e2);
                    return;
                }
                std::vector<WorkshopInfo> kinfo;
                std::string e3;
                if (fetchWorkshopInfo(kids, kinfo, e3))
                    for (auto& k : kinfo) info[k.id] = k;
                res->notes.push_back("Collection \"" + w.title + "\": " + std::to_string(kids.size()) + " item(s).");
                for (auto& k : kids) visit(k, depth + 1);
                return;
            }
            ModSource m;
            m.id = id;
            m.title = w.title;
            m.desc = w.desc;
            m.fileSize = w.fileSize;
            res->mods.push_back(m);
        };
        for (auto& id : ids) visit(id, 0);
        PostMessageW(g_wnd, WM_APP_ADDED, 0, (LPARAM)res);
    }).detach();
}

void onAddFiles() {
    if (g_busy) return;
    std::vector<std::wstring> paths;
    if (pickFiles(g_wnd, paths)) addFiles(paths);
}

void onRemove() {
    if (g_busy) return;
    int n = (int)SendMessageW(g_list, LB_GETSELCOUNT, 0, 0);
    if (n <= 0) return;
    std::vector<int> sel(n);
    SendMessageW(g_list, LB_GETSELITEMS, n, (LPARAM)sel.data());
    std::sort(sel.begin(), sel.end(), std::greater<int>());
    for (int i : sel)
        if (i >= 0 && i < (int)g_items.size()) g_items.erase(g_items.begin() + i);
    refreshList();
}

void onClear() {
    if (g_busy || g_items.empty()) return;
    g_items.clear();
    refreshList();
    setStatus(L"Ready", 0);
}

void openSite(const wchar_t* url) { ShellExecuteW(g_wnd, L"open", url, nullptr, nullptr, SW_SHOWNORMAL); }

// ---- install -----------------------------------------------------------------------------------------------
void onInstall() {
    if (g_busy || g_gameDir.empty()) return;
    if (g_items.empty()) {
        MessageBoxW(g_wnd, L"The mod list is empty. Add a Workshop link, ID or file first.", L"Nothing to install",
                    MB_OK | MB_ICONINFORMATION);
        return;
    }
    InstallOptions opt;
    opt.l4d2Dir = g_gameDir;
    bool anyWorkshop = false;
    for (const auto& it : g_items) {
        opt.mods.push_back(it.src);
        anyWorkshop = anyWorkshop || it.src.isWorkshop();
    }
    if (anyWorkshop) {
        opt.username = narrow(getText(g_user));
        while (!opt.username.empty() && opt.username.back() == ' ') opt.username.pop_back();
        if (opt.username.empty()) {
            MessageBoxW(g_wnd, L"Please enter your Steam username.\n\nThe account MUST own Left 4 Dead 2.",
                        L"Steam username required", MB_OK | MB_ICONWARNING);
            SetFocus(g_user);
            return;
        }
    }

    if (fs::exists(platformVpk(g_gameDir))) {
        int r = MessageBoxW(g_wnd,
                            L"An existing 'pak01_dir.vpk' was detected in your platform folder.\n\n"
                            L"Yes  = Merge your new addons into the existing ones\n"
                            L"No   = Replace it entirely with a new mod pack\n"
                            L"Cancel = Stop",
                            L"Existing Mod Pack Detected", MB_YESNOCANCEL | MB_ICONQUESTION);
        if (r == IDCANCEL) {
            appendLog(L"Install cancelled by user selection.");
            return;
        }
        opt.mode = (r == IDYES) ? PackMode::Merge : PackMode::Replace;
    }

    if (anyWorkshop) {
        if (MessageBoxW(g_wnd,
                        L"A SteamCMD window will open now.\n\n"
                        L"Type your Steam password there when asked (it is never stored by this app).\n"
                        L"If your account uses Steam Guard, check your Steam mobile app or email and "
                        L"enter the code in that same window.",
                        L"Steam login", MB_OKCANCEL | MB_ICONINFORMATION) != IDOK) {
            appendLog(L"Install cancelled.");
            return;
        }
        g_cfg["steam_username"] = opt.username;
        saveConfigNow();
    }

    for (auto& it : g_items) {
        it.state = ModState::Queued;
        it.note.clear();
    }
    InvalidateRect(g_list, nullptr, TRUE);
    setStatus(L"Starting...", 0);
    setBusy(true);
    opt.progress = [](const Progress& p) {
        PostMessageW(g_wnd, WM_APP_PROGRESS, 0, (LPARAM) new Progress(p));
    };

    std::thread([opt, anyWorkshop]() mutable {
        auto log = [](const std::string& m) { postLog(m); };
        std::string error;
        bool ok = false;
        if (anyWorkshop) {
            opt.steamcmd = ensureSteamcmd(log);
            if (opt.steamcmd.empty())
                error = "SteamCMD could not be found or installed automatically.\n\nOpen Command Prompt and run:\n"
                        "winget install Valve.SteamCMD";
        }
        if (error.empty()) ok = installMods(opt, log, error);
        std::string msg = ok ? "All selected mods compiled and installed successfully!" : error;
        PostMessageW(g_wnd, WM_APP_DONE, ok, (LPARAM) new std::wstring(widen(msg)));
    }).detach();
}

void onVanilla() {
    if (g_busy || g_gameDir.empty()) return;
    std::string err;
    switch (vanillaState(g_gameDir)) {
        case VanillaState::Modded: {
            bool overwrite = false;
            if (fs::exists(platformBackup(g_gameDir))) {
                if (MessageBoxW(g_wnd,
                                L"A previous backup already exists. Do you want to overwrite it with your "
                                L"current mod pack?",
                                L"Backup Overwrite", MB_YESNO | MB_ICONQUESTION) != IDYES)
                    return;
                overwrite = true;
            }
            if (disableModpack(g_gameDir, overwrite, err)) {
                appendLog(L"Success: Moved modpack to 'pak01_dir.vpk.backup'. Game is now Vanilla.");
                setStatus(L"Game reverted to vanilla (mod pack backed up)", 0);
                MessageBoxW(g_wnd, L"Game reverted to Vanilla! Your modpack was backed up successfully.",
                            L"Vanilla Restored", MB_OK | MB_ICONINFORMATION);
            } else {
                MessageBoxW(g_wnd, widen(err).c_str(), L"Error", MB_OK | MB_ICONERROR);
            }
            break;
        }
        case VanillaState::VanillaWithBackup:
            if (MessageBoxW(g_wnd,
                            L"Your game is currently vanilla, but a backed up modpack was found. Do you want to "
                            L"restore it?",
                            L"Restore Mods?", MB_YESNO | MB_ICONQUESTION) == IDYES) {
                if (restoreModpack(g_gameDir, err)) {
                    appendLog(L"Success: Restored 'pak01_dir.vpk' from backup.");
                    setStatus(L"Mod pack restored from backup", 0);
                    MessageBoxW(g_wnd, L"Your previous modpack has been safely restored!", L"Mods Restored",
                                MB_OK | MB_ICONINFORMATION);
                } else {
                    MessageBoxW(g_wnd, widen(err).c_str(), L"Error", MB_OK | MB_ICONERROR);
                }
            }
            break;
        case VanillaState::VanillaNoBackup:
            MessageBoxW(g_wnd, L"No custom mod packs were detected in your platform directory to disable.",
                        L"Already Vanilla", MB_OK | MB_ICONINFORMATION);
            break;
    }
}

// ---- window / layout -------------------------------------------------------------------------------------------
HFONT mkFont(int px, int weight, const wchar_t* face) {
    return CreateFontW(-S(px), 0, 0, 0, weight, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, face);
}

HWND mkCtl(const wchar_t* cls, const wchar_t* text, DWORD style, int id, DWORD ex = 0) {
    return CreateWindowExW(ex, cls, text, WS_CHILD | WS_VISIBLE | style, 0, 0, 10, 10, g_wnd,
                           (HMENU)(INT_PTR)id, g_inst, nullptr);
}
HWND mkLabel(const wchar_t* text, int kind, bool onCard) {
    HWND h = mkCtl(L"STATIC", text, SS_LEFT | SS_NOPREFIX | (kind == 3 ? SS_PATHELLIPSIS : 0), -1);
    g_labels[h] = {kind, onCard};
    SendMessageW(h, WM_SETFONT, (WPARAM)(kind == 1 ? g_fSection : kind == 2 ? g_fSmall : g_fBase), TRUE);
    return h;
}
HWND mkBtn(const wchar_t* text, int id, int kind, bool onCard = true) {
    HWND h = mkCtl(L"BUTTON", text, BS_OWNERDRAW | WS_TABSTOP, id);
    g_btns[h] = {kind, onCard};
    SetWindowSubclass(h, BtnProc, 1, 0);
    return h;
}
HWND mkEdit(DWORD style, int id) {
    HWND h = mkCtl(L"EDIT", L"", style, id);
    SendMessageW(h, WM_SETFONT, (WPARAM)g_fBase, TRUE);
    SendMessageW(h, EM_SETMARGINS, EC_LEFTMARGIN | EC_RIGHTMARGIN, MAKELPARAM(S(8), S(8)));
    SetWindowTheme(h, L"DarkMode_Explorer", nullptr);
    return h;
}

HWND g_lbl[8];  // static labels needing layout

void mv(HWND h, int x, int y, int w, int hh) { MoveWindow(h, S(x), S(y), S(w), S(hh), TRUE); }
RECT lrect(int x, int y, int w, int h) { return RECT{S(x), S(y), S(x + w), S(y + h)}; }

void layout() {
    if (!g_wnd || !g_select) return;
    RECT rc;
    GetClientRect(g_wnd, &rc);
    int W = U(rc.right), H = U(rc.bottom);
    const int M = 24, GAP = 12, HEADER = 76;
    int btnY = H - 18 - 44;
    int statusY = btnY - 10 - 20;
    int progY = statusY - 6 - 10;
    int top = HEADER + 16, bottom = progY - 16;
    int CH = bottom - top;
    const int LW = 440;
    int rx = M + LW + 16, RW = W - rx - M;

    g_cards.clear();
    // ---- left column: settings, find-more, activity log
    int aY = top, aH = 160, cH = 104;
    int cY = aY + aH + GAP;
    int lY = cY + cH + GAP, lH = bottom - lY;
    g_cards.push_back(lrect(M, aY, LW, aH));
    g_cards.push_back(lrect(M, cY, LW, cH));
    g_cards.push_back(lrect(M, lY, LW, lH));
    int ix = M + 16, iw = LW - 32;

    mv(g_lbl[0], ix, aY + 12, iw, 16);
    mv(g_select, ix, aY + 32, iw, 32);
    mv(g_pathLabel, ix, aY + 70, iw, 18);
    mv(g_lbl[1], ix, aY + 98, iw, 16);
    mv(g_user, ix + 1, aY + 119, iw - 2, 26);

    mv(g_lbl[4], ix, cY + 12, iw, 16);
    int bw = (iw - 24) / 4;
    for (int i = 0; i < 4; ++i) mv(g_siteBtns[i], ix + i * (bw + 8), cY + 32, bw, 34);
    mv(g_lbl[5], ix, cY + 32 + 34 + 8, iw, 16);

    mv(g_lbl[6], ix, lY + 12, iw, 16);
    mv(g_log, ix + 1, lY + 33, iw - 2, std::max(40, lH - 33 - 12) - 2);

    // ---- right column: one mods box
    g_cards.push_back(lrect(rx, top, RW, CH));
    int rix = rx + 16, riw = RW - 32;
    mv(g_modsLabel, rix, top + 12, riw, 16);
    int rbY = top + CH - 12 - 34;
    const int DH = 120;
    mv(g_urls, rix + 1, top + 33, riw - 2, 28);
    int lTop = top + 33 + 28 + 8;
    int dTop = rbY - 8 - DH;
    mv(g_list, rix + 1, lTop, riw - 2, std::max(60, dTop - 8 - lTop) - 2);
    mv(g_detail, rix + 1, dTop, riw - 2, DH - 2);
    int q = (riw - 24) / 4;
    mv(g_add, rix, rbY, q, 34);
    mv(g_addFiles, rix + (q + 8), rbY, q, 34);
    mv(g_remove, rix + 2 * (q + 8), rbY, q, 34);
    mv(g_clear, rix + 3 * (q + 8), rbY, q, 34);

    // ---- bottom
    g_progRect = lrect(M, progY, W - 2 * M, 10);
    g_statusRect = lrect(M, statusY, W - 2 * M, 20);
    int instW = (W - 2 * M) * 66 / 100;
    mv(g_install, M, btnY, instW, 44);
    mv(g_help, W - 24 - 84, 42, 84, 28);
    mv(g_vanilla, M + instW + 12, btnY, W - 2 * M - instW - 12, 44);
    InvalidateRect(g_wnd, nullptr, FALSE);
}

void createControls() {
    g_fBase = mkFont(15, FW_NORMAL, L"Segoe UI");
    g_fBold = mkFont(15, FW_SEMIBOLD, L"Segoe UI");
    g_fSection = mkFont(12, FW_SEMIBOLD, L"Segoe UI");
    g_fSmall = mkFont(13, FW_NORMAL, L"Segoe UI");
    g_fTitle = mkFont(26, FW_SEMIBOLD, L"Segoe UI");
    g_fSub = mkFont(14, FW_NORMAL, L"Segoe UI");
    g_fMono = mkFont(13, FW_NORMAL, L"Consolas");
    g_brBg = CreateSolidBrush(C_BG);
    g_brPanel = CreateSolidBrush(C_PANEL);
    g_brInput = CreateSolidBrush(C_INPUT);

    g_lbl[0] = mkLabel(L"PLATFORM FOLDER", 1, true);
    g_select = mkBtn(L"Find L4D2 Platform Folder...", ID_SELECT_DIR, 0);
    g_pathLabel = mkLabel(L"No platform folder selected", 3, true);
    g_lbl[1] = mkLabel(L"STEAM ACCOUNT  (only needed for Workshop items)", 1, true);
    g_user = mkEdit(ES_AUTOHSCROLL | WS_TABSTOP, ID_USERNAME);

    g_add = mkBtn(L"Add Links", ID_ADD, 1);
    g_addFiles = mkBtn(L"Add Files...", ID_ADDFILES, 0);

    g_lbl[4] = mkLabel(L"FIND MORE MODS  (opens your browser)", 1, true);
    g_siteBtns[0] = mkBtn(L"Workshop", ID_SITE_WORKSHOP, 0);
    g_siteBtns[1] = mkBtn(L"GameBanana", ID_SITE_GB, 0);
    g_siteBtns[2] = mkBtn(L"GameMaps", ID_SITE_GM, 0);
    g_siteBtns[3] = mkBtn(L"ModDB", ID_SITE_MDB, 0);
    g_help = mkBtn(L"Help / FAQ", ID_HELP, 0, false);
    g_lbl[5] = mkLabel(L"Download there, then drop the file onto this window.", 2, true);

    g_urls = mkEdit(ES_AUTOHSCROLL | WS_TABSTOP, ID_URLS);
    SendMessageW(g_urls, EM_LIMITTEXT, 0, 0);  // no character limit
    SendMessageW(g_urls, EM_SETCUEBANNER, TRUE, (LPARAM)L"Paste a Workshop link or ID here, then press Enter");
    SetWindowSubclass(g_urls, UrlProc, 3, 0);
    g_detail = mkEdit(ES_MULTILINE | ES_READONLY | ES_AUTOVSCROLL | WS_VSCROLL, ID_DETAIL);
    SetWindowTextW(g_detail, L"Select a mod to see its details.");
    g_modsLabel = mkLabel(L"MODS TO INSTALL  (0)", 1, true);
    g_list = mkCtl(L"LISTBOX", L"", LBS_OWNERDRAWFIXED | LBS_EXTENDEDSEL | LBS_NOINTEGRALHEIGHT | LBS_NOTIFY |
                                        WS_VSCROLL | WS_TABSTOP,
                   ID_LIST);
    SendMessageW(g_list, WM_SETFONT, (WPARAM)g_fBase, TRUE);
    SetWindowTheme(g_list, L"DarkMode_Explorer", nullptr);
    SetWindowSubclass(g_list, ListProc, 2, 0);
    g_remove = mkBtn(L"Remove Selected", ID_REMOVE, 0);
    g_clear = mkBtn(L"Clear List", ID_CLEAR, 0);

    g_lbl[6] = mkLabel(L"ACTIVITY LOG", 1, true);
    g_log = mkEdit(ES_MULTILINE | ES_READONLY | ES_AUTOVSCROLL | WS_VSCROLL, ID_LOG);
    SendMessageW(g_log, WM_SETFONT, (WPARAM)g_fMono, TRUE);

    g_install = mkBtn(L"Download, Pack & Install", ID_INSTALL, 1, false);
    g_vanilla = mkBtn(L"Revert to Vanilla / Restore", ID_VANILLA, 2, false);

    SendMessageW(g_list, LB_SETITEMHEIGHT, 0, S(48));
    layout();
    setBusy(false);
    refreshList();
}

LRESULT CALLBACK WndProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    switch (m) {
        case WM_CREATE: {
            g_wnd = h;
            HDC sdc = GetDC(nullptr);
            g_dpi = GetDeviceCaps(sdc, LOGPIXELSX);
            ReleaseDC(nullptr, sdc);
            BOOL dark = TRUE;
            if (HMODULE dwm = LoadLibraryW(L"dwmapi.dll")) {
                using Fn = HRESULT(WINAPI*)(HWND, DWORD, LPCVOID, DWORD);
                if (auto fn = (Fn)GetProcAddress(dwm, "DwmSetWindowAttribute")) {
                    if (FAILED(fn(h, 20, &dark, sizeof dark))) fn(h, 19, &dark, sizeof dark);
                }
            }
            DragAcceptFiles(h, TRUE);
            createControls();
            loadSaved();
            return 0;
        }
        case WM_SIZE:
            layout();
            return 0;
        case WM_GETMINMAXINFO: {
            RECT r{0, 0, S(940), S(650)};
            AdjustWindowRect(&r, (DWORD)GetWindowLongPtrW(h, GWL_STYLE), FALSE);
            auto* mm = (MINMAXINFO*)l;
            mm->ptMinTrackSize.x = r.right - r.left;
            mm->ptMinTrackSize.y = r.bottom - r.top;
            return 0;
        }
        case WM_ERASEBKGND:
            return 1;
        case WM_PAINT: {
            PAINTSTRUCT ps;
            HDC dc = BeginPaint(h, &ps);
            RECT rc;
            GetClientRect(h, &rc);
            paintAll(dc, rc.right, rc.bottom);
            EndPaint(h, &ps);
            return 0;
        }
        case WM_CTLCOLOREDIT: {
            HDC dc = (HDC)w;
            SetTextColor(dc, C_TEXT);
            SetBkColor(dc, C_INPUT);
            return (LRESULT)g_brInput;
        }
        case WM_CTLCOLORLISTBOX: {
            HDC dc = (HDC)w;
            SetTextColor(dc, C_TEXT);
            SetBkColor(dc, C_INPUT);
            return (LRESULT)g_brInput;
        }
        case WM_CTLCOLORSTATIC: {
            HDC dc = (HDC)w;
            HWND c = (HWND)l;
            if (c == g_log || c == g_detail) {
                SetTextColor(dc, RGB(176, 208, 186));
                SetBkColor(dc, C_INPUT);
                return (LRESULT)g_brInput;
            }
            auto it = g_labels.find(c);
            LabelInfo li = it != g_labels.end() ? it->second : LabelInfo{0, true};
            COLORREF col = C_TEXT;
            if (li.kind == 1 || li.kind == 2) col = C_MUTED;
            if (li.kind == 3) col = g_pathOk ? RGB(150, 214, 170) : C_MUTED;
            SetTextColor(dc, col);
            SetBkColor(dc, li.onCard ? C_PANEL : C_BG);
            return (LRESULT)(li.onCard ? g_brPanel : g_brBg);
        }
        case WM_MEASUREITEM: {
            auto* mi = (MEASUREITEMSTRUCT*)l;
            if (mi->CtlType == ODT_LISTBOX) {
                mi->itemHeight = S(48);
                return TRUE;
            }
            break;
        }
        case WM_DRAWITEM: {
            auto* di = (DRAWITEMSTRUCT*)l;
            if (di->CtlType == ODT_BUTTON) drawButton(di);
            else if (di->CtlType == ODT_LISTBOX) drawListItem(di);
            return TRUE;
        }
        case WM_COMMAND:
            if (LOWORD(w) == ID_LIST && HIWORD(w) == LBN_SELCHANGE) updateDetail();
            if (HIWORD(w) == BN_CLICKED) {
                switch (LOWORD(w)) {
                    case ID_SELECT_DIR: onSelectDir(); break;
                    case ID_ADD: onAddFromText(); break;
                    case ID_ADDFILES: onAddFiles(); break;
                    case ID_REMOVE: onRemove(); break;
                    case ID_CLEAR: onClear(); break;
                    case ID_INSTALL: onInstall(); break;
                    case ID_VANILLA: onVanilla(); break;
                    case ID_SITE_WORKSHOP: openSite(L"https://steamcommunity.com/app/550/workshop/"); break;
                    case ID_SITE_GB: openSite(L"https://gamebanana.com/mods/games/3456"); break;
                    case ID_SITE_GM: openSite(L"https://www.gamemaps.com/"); break;
                    case ID_HELP: showHelp(); break;
                    case ID_SITE_MDB: openSite(L"https://www.moddb.com/games/left-4-dead-2/addons"); break;
                }
            }
            return 0;
        case WM_DROPFILES: {
            HDROP drop = (HDROP)w;
            UINT n = DragQueryFileW(drop, 0xFFFFFFFF, nullptr, 0);
            std::vector<std::wstring> paths;
            for (UINT i = 0; i < n; ++i) {
                UINT len = DragQueryFileW(drop, i, nullptr, 0);
                std::wstring p(len + 1, L'\0');
                DragQueryFileW(drop, i, p.data(), len + 1);
                p.resize(len);
                paths.push_back(p);
            }
            DragFinish(drop);
            if (!g_busy) addFiles(paths);
            return 0;
        }
        case WM_APP_LOG: {
            std::unique_ptr<std::wstring> s((std::wstring*)l);
            appendLog(*s);
            return 0;
        }
        case WM_APP_PROGRESS: {
            std::unique_ptr<Progress> p((Progress*)l);
            if (p->modIndex >= 0 && p->modIndex < (int)g_items.size()) {
                g_items[p->modIndex].state = p->state;
                if (!p->note.empty()) g_items[p->modIndex].note = p->note;
                InvalidateRect(g_list, nullptr, FALSE);
            }
            if (!p->stage.empty()) g_status = widen(p->stage);
            if (p->fraction >= 0) g_progress = p->fraction;
            invalidateProgress();
            return 0;
        }
        case WM_APP_ADDED: {
            std::unique_ptr<AddResult> r((AddResult*)l);
            int added = 0, dup = 0;
            for (auto& mod : r->mods) {
                if (addItem(mod)) ++added;
                else ++dup;
            }
            for (auto& n : r->notes) appendLog(widen(n));
            refreshList();
            setBusy(false);
            if (added > 0) SetWindowTextW(g_urls, L"");
                    std::wstring s = L"Added " + std::to_wstring(added) + L" mod(s)";
            if (dup) s += L"  (" + std::to_wstring(dup) + L" already in the list)";
            setStatus(s, 0);
            appendLog(s + L".");
            return 0;
        }
        case WM_APP_DONE: {
            std::unique_ptr<std::wstring> s((std::wstring*)l);
            setBusy(false);
            if (w) {
                setStatus(L"Done - saved to platform\\pak01_dir.vpk", 1.0);
                std::wstring full = *s +
                    L"\n\nWARNING: Joining competitive servers with addons installed this way may stop you from "
                    L"joining those servers, or can get you banned outright. Use Revert to Vanilla before playing on them.";
                MessageBoxW(h, full.c_str(), L"Done!", MB_OK | MB_ICONWARNING);
            } else {
                std::wstring first = s->substr(0, s->find(L'\n'));
                setStatus(L"Failed: " + first);
                appendLog(L"[ERROR] " + *s);
                MessageBoxW(h, s->c_str(), L"Error", MB_OK | MB_ICONERROR);
            }
            return 0;
        }
        case WM_CLOSE:
            if (g_busy && MessageBoxW(h, L"Work is still running. Quit anyway?", L"Busy",
                                      MB_YESNO | MB_ICONWARNING) != IDYES)
                return 0;
            break;
        case WM_DESTROY:
            PostQuitMessage(0);
            return 0;
    }
    return DefWindowProcW(h, m, w, l);
}

}  // namespace

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE, PWSTR, int show) {
    g_inst = inst;
    OleInitialize(nullptr);
    INITCOMMONCONTROLSEX icc{sizeof icc, ICC_STANDARD_CLASSES | ICC_LISTVIEW_CLASSES};
    InitCommonControlsEx(&icc);

    HDC sdc = GetDC(nullptr);
    g_dpi = GetDeviceCaps(sdc, LOGPIXELSX);
    ReleaseDC(nullptr, sdc);

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof wc;
    wc.lpfnWndProc = WndProc;
    wc.hInstance = inst;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = nullptr;
    wc.hIcon = LoadIconW(inst, MAKEINTRESOURCEW(1));
    wc.hIconSm = (HICON)LoadImageW(inst, MAKEINTRESOURCEW(1), IMAGE_ICON, GetSystemMetrics(SM_CXSMICON),
                                   GetSystemMetrics(SM_CYSMICON), 0);
    wc.lpszClassName = L"L4D2AddonInstallerWnd";
    RegisterClassExW(&wc);

    const DWORD style = WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN;
    // Default client size 1000x700 (logical), shrunk to fit small screens.
    RECT work;
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
    int cw = S(1000), ch = S(700);
    RECT rc{0, 0, cw, ch};
    AdjustWindowRect(&rc, style, FALSE);
    int ww = std::min<int>(rc.right - rc.left, work.right - work.left);
    int wh = std::min<int>(rc.bottom - rc.top, work.bottom - work.top);
    int x = work.left + (work.right - work.left - ww) / 2, y = work.top + (work.bottom - work.top - wh) / 2;

    HWND hwnd = CreateWindowExW(0, wc.lpszClassName, L"L4D2 Platform Installer", style, x, y, ww, wh, nullptr, nullptr,
                                inst, nullptr);
    if (!hwnd) return 1;
    ShowWindow(hwnd, show);
    UpdateWindow(hwnd);

    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        if (!IsDialogMessageW(hwnd, &msg)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }
    OleUninitialize();
    return (int)msg.wParam;
}
