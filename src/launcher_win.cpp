// ztpp — src/launcher_win.cpp: НАТИВНОЕ окно выбора ROM на Windows (Win32), по образцу
// стартап-окна eduke32 (source/duke3d/src/startwin.game.c). Реальные виджеты ОС: окно с
// SysListView32 (список ROM, report-режим), кнопки Play/Quit/Browse (GetOpenFileName —
// нативный файловый диалог), drag&drop (WM_DROPFILES), MessageBox на неподдерж. билд.
//
// ⚠⚠ НЕ ПРОВЕРЕНО СБОРКОЙ: разработка ztpp идёт на macOS, здесь нет MSVC/MinGW. Код написан
// best-effort по Win32 API — при первой сборке на Windows возможны правки. Data-слой
// (scanRoms/probeRom/makeState/saveLastRom) — общий с macOS/Linux (launcher_data.hpp).
//
// Модель eduke32: собственный цикл сообщений GetMessage/IsDialogMessage/DispatchMessage с
// сентинелом result (1=Play/0=Quit), окно ДО инициализации SDL-окна игры. CMake добавляет файл
// только на WIN32 (линкует comctl32/comdlg32/shell32).

#ifdef _WIN32

#include "launcher_data.hpp"   // launcher::Entry / scanRoms / makeState / probeRom / buildLabel / saveLastRom
#include "version.hpp"

// ⭐UNICODE ОБЯЗАТЕЛЕН: весь файл использует W-строки/W-вызовы; без него TCHAR-макросы
// (ListView_SetItemText, IDC_ARROW, …) разворачиваются в ANSI-варианты → ошибки LPWSTR→LPSTR
// (первая живая Windows-сборка, MSYS2/MinGW64, 2026-07-23).
#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <commctrl.h>
#include <commdlg.h>
#include <shellapi.h>
#include <cstdio>
#include <cwchar>       // std::swprintf
#include <string>
#include <vector>

namespace {

enum { LR_RUNNING = -1, LR_QUIT = 0, LR_PLAY = 1, LR_LANGUAGE = 2 };
enum { ID_LIST = 1001, ID_PLAY = 1002, ID_QUIT = 1003, ID_BROWSE = 1004, ID_DETAIL1 = 1005, ID_DETAIL2 = 1006,
       ID_HARDWARE, ID_SOUND, ID_MUSIC, ID_PCM, ID_VOLUME, ID_PCM_VOLUME, ID_VOICE, ID_LEVEL_HACK, ID_LANGUAGE };

struct WinCtx {
    std::vector<launcher::Entry>* entries = nullptr;
    launcher::AudioProfiles* profiles = nullptr;
    AudioSettings* audio = nullptr;
    HWND hardware = nullptr, sound = nullptr, music = nullptr, pcm = nullptr, volume = nullptr, voice = nullptr;
    HWND volumeText = nullptr;
    HWND pcmVolume = nullptr, pcmVolumeText = nullptr, pcmVolumeLabel = nullptr;
    HWND levelHack = nullptr;
    HWND list = nullptr, play = nullptr, detail1 = nullptr, detail2 = nullptr;
    int result = LR_RUNNING;
    std::string selectedPath;
};

// UTF-8 <-> wide. ⚠ Data-слой строит пути через std::filesystem::path::string(): на MinGW это
// UTF-8, на MSVC — ACP. Берём UTF-8 (как macOS/Linux); для не-ASCII путей на MSVC может понадобиться
// CP_ACP — известное ограничение best-effort.
std::wstring widen(const std::string& s) {
    if (s.empty()) return L"";
    int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), (int)s.size(), nullptr, 0);
    std::wstring w((size_t)n, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.c_str(), (int)s.size(), &w[0], n);
    return w;
}
std::string narrow(const std::wstring& w) {
    if (w.empty()) return "";
    int n = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), (int)w.size(), nullptr, 0, nullptr, nullptr);
    std::string s((size_t)n, '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.c_str(), (int)w.size(), &s[0], n, nullptr, nullptr);
    return s;
}

void setFont(HWND w, HFONT f) { SendMessageW(w, WM_SETFONT, (WPARAM)f, TRUE); }

void addColumn(HWND list, int idx, const wchar_t* title, int width, int fmt) {
    LVCOLUMNW c = {0};
    c.mask = LVCF_TEXT | LVCF_WIDTH | LVCF_FMT;
    c.fmt = fmt;
    c.cx = width;
    c.pszText = (LPWSTR)title;
    ListView_InsertColumn(list, idx, &c);
}

void populateList(WinCtx* ctx) {
    ListView_DeleteAllItems(ctx->list);
    for (int i = 0; i < (int)ctx->entries->size(); ++i) {
        const launcher::Entry& e = (*ctx->entries)[(size_t)i];
        std::wstring wfile = widen(e.file);
        LVITEMW it = {0};
        it.mask = LVIF_TEXT;
        it.iItem = i;
        it.pszText = (LPWSTR)wfile.c_str();
        ListView_InsertItem(ctx->list, &it);
        std::wstring wbuild = widen(launcher::buildLabel(e));
        wchar_t wsize[32]; std::swprintf(wsize, 32, widen(uiLang::tr("%.1f MB")).c_str(), (double)e.size / (1024.0 * 1024.0));
        std::wstring wstat = widen(launcher::buildStatus(e));
        ListView_SetItemText(ctx->list, i, 1, (LPWSTR)wbuild.c_str());
        ListView_SetItemText(ctx->list, i, 2, (LPWSTR)wsize);
        ListView_SetItemText(ctx->list, i, 3, (LPWSTR)wstat.c_str());
    }
}

int selectedIndex(WinCtx* ctx) { return ListView_GetNextItem(ctx->list, -1, LVNI_SELECTED); }

void audioLabels(WinCtx* ctx) {
    wchar_t text[32];
    int v = int(SendMessageW(ctx->volume, TBM_GETPOS, 0, 0));
    std::swprintf(text, 32, L"%d%%", v);
    SetWindowTextW(ctx->volumeText, text);
    int pcm = int(SendMessageW(ctx->pcmVolume, TBM_GETPOS, 0, 0));
    std::swprintf(text, 32, L"%d%%", pcm);
    SetWindowTextW(ctx->pcmVolumeText, text);
}

void showAudio(WinCtx* ctx, AudioSettings* audio) {
    ctx->audio = audio;
    auto values = audio ? *audio : AudioSettings{};
    for (HWND h : {ctx->hardware, ctx->sound, ctx->music, ctx->pcm, ctx->volume, ctx->voice})
        EnableWindow(h, audio != nullptr);
    for (HWND h : {ctx->pcmVolume, ctx->pcmVolumeLabel, ctx->pcmVolumeText})
        EnableWindow(h, audio && values.pcm);
    SendMessageW(ctx->hardware, CB_SETCURSEL, values.dual ? 1 : 0, 0);
    SendMessageW(ctx->sound, BM_SETCHECK, values.sound ? BST_CHECKED : BST_UNCHECKED, 0);
    SendMessageW(ctx->pcm, BM_SETCHECK, values.pcm ? BST_CHECKED : BST_UNCHECKED, 0);
    SendMessageW(ctx->music, BM_SETCHECK, values.music ? BST_CHECKED : BST_UNCHECKED, 0);
    SendMessageW(ctx->volume, TBM_SETPOS, TRUE, int(values.volume * 100 + 0.5));
    SendMessageW(ctx->pcmVolume, TBM_SETPOS, TRUE, int(values.pcmVolume * 100 + 0.5));
    SendMessageW(ctx->voice, BM_SETCHECK, values.voice ? BST_CHECKED : BST_UNCHECKED, 0);
    audioLabels(ctx);
}

void updateDetails(WinCtx* ctx) {
    SendMessageW(ctx->levelHack, BM_SETCHECK, BST_UNCHECKED, 0);
    EnableWindow(ctx->levelHack, FALSE);
    int i = selectedIndex(ctx);
    if (i < 0 || i >= (int)ctx->entries->size()) {
        SetWindowTextW(ctx->detail1, ctx->entries->empty()
            ? widen(uiLang::tr("No Zero Tolerance ROMs found — use Browse… or drag & drop a .gen/.bin/.md file")).c_str() : L"");
        SetWindowTextW(ctx->detail2, L"");
        showAudio(ctx, nullptr);
        EnableWindow(ctx->play, FALSE);
        return;
    }
    const launcher::Entry& e = (*ctx->entries)[(size_t)i];
    std::wstring d1 = widen(uiLang::tr("Title: ")).c_str() + widen(e.title) + widen(uiLang::tr("    Serial: ")).c_str() + widen(e.serial);
    std::wstring d2 = widen(uiLang::tr("Path: ")).c_str() + widen(e.path);
    SetWindowTextW(ctx->detail1, d1.c_str());
    SetWindowTextW(ctx->detail2, d2.c_str());
    showAudio(ctx, e.supported() ? &ctx->profiles->get(e) : nullptr);
    EnableWindow(ctx->levelHack, e.needsConsent());
    EnableWindow(ctx->play, e.canPlay(false));
}

void doPlay(HWND hwnd, WinCtx* ctx) {
    int i = selectedIndex(ctx);
    if (i < 0 || i >= (int)ctx->entries->size()) return;
    const launcher::Entry& e = (*ctx->entries)[(size_t)i];
    if (!e.canPlay(SendMessageW(ctx->levelHack, BM_GETCHECK, 0, 0) == BST_CHECKED)) return;
    if (e.needsConsent() &&
        MessageBoxW(hwnd, widen(launcher::riskWarning()).c_str(), widen(uiLang::tr("Launch this level hack?")).c_str(),
                    MB_YESNO | MB_ICONWARNING | MB_DEFBUTTON2) != IDYES) return;
    ctx->selectedPath = e.path;
    ctx->result = LR_PLAY;
}

void addRom(HWND hwnd, WinCtx* ctx, const std::wstring& wpath) {
    launcher::Entry e;
    if (!launcher::probeRom(narrow(wpath), e, /*keepUnknown=*/true)) {
        MessageBoxW(hwnd, widen(uiLang::tr("The file does not look like a Sega Mega Drive / Genesis ROM.")).c_str(),
                    widen(uiLang::tr("Not a Mega Drive ROM")).c_str(), MB_OK | MB_ICONWARNING);
        return;
    }
    for (int i = 0; i < (int)ctx->entries->size(); ++i)
        if ((*ctx->entries)[(size_t)i].path == e.path) {
            ListView_SetItemState(ctx->list, i, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
            ListView_EnsureVisible(ctx->list, i, FALSE);
            return;
        }
    ctx->entries->insert(ctx->entries->begin(), e);
    populateList(ctx);
    ListView_SetItemState(ctx->list, 0, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
    ListView_EnsureVisible(ctx->list, 0, FALSE);
}

void doBrowse(HWND hwnd, WinCtx* ctx) {
    wchar_t file[MAX_PATH] = {0};
    OPENFILENAMEW ofn = {0};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = hwnd;
    ofn.lpstrFilter = uiLang::russian()
        ? L"ROM Mega Drive (*.gen;*.bin;*.md)\0*.gen;*.bin;*.md\0Все файлы (*.*)\0*.*\0"
        : L"Mega Drive ROM (*.gen;*.bin;*.md)\0*.gen;*.bin;*.md\0All files (*.*)\0*.*\0";
    ofn.lpstrFile = file;
    ofn.nMaxFile = MAX_PATH;
    const auto title = widen(uiLang::tr("Choose a Mega Drive ROM"));
    ofn.lpstrTitle = title.c_str();
    ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_HIDEREADONLY;
    if (GetOpenFileNameW(&ofn))
        addRom(hwnd, ctx, std::wstring(file));
}

LRESULT CALLBACK wndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    WinCtx* ctx = (WinCtx*)GetWindowLongPtrW(hwnd, GWLP_USERDATA);
    switch (msg) {
        case WM_CREATE: {
            CREATESTRUCTW* cs = (CREATESTRUCTW*)lp;
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, (LONG_PTR)cs->lpCreateParams);
            return 0;
        }
        case WM_HSCROLL:
            if (ctx && ctx->audio) {
                if (reinterpret_cast<HWND>(lp) == ctx->volume)
                    ctx->audio->volume = SendMessageW(ctx->volume, TBM_GETPOS, 0, 0) / 100.0;
                if (reinterpret_cast<HWND>(lp) == ctx->pcmVolume)
                    ctx->audio->pcmVolume = SendMessageW(ctx->pcmVolume, TBM_GETPOS, 0, 0) / 100.0;
                audioLabels(ctx);
            }
            return 0;
        case WM_COMMAND:
            switch (LOWORD(wp)) {
                case ID_LANGUAGE:
                    if (HIWORD(wp) == CBN_SELCHANGE) ctx->result = LR_LANGUAGE;
                    return 0;
                case ID_HARDWARE:
                    if (ctx->audio && HIWORD(wp) == CBN_SELCHANGE)
                        ctx->audio->dual = SendMessageW(ctx->hardware, CB_GETCURSEL, 0, 0) == 1;
                    return 0;
                case ID_SOUND: case ID_MUSIC: case ID_PCM: case ID_VOICE:
                    if (ctx->audio && HIWORD(wp) == BN_CLICKED) {
                        bool on = SendMessageW(reinterpret_cast<HWND>(lp), BM_GETCHECK, 0, 0) == BST_CHECKED;
                        if (LOWORD(wp) == ID_SOUND) ctx->audio->sound = on;
                        else if (LOWORD(wp) == ID_VOICE) ctx->audio->voice = on;
                        else if (LOWORD(wp) == ID_PCM) {
                            ctx->audio->pcm = on;
                            showAudio(ctx, ctx->audio);
                        } else ctx->audio->music = on;
                    }
                    return 0;
                case ID_LEVEL_HACK:
                    EnableWindow(ctx->play, SendMessageW(ctx->levelHack, BM_GETCHECK, 0, 0) == BST_CHECKED);
                    return 0;
                case ID_PLAY:   doPlay(hwnd, ctx); return 0;
                case ID_QUIT:
                case IDCANCEL:  ctx->result = LR_QUIT; return 0;   // IDCANCEL = Esc через IsDialogMessage
                case ID_BROWSE: doBrowse(hwnd, ctx); return 0;
            }
            return 0;
        case WM_NOTIFY: {
            NMHDR* nh = (NMHDR*)lp;
            if (nh->idFrom == ID_LIST) {
                if (nh->code == NM_CUSTOMDRAW) {
                    NMLVCUSTOMDRAW* cd = (NMLVCUSTOMDRAW*)lp;
                    if (cd->nmcd.dwDrawStage == CDDS_PREPAINT) return CDRF_NOTIFYITEMDRAW;
                    if (cd->nmcd.dwDrawStage == CDDS_ITEMPREPAINT && ctx) {
                        size_t i = (size_t)cd->nmcd.dwItemSpec;
                        if (i < ctx->entries->size()) {
                            const launcher::Entry& e = (*ctx->entries)[i];
                            switch (launcher::buildTextTone(e)) {
                                case launcher::TextTone::Green:  cd->clrText = RGB(51, 184, 77);  break;
                                case launcher::TextTone::Yellow: cd->clrText = RGB(217, 169, 28); break;
                                case launcher::TextTone::Red:    cd->clrText = RGB(230, 64, 56);  break;
                                default: if (!e.supported()) cd->clrText = RGB(136, 136, 136); break;
                            }
                        }
                        return CDRF_NEWFONT;
                    }
                }
                if (nh->code == LVN_ITEMCHANGED) { updateDetails(ctx); return 0; }
                if (nh->code == NM_DBLCLK)       { doPlay(hwnd, ctx); return 0; }
            }
            return 0;
        }
        case WM_DROPFILES: {
            HDROP drop = (HDROP)wp;
            wchar_t path[MAX_PATH];
            if (DragQueryFileW(drop, 0, path, MAX_PATH)) addRom(hwnd, ctx, std::wstring(path));
            DragFinish(drop);
            return 0;
        }
        case WM_CLOSE:
            if (ctx) ctx->result = LR_QUIT;
            return 0;
        default:
            return DefWindowProcW(hwnd, msg, wp, lp);
    }
}

} // anonymous namespace

namespace launcher {

LaunchChoice runNative(const std::string& preselect, AudioProfiles& audio) {
    State st = makeState(preselect);   // общий скан + предвыбор (печатает список найденных ROM)

    INITCOMMONCONTROLSEX icc = { sizeof(icc), ICC_LISTVIEW_CLASSES | ICC_BAR_CLASSES };
    InitCommonControlsEx(&icc);

    HINSTANCE hInst = GetModuleHandleW(nullptr);
    const wchar_t* CLASS = L"ZtppLauncherWin";
    WNDCLASSEXW wc = {0};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = wndProc;
    wc.hInstance = hInst;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
    wc.lpszClassName = CLASS;
    RegisterClassExW(&wc);

    // Клиент 640×496 → размер окна с рамкой.
    const int CW = 640, CH = 496;
    RECT wr = { 0, 0, CW, CH };
    DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;
    AdjustWindowRectEx(&wr, style, FALSE, 0);
    int sw = GetSystemMetrics(SM_CXSCREEN), sh = GetSystemMetrics(SM_CYSCREEN);
    int ww = wr.right - wr.left, wh = wr.bottom - wr.top;

    for (;;) {
    WinCtx ctx;
    ctx.entries = &st.entries;
    ctx.profiles = &audio;

    wchar_t wt[64]; _snwprintf(wt, 64, widen(uiLang::tr("ZTPP v%hs — Select a ROM")).c_str(), ztppVersion());
    HWND hwnd = CreateWindowExW(WS_EX_ACCEPTFILES, CLASS, wt, style,
        (sw - ww) / 2, (sh - wh) / 2, ww, wh, nullptr, nullptr, hInst, &ctx);
    if (!hwnd) { std::fprintf(stderr, "launcher: CreateWindow failed, SDL fallback\n"); return {preselect, {}}; }

    HFONT font = (HFONT)GetStockObject(DEFAULT_GUI_FONT);

    // Список ROM (report-режим, полная строка)
    ctx.list = CreateWindowExW(0, WC_LISTVIEWW, L"",
        WS_CHILD | WS_VISIBLE | WS_BORDER | LVS_REPORT | LVS_SINGLESEL | LVS_SHOWSELALWAYS,
        12, 12, 616, 300, hwnd, (HMENU)ID_LIST, hInst, nullptr);
    ListView_SetExtendedListViewStyle(ctx.list, LVS_EX_FULLROWSELECT | LVS_EX_GRIDLINES);
    setFont(ctx.list, font);
    addColumn(ctx.list, 0, widen(uiLang::tr("File")).c_str(),   215, LVCFMT_LEFT);
    addColumn(ctx.list, 1, widen(uiLang::tr("Build")).c_str(),  190, LVCFMT_LEFT);
    addColumn(ctx.list, 2, widen(uiLang::tr("Size")).c_str(),   70,  LVCFMT_RIGHT);
    addColumn(ctx.list, 3, widen(uiLang::tr("Status")).c_str(), 135, LVCFMT_LEFT);

    ctx.detail1 = CreateWindowExW(0, L"STATIC", L"", WS_CHILD | WS_VISIBLE | SS_LEFTNOWORDWRAP,
        12, 320, 616, 18, hwnd, (HMENU)ID_DETAIL1, hInst, nullptr);
    ctx.detail2 = CreateWindowExW(0, L"STATIC", L"", WS_CHILD | WS_VISIBLE | SS_PATHELLIPSIS,
        12, 340, 616, 18, hwnd, (HMENU)ID_DETAIL2, hInst, nullptr);
    setFont(ctx.detail1, font); setFont(ctx.detail2, font);

    auto control = [&](LPCWSTR type, LPCWSTR text, DWORD flags, int x, int y, int w, int h, int id) {
        HWND child = CreateWindowExW(0, type, text, WS_CHILD | WS_VISIBLE | flags,
            x, y, w, h, hwnd, (HMENU)(INT_PTR)id, hInst, nullptr);
        setFont(child, font);
        return child;
    };
    control(L"STATIC", widen(uiLang::tr("Audio")).c_str(), 0, 12, 372, 60, 18, 0);
    ctx.hardware = control(L"COMBOBOX", L"", WS_TABSTOP | CBS_DROPDOWNLIST, 84, 368, 165, 100, ID_HARDWARE);
    SendMessageW(ctx.hardware, CB_ADDSTRING, 0, (LPARAM)widen(uiLang::tr("Original YM2612")).c_str());
    SendMessageW(ctx.hardware, CB_ADDSTRING, 0, (LPARAM)widen(uiLang::tr("Dual YM2612")).c_str());
    ctx.sound = control(L"BUTTON", widen(uiLang::tr("Sound")).c_str(), WS_TABSTOP | BS_AUTOCHECKBOX, 276, 368, 80, 24, ID_SOUND);
    ctx.music = control(L"BUTTON", widen(uiLang::tr("Music")).c_str(), WS_TABSTOP | BS_AUTOCHECKBOX, 365, 368, 80, 24, ID_MUSIC);
    ctx.pcm = control(L"BUTTON", widen(uiLang::tr("PCM MUSIC")).c_str(), WS_TABSTOP | BS_AUTOCHECKBOX, 465, 368, 135, 24, ID_PCM);
    control(L"STATIC", widen(uiLang::tr("Volume")).c_str(), 0, 12, 396, 130, 18, 0);
    ctx.pcmVolumeLabel = control(L"STATIC", widen(uiLang::tr("PCM music volume")).c_str(), 0, 224, 396, 130, 18, 0);
    ctx.voice = control(L"BUTTON", widen(uiLang::tr("Voice")).c_str(), WS_TABSTOP | BS_AUTOCHECKBOX, 436, 405, 130, 24, ID_VOICE);
    ctx.volume = control(TRACKBAR_CLASSW, L"", WS_TABSTOP | TBS_NOTICKS, 12, 415, 192, 26, ID_VOLUME);
    ctx.pcmVolume = control(TRACKBAR_CLASSW, L"", WS_TABSTOP | TBS_NOTICKS, 224, 415, 192, 26, ID_PCM_VOLUME);
    SendMessageW(ctx.volume, TBM_SETRANGE, TRUE, MAKELPARAM(0,100));
    SendMessageW(ctx.pcmVolume, TBM_SETRANGE, TRUE, MAKELPARAM(0,100));
    ctx.volumeText = control(L"STATIC", L"", SS_RIGHT, 152, 396, 52, 18, 0);
    ctx.pcmVolumeText = control(L"STATIC", L"", SS_RIGHT, 364, 396, 52, 18, 0);

    ctx.levelHack = control(L"BUTTON", widen(uiLang::tr("Level Hack")).c_str(), WS_TABSTOP | BS_AUTOCHECKBOX,
                            132, 453, 148, 24, ID_LEVEL_HACK);
    HWND language = control(L"COMBOBOX", L"", WS_TABSTOP | CBS_DROPDOWNLIST, 280, 453, 124, 96, ID_LANGUAGE);
    SendMessageW(language, CB_ADDSTRING, 0, (LPARAM)L"English");
    SendMessageW(language, CB_ADDSTRING, 0, (LPARAM)L"Русский");
    SendMessageW(language, CB_SETCURSEL, uiLang::russian() ? 1 : 0, 0);
    HWND browse = CreateWindowExW(0, L"BUTTON", widen(uiLang::tr("Browse…")).c_str(),
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
        12, 450, 100, 30, hwnd, (HMENU)ID_BROWSE, hInst, nullptr);
    HWND quit = CreateWindowExW(0, L"BUTTON", widen(uiLang::tr("Quit")).c_str(),
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
        420, 450, 100, 30, hwnd, (HMENU)ID_QUIT, hInst, nullptr);
    ctx.play = CreateWindowExW(0, L"BUTTON", widen(uiLang::tr("Play")).c_str(),
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_DEFPUSHBUTTON,
        528, 450, 100, 30, hwnd, (HMENU)ID_PLAY, hInst, nullptr);
    setFont(browse, font); setFont(quit, font); setFont(ctx.play, font);

    populateList(&ctx);
    if (st.sel >= 0 && st.sel < (int)st.entries.size()) {
        ListView_SetItemState(ctx.list, st.sel, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
        ListView_EnsureVisible(ctx.list, st.sel, FALSE);
    }
    updateDetails(&ctx);

    ShowWindow(hwnd, SW_SHOW);
    SetForegroundWindow(hwnd);

    // Цикл сообщений с сентинелом (как startwin_run в eduke32).
    MSG msg;
    while (ctx.result == LR_RUNNING && GetMessageW(&msg, nullptr, 0, 0) > 0) {
        if (!IsDialogMessageW(hwnd, &msg)) {   // Tab/Enter/Esc-навигация между контролами
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }

    st.sel = selectedIndex(&ctx);
    DestroyWindow(hwnd);
    if (ctx.result == LR_LANGUAGE) { uiLang::toggle(); continue; }
    UnregisterClassW(CLASS, hInst);

    std::string out = (ctx.result == LR_PLAY) ? ctx.selectedPath : std::string();
    if (!out.empty()) { std::printf("launcher: selected %s\n", out.c_str()); }
    else                std::printf("launcher: no ROM selected, exit\n");
    return selectedRom(st, out);
    }
}

} // namespace launcher

#endif // _WIN32
