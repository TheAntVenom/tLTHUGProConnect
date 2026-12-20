/*
 * tLTHUGPro Connect
 *
 * Lets the player pick THUG Pro or reTHAWed, puts the redirect DLL
 * (dinput8.dll) in that game's folder, starts the game with our server, and
 * removes the DLL again once the game has closed. Nothing else on the PC is
 * changed: no hosts file, no registry. Settings live in
 * %APPDATA%\tLTHUGProConnect\settings.ini; "Remove from PC" deletes those and
 * any DLL left behind.
 *
 * At start it asks GitHub for the number of the latest release, unless that's
 * turned off. It never downloads anything: it only offers to open the page.
 *
 * The DLL only redirects *.openspy.net, so in reTHAWed it takes over the
 * "OpenSpy" server option and leaves its other server options alone.
 */
#define WIN32_LEAN_AND_MEAN
#define UNICODE
#define _UNICODE
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <commdlg.h>
#include <shellapi.h>
#include <shobjidl.h>
#include <tlhelp32.h>
#include <uxtheme.h>
#include <dwmapi.h>
#include <winhttp.h>
#include <stdio.h>
#include <wchar.h>
#include "resource.h"

#define MARKER "THUGPRO-CLAN-REDIRECT"
#define APPNAME L"tLTHUGPro Connect"
/* Server used unless the player enters another one. Always a name, never an address:
   the name can be pointed at a new server without anyone needing a new version. */
#define DEFAULT_SERVER L"play.thug.pro"

#define PROJECT L"TheAntVenom/tLTHUGProConnect"
#define RELEASE_PAGE L"https://github.com/" PROJECT L"/releases/latest"
#ifndef UPDATE_HOST /* a test build asks a server on this PC instead */
#define UPDATE_HOST L"api.github.com"
#define UPDATE_PORT INTERNET_DEFAULT_HTTPS_PORT
#define UPDATE_FLAGS WINHTTP_FLAG_SECURE
#endif

typedef struct {
    const wchar_t *name;      /* shown to the player */
    const wchar_t *key;       /* settings key for its folder */
    const wchar_t *exe_key;   /* settings key for a custom game file in that folder */
    const wchar_t *asi_key;   /* settings key for "this game has a custom dinput8.dll" */
    const wchar_t *need_exe;  /* must be in the folder */
    const wchar_t *pick_exe;  /* what the player is asked to find */
    const wchar_t *launch[2]; /* first one that exists is started */
    const wchar_t *procs[3];  /* any of these running = still playing */
    const wchar_t *tip;       /* extra line in the "playing" window */
} GAME;

static const GAME GAMES[] = {
    {L"THUG Pro", L"gamedir", L"gameexe", L"gameasi", L"THUGPro.exe", L"THUGPro.exe",
     {L"THUGProLauncher.exe", L"THUGPro.exe"}, {L"THUGPro.exe", L"THUGProLauncher.exe", NULL}, L""},
    {L"reTHAWed", L"rethaweddir", L"rethawedexe", L"rethawedasi", L"reTHAWed.exe", L"THAW.exe",
     {L"reTHAWed.exe", NULL}, {L"reTHAWed.exe", L"THAW.exe", L"ReTHAWedLaunch.exe"},
     L"In reTHAWed's online menu, set the server to OpenSpy.\n\n"},
};
static const GAME *g_game = &GAMES[0];

static wchar_t g_server[256];
static int g_change;                  /* Shift held: show the server/folder window */
static wchar_t g_gamedir[MAX_PATH];
static wchar_t g_exe[MAX_PATH];       /* custom game file in g_gamedir, started as is; empty = the usual ones */
static wchar_t g_notice[MAX_PATH + 100];
static wchar_t g_settings_dir[MAX_PATH];
static wchar_t g_settings[MAX_PATH];
static HANDLE g_launcher;
static int g_cleaned;
/* Some players keep an ASI loader as the game folder's dinput8.dll. It is
   never touched: our redirect goes in as an .asi plugin it loads instead. Known
   loaders are recognised; this setting (off by default) is for any other. */
static int g_asi;
/* THUG Pro's launcher doesn't get along with every custom build of the game: start the game itself. */
static int g_direct;
static int g_checknew = 1;            /* look for a new version at start */
#define ASI_DIR L"scripts"
#define ASI_NAME L"scripts\\tLTHUGProConnect.asi"

/* ---------- small helpers ---------- */
static int file_exists(const wchar_t *p)
{
    DWORD a = GetFileAttributesW(p);
    return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY);
}

static void join(wchar_t *out, const wchar_t *dir, const wchar_t *name)
{
    swprintf(out, MAX_PATH, L"%s\\%s", dir, name);
}

static int valid_gamedir(const wchar_t *dir)
{
    wchar_t p[MAX_PATH];
    if (!dir[0])
        return 0;
    join(p, dir, g_exe[0] ? g_exe : g_game->need_exe);
    return file_exists(p);
}

static void trim(wchar_t *s)
{
    wchar_t *a = s, *e;
    while (*a == L' ' || *a == L'\t')
        a++;
    memmove(s, a, (wcslen(a) + 1) * sizeof(wchar_t));
    e = s + wcslen(s);
    while (e > s && (e[-1] == L' ' || e[-1] == L'\t'))
        *--e = 0;
}

static int server_ok(const wchar_t *s)
{
    if (!s[0] || wcslen(s) > 253)
        return 0;
    for (; *s; s++)
        if (!(iswalnum(*s) || *s == L'.' || *s == L'-'))
            return 0;
    return 1;
}

/* Can we open a connection to the server's game-list port within a few seconds? */
static int server_alive(const wchar_t *server)
{
    ADDRINFOW hints = {0}, *res = NULL, *a;
    int alive = 0;
    if (!server[0])
        return 0;
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;
    if (GetAddrInfoW(server, L"28910", &hints, &res) != 0)
        return 0;
    for (a = res; a && !alive; a = a->ai_next) {
        SOCKET s = socket(a->ai_family, SOCK_STREAM, IPPROTO_TCP);
        u_long nb = 1;
        fd_set w, e;
        struct timeval tv = {3, 0};
        if (s == INVALID_SOCKET)
            continue;
        ioctlsocket(s, FIONBIO, &nb);
        connect(s, a->ai_addr, (int)a->ai_addrlen);
        FD_ZERO(&w);
        FD_ZERO(&e);
        FD_SET(s, &w);
        FD_SET(s, &e);
        if (select(0, NULL, &w, &e, &tv) == 1 && FD_ISSET(s, &w))
            alive = 1;
        closesocket(s);
    }
    FreeAddrInfoW(res);
    return alive;
}

/* ---------- dark windows ---------- */
#define C_BACK  RGB(30, 31, 34)
#define C_FIELD RGB(43, 45, 49)
#define C_TEXT  RGB(230, 230, 230)

/* Title-bar (small) and taskbar/Alt-Tab (big) icons from the app's own icon. */
static void set_icons(HWND dlg)
{
    HINSTANCE inst = GetModuleHandleW(NULL);
    HICON large = (HICON)LoadImageW(inst, MAKEINTRESOURCEW(IDI_APP), IMAGE_ICON, GetSystemMetrics(SM_CXICON),
                                  GetSystemMetrics(SM_CYICON), LR_DEFAULTCOLOR);
    HICON tiny = (HICON)LoadImageW(inst, MAKEINTRESOURCEW(IDI_APP), IMAGE_ICON, GetSystemMetrics(SM_CXSMICON),
                                    GetSystemMetrics(SM_CYSMICON), LR_DEFAULTCOLOR);
    SendMessageW(dlg, WM_SETICON, ICON_BIG, (LPARAM)large);
    SendMessageW(dlg, WM_SETICON, ICON_SMALL, (LPARAM)tiny);
}

static BOOL CALLBACK dark_child(HWND w, LPARAM lp)
{
    wchar_t cls[32];
    LONG kind = GetWindowLongW(w, GWL_STYLE) & BS_TYPEMASK;
    (void)lp;
    GetClassNameW(w, cls, 32);
    if (_wcsicmp(cls, L"Button") == 0 && kind == BS_AUTOCHECKBOX)
        SetWindowTheme(w, L"", L""); /* themed check boxes ignore our text colour */
    else if (_wcsicmp(cls, L"Edit") == 0)
        SetWindowTheme(w, L"DarkMode_CFD", NULL);
    else
        SetWindowTheme(w, L"DarkMode_Explorer", NULL);
    return TRUE;
}

/* Call from WM_INITDIALOG. On Windows versions without dark controls only the colours change. */
static void dress(HWND dlg)
{
    BOOL on = TRUE;
    wchar_t at[32];
    int x, y;
    set_icons(dlg);
    DwmSetWindowAttribute(dlg, 20 /* DWMWA_USE_IMMERSIVE_DARK_MODE */, &on, sizeof(on));
    EnumChildWindows(dlg, dark_child, 0);
    /* For testing: open the windows at this place ("x,y"). */
    if (GetEnvironmentVariableW(L"TLTCONNECT_WINDOW_AT", at, 32) && swscanf_s(at, L"%d,%d", &x, &y) == 2)
        SetWindowPos(dlg, NULL, x, y, 0, 0, SWP_NOSIZE | SWP_NOZORDER);
}

/* The dialogs' colours; returns the brush for WM_CTLCOLOR* messages, 0 for anything else. */
static INT_PTR dark_colours(UINT msg, WPARAM wp)
{
    static HBRUSH back, field;
    if (!back) {
        back = CreateSolidBrush(C_BACK);
        field = CreateSolidBrush(C_FIELD);
    }
    if (msg == WM_CTLCOLOREDIT) {
        SetTextColor((HDC)wp, C_TEXT);
        SetBkColor((HDC)wp, C_FIELD);
        return (INT_PTR)field;
    }
    if (msg == WM_CTLCOLORDLG || msg == WM_CTLCOLORSTATIC || msg == WM_CTLCOLORBTN) {
        SetTextColor((HDC)wp, C_TEXT);
        SetBkColor((HDC)wp, C_BACK);
        return (INT_PTR)back;
    }
    return 0;
}

static void allow_dark_controls(void)
{
    /* uxtheme's SetPreferredAppMode has no name, only number 135 (Windows 10 1903 and later). */
    typedef LONG(WINAPI * RTLGETVERSION)(OSVERSIONINFOW *);
    typedef int(WINAPI * SETMODE)(int);
    OSVERSIONINFOW v = {sizeof(v)};
    RTLGETVERSION ver = (RTLGETVERSION)GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "RtlGetVersion");
    HMODULE ux = LoadLibraryExW(L"uxtheme.dll", NULL, LOAD_LIBRARY_SEARCH_SYSTEM32);
    SETMODE set = ux ? (SETMODE)GetProcAddress(ux, MAKEINTRESOURCEA(135)) : NULL;
    if (ver && ver(&v) == 0 && v.dwBuildNumber >= 18362 && set)
        set(2 /* always dark */);
}

/* A dark stand-in for MessageBox: MB_OK or MB_YESNO, with the usual icons. */
typedef struct {
    const wchar_t *text;
    UINT flags;
} BOX;

static INT_PTR CALLBACK box_proc(HWND dlg, UINT msg, WPARAM wp, LPARAM lp)
{
    INT_PTR brush = dark_colours(msg, wp);
    if (brush)
        return brush;
    if (msg == WM_INITDIALOG) {
        const BOX *b = (const BOX *)lp;
        HWND text = GetDlgItem(dlg, IDC_BOXTEXT), yes = GetDlgItem(dlg, IDOK), no = GetDlgItem(dlg, IDCANCEL);
        UINT icon = b->flags & MB_ICONMASK;
        RECT t, w, btn;
        HDC dc = GetDC(text);
        HGDIOBJ old = SelectObject(dc, (HGDIOBJ)SendMessageW(text, WM_GETFONT, 0, 0));
        int grow, i;
        SetWindowTextW(text, b->text);
        SendDlgItemMessageW(dlg, IDC_BOXICON, STM_SETICON,
                            (WPARAM)LoadIconW(NULL, icon == MB_ICONERROR        ? IDI_ERROR
                                                    : icon == MB_ICONWARNING    ? IDI_WARNING
                                                    : icon == MB_ICONQUESTION   ? IDI_QUESTION
                                                                                : IDI_INFORMATION), 0);
        /* Make the window as tall as the text needs. */
        GetClientRect(text, &t);
        i = t.bottom;
        DrawTextW(dc, b->text, -1, &t, DT_CALCRECT | DT_WORDBREAK | DT_NOPREFIX);
        SelectObject(dc, old);
        ReleaseDC(text, dc);
        grow = t.bottom > i ? t.bottom - i : 0;
        GetClientRect(text, &t);
        SetWindowPos(text, NULL, 0, 0, t.right, t.bottom + grow, SWP_NOMOVE | SWP_NOZORDER);
        for (i = 0; i < 2; i++) {
            HWND c = i ? no : yes;
            GetWindowRect(c, &btn);
            MapWindowPoints(NULL, dlg, (POINT *)&btn, 2);
            SetWindowPos(c, NULL, btn.left, btn.top + grow, 0, 0, SWP_NOSIZE | SWP_NOZORDER);
        }
        GetWindowRect(dlg, &w);
        SetWindowPos(dlg, NULL, w.left, w.top - grow / 2, w.right - w.left, w.bottom - w.top + grow, SWP_NOZORDER);
        if (b->flags & MB_YESNO) {
            SetWindowTextW(yes, L"Yes");
            SetWindowTextW(no, L"No");
        } else {
            ShowWindow(yes, SW_HIDE);
            SetWindowTextW(no, L"OK");
            SendMessageW(dlg, DM_SETDEFID, IDCANCEL, 0);
            SetFocus(no);
        }
        dress(dlg);
        MessageBeep(icon);
        return (b->flags & MB_YESNO) != 0;
    }
    if (msg == WM_COMMAND && (LOWORD(wp) == IDOK || LOWORD(wp) == IDCANCEL)) {
        EndDialog(dlg, LOWORD(wp));
        return TRUE;
    }
    return FALSE;
}

static int box(HWND owner, const wchar_t *text, UINT flags)
{
    BOX b;
    INT_PTR r;
    b.text = text;
    b.flags = flags;
    r = DialogBoxParamW(GetModuleHandleW(NULL), MAKEINTRESOURCEW(IDD_BOX), owner, box_proc, (LPARAM)&b);
    if (r <= 0)
        return MessageBoxW(owner, text, APPNAME, flags);
    return flags & MB_YESNO ? (r == IDOK ? IDYES : IDNO) : IDOK;
}

/* ---------- new versions ---------- */
#define WM_NEWVERSION (WM_APP + 1)
static wchar_t g_newversion[80];      /* text for the button; written once, before g_isnew is set */
static volatile LONG g_isnew;
static HWND volatile g_window;        /* the main menu or the "playing" window, while open */

/* Is the release named in GitHub's answer newer than this one? Only its three numbers are used. */
static int newer_version(const char *answer, int v[3])
{
    int mine[3], i, n;
    const char *p = strstr(answer, "\"tag_name\"");
    if (!p)
        return 0;
    p += 10;
    while (*p == ' ' || *p == ':')
        p++;
    if (*p++ != '"')
        return 0;
    if (*p == 'v')
        p++;
    n = 0;
    if (sscanf_s(p, "%4d.%4d.%4d%n", &v[0], &v[1], &v[2], &n) != 3 || !n || p[n] != '"')
        return 0;
    if (v[0] < 0 || v[1] < 0 || v[2] < 0 || sscanf_s(VERSION_TEXT, "%d.%d.%d", &mine[0], &mine[1], &mine[2]) != 3)
        return 0;
    for (i = 0; i < 3; i++)
        if (v[i] != mine[i])
            return v[i] > mine[i];
    return 0;
}

/* Runs beside the windows, so nothing waits for it. Whatever goes wrong, the player isn't bothered. */
static DWORD WINAPI look_for_new_version(LPVOID unused)
{
    static char answer[65536];
    DWORD status = 0, size = sizeof(status), got, have = 0;
    HINTERNET net, site = NULL, ask = NULL;
    int v[3];
    (void)unused;
    net = WinHttpOpen(L"tLTHUGProConnect", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, WINHTTP_NO_PROXY_NAME,
                      WINHTTP_NO_PROXY_BYPASS, 0);
    if (net) {
        DWORD tls = WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_2;
        WinHttpSetOption(net, WINHTTP_OPTION_SECURE_PROTOCOLS, &tls, sizeof(tls));
        WinHttpSetTimeouts(net, 5000, 5000, 5000, 5000);
        site = WinHttpConnect(net, UPDATE_HOST, UPDATE_PORT, 0);
    }
    if (site)
        ask = WinHttpOpenRequest(site, L"GET", L"/repos/" PROJECT L"/releases/latest", NULL, WINHTTP_NO_REFERER,
                                 WINHTTP_DEFAULT_ACCEPT_TYPES, UPDATE_FLAGS);
    if (ask && WinHttpSendRequest(ask, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) &&
        WinHttpReceiveResponse(ask, NULL) &&
        WinHttpQueryHeaders(ask, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX,
                            &status, &size, WINHTTP_NO_HEADER_INDEX) && status == 200) {
        while (have < sizeof(answer) - 1 && WinHttpReadData(ask, answer + have, sizeof(answer) - 1 - have, &got) && got)
            have += got;
        answer[have] = 0;
        if (newer_version(answer, v)) {
            HWND w;
            swprintf(g_newversion, 80, L"Version %d.%d.%d is out: open the download page", v[0], v[1], v[2]);
            InterlockedExchange(&g_isnew, 1);
            w = g_window;
            if (w)
                PostMessageW(w, WM_NEWVERSION, 0, 0);
        }
    }
    if (ask)
        WinHttpCloseHandle(ask);
    if (site)
        WinHttpCloseHandle(site);
    if (net)
        WinHttpCloseHandle(net);
    return 0;
}

/* Shows the button once there is something to show. The main menu is made taller for it. */
static void show_new_version(HWND dlg, int grow)
{
    HWND b = GetDlgItem(dlg, IDC_NEWVERSION);
    RECT r = {0, 0, 0, 24}, w;
    if (!g_isnew || !g_checknew || (GetWindowLongW(b, GWL_STYLE) & WS_VISIBLE))
        return;
    SetWindowTextW(b, g_newversion);
    ShowWindow(b, SW_SHOWNA);
    if (grow) {
        MapDialogRect(dlg, &r);
        GetWindowRect(dlg, &w);
        SetWindowPos(dlg, NULL, 0, 0, w.right - w.left, w.bottom - w.top + r.bottom, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
    }
}

static void open_release_page(HWND dlg)
{
    ShellExecuteW(dlg, L"open", RELEASE_PAGE, NULL, NULL, SW_SHOWNORMAL);
}

/* ---------- settings ---------- */
static void load_settings(void)
{
    wchar_t appdata[MAX_PATH];
    GetEnvironmentVariableW(L"APPDATA", appdata, MAX_PATH);
    join(g_settings_dir, appdata, L"tLTHUGProConnect");
    join(g_settings, g_settings_dir, L"settings.ini");
    /* Only an address the player entered is kept. Older versions always wrote "server", also for
       the built-in one, which has moved since: that entry is no longer read. */
    GetPrivateProfileStringW(L"clan", L"customserver", L"", g_server, 256, g_settings);
}

/* The redirect DLL's troubleshooting log, also under the name it had at first. */
static void remove_logs(void)
{
    wchar_t temp[MAX_PATH], p[MAX_PATH + 32];
    DWORD n = GetTempPathW(MAX_PATH, temp);
    if (!n || n >= MAX_PATH)
        return;
    swprintf(p, MAX_PATH + 32, L"%stLTHUGProConnect.log", temp);
    DeleteFileW(p);
    swprintf(p, MAX_PATH + 32, L"%sthugpro-clan.log", temp);
    DeleteFileW(p);
}

static int last_game(void)
{
    return GetPrivateProfileIntW(L"clan", L"lastgame", 0, g_settings) == 1 ? 1 : 0;
}

/* Folder for the chosen game: saved one, else the usual install place. */
static void load_gamedir(void)
{
    GetPrivateProfileStringW(L"clan", g_game->key, L"", g_gamedir, MAX_PATH, g_settings);
    GetPrivateProfileStringW(L"clan", g_game->exe_key, L"", g_exe, MAX_PATH, g_settings);
    /* "asiloader" is from older versions, which had one setting for both games. */
    g_asi = GetPrivateProfileIntW(L"clan", g_game->asi_key,
                                  GetPrivateProfileIntW(L"clan", L"asiloader", 0, g_settings), g_settings) == 1;
    if (valid_gamedir(g_gamedir))
        return;
    g_gamedir[0] = 0;
    if (g_exe[0]) { /* ask, rather than quietly start the normal game instead */
        swprintf(g_notice, MAX_PATH + 100, L"Couldn't find your custom game file, %s.\n", g_exe);
        g_exe[0] = 0;
        g_change = 1;
        return;
    }
    if (g_game == &GAMES[0]) {
        wchar_t local[MAX_PATH];
        GetEnvironmentVariableW(L"LOCALAPPDATA", local, MAX_PATH);
        join(g_gamedir, local, L"THUG Pro");
        if (!valid_gamedir(g_gamedir))
            g_gamedir[0] = 0;
    }
}

static void save_settings(void)
{
    CreateDirectoryW(g_settings_dir, NULL);
    WritePrivateProfileStringW(L"clan", L"customserver",
                               _wcsicmp(g_server, DEFAULT_SERVER) == 0 ? NULL : g_server, g_settings);
    WritePrivateProfileStringW(L"clan", L"server", NULL, g_settings); /* from older versions */
    if (g_gamedir[0]) { /* not found (any more): keep what was saved, so it's asked for again */
        WritePrivateProfileStringW(L"clan", g_game->key, g_gamedir, g_settings);
        WritePrivateProfileStringW(L"clan", g_game->exe_key, g_exe[0] ? g_exe : NULL, g_settings);
    }
    WritePrivateProfileStringW(L"clan", L"lastgame", g_game == &GAMES[1] ? L"1" : L"0", g_settings);
    WritePrivateProfileStringW(L"clan", g_game->asi_key, g_asi ? L"1" : L"0", g_settings);
    WritePrivateProfileStringW(L"clan", L"skiplauncher", g_direct ? L"1" : L"0", g_settings);
    WritePrivateProfileStringW(L"clan", L"checknew", g_checknew ? L"1" : L"0", g_settings);
}

/* Is this one of the files the game normally comes with? */
static int usual_exe(const wchar_t *name)
{
    return _wcsicmp(name, g_game->pick_exe) == 0 || _wcsicmp(name, g_game->need_exe) == 0 ||
           _wcsicmp(name, g_game->launch[0]) == 0 || (g_game->launch[1] && _wcsicmp(name, g_game->launch[1]) == 0);
}

/* Use the game file the player picked: a usual one means that folder, any other is started as is. */
static int use_game_file(HWND owner, const wchar_t *file)
{
    wchar_t dir[MAX_PATH], need[MAX_PATH], msg[MAX_PATH + 160], *name;
    wcscpy_s(dir, MAX_PATH, file);
    name = wcsrchr(dir, L'\\');
    if (!name)
        return 0;
    *name++ = 0;
    if (usual_exe(name)) {
        join(need, dir, g_game->need_exe);
        if (!file_exists(need)) {
            swprintf(msg, MAX_PATH + 160, L"%s isn't in that folder, so %s doesn't look installed there.\n\n%s",
                     g_game->need_exe, g_game->name, dir);
            box(owner, msg, MB_ICONWARNING);
            return 0;
        }
        g_exe[0] = 0;
    } else {
        wcscpy_s(g_exe, MAX_PATH, name);
    }
    wcscpy_s(g_gamedir, MAX_PATH, dir);
    g_notice[0] = 0;
    return 1;
}

static int pick_gamedir(HWND owner)
{
    wchar_t file[MAX_PATH], filter[128], title[128];
    OPENFILENAMEW of = {0};
    size_t n;
    wcscpy_s(file, MAX_PATH, g_exe[0] ? g_exe : g_game->pick_exe);
    /* filter is "label\0pattern\0\0" */
    n = swprintf(filter, 128, L"%s or a custom game file (*.exe)", g_game->pick_exe) + 1;
    n += swprintf(filter + n, 128 - n, L"*.exe") + 1;
    filter[n] = 0;
    swprintf(title, 128, L"Find %s, or your custom %s file", g_game->pick_exe, g_game->name);
    of.lpstrInitialDir = g_gamedir[0] ? g_gamedir : NULL;
    of.lStructSize = sizeof(of);
    of.hwndOwner = owner;
    of.lpstrFilter = filter;
    of.lpstrFile = file;
    of.nMaxFile = MAX_PATH;
    of.lpstrTitle = title;
    of.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
    if (!GetOpenFileNameW(&of))
        return 0;
    return use_game_file(owner, file);
}

/* ---------- the DLL ---------- */
static int file_contains(const wchar_t *path, const char *what, DWORD m)
{
    HANDLE f = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    DWORD size, got;
    char *buf;
    int found = 0;
    if (f == INVALID_HANDLE_VALUE)
        return 0;
    size = GetFileSize(f, NULL);
    if (size > 0 && size < 64 * 1024 * 1024 && (buf = (char *)HeapAlloc(GetProcessHeap(), 0, size))) {
        if (ReadFile(f, buf, size, &got, NULL)) {
            DWORD i;
            for (i = 0; i + m <= got && !found; i++)
                found = buf[i] == what[0] && memcmp(buf + i, what, m) == 0;
        }
        HeapFree(GetProcessHeap(), 0, buf);
    }
    CloseHandle(f);
    return found;
}

static int is_our_dll(const wchar_t *path)
{
    return file_contains(path, MARKER, sizeof(MARKER) - 1);
}

/* ASI loaders name themselves, or the files they look for, in plain or wide text. */
static int is_asi_loader(const wchar_t *path)
{
    return file_contains(path, "ASI Loader", 10) || file_contains(path, "*.asi", 5) ||
           file_contains(path, (const char *)L"ASI Loader", 20) || file_contains(path, (const char *)L"*.asi", 10);
}

/* 1 = installed, 0 = failed (message already shown) */
static int install_dll(HWND owner)
{
    wchar_t path[MAX_PATH], msg[300];
    HRSRC r = FindResourceW(NULL, MAKEINTRESOURCEW(IDR_DLL), (LPCWSTR)RT_RCDATA);
    HGLOBAL g = r ? LoadResource(NULL, r) : NULL;
    DWORD size = r ? SizeofResource(NULL, r) : 0, wrote;
    HANDLE f;
    join(path, g_gamedir, L"dinput8.dll");
    if (file_exists(path) && !is_our_dll(path)) {
        wchar_t dir[MAX_PATH];
        if (!g_asi && !is_asi_loader(path)) {
            box(owner,
                L"Your game folder already has a dinput8.dll from another mod, so tLTHUGPro Connect can't put its "
                L"own there. It won't touch or replace that file.\n\n"
                L"If that mod is an ASI loader, start tLTHUGPro Connect again, hold Shift while clicking the game, and "
                L"tick \"Check this box if you use a custom dinput8.dll (must load .asi files)\". Otherwise, move that dinput8.dll somewhere else while you play here.",
                MB_ICONWARNING);
            return 0;
        }
        join(dir, g_gamedir, ASI_DIR);
        CreateDirectoryW(dir, NULL);
        join(path, g_gamedir, ASI_NAME);
        if (file_exists(path) && !is_our_dll(path)) /* can't happen unless someone names a file like ours */
            return 0;
    }
    if (!g || !size) {
        box(owner, L"This copy of tLTHUGPro Connect is damaged. Get a fresh copy.", MB_ICONERROR);
        return 0;
    }
    f = CreateFileW(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (f == INVALID_HANDLE_VALUE || !WriteFile(f, LockResource(g), size, &wrote, NULL) || wrote != size) {
        if (f != INVALID_HANDLE_VALUE)
            CloseHandle(f);
        swprintf(msg, 300, L"Couldn't write to the game folder. Is %s already running?", g_game->name);
        box(owner, msg, MB_ICONERROR);
        return 0;
    }
    CloseHandle(f);
    return 1;
}

static int remove_file(const wchar_t *path)
{
    int i;
    if (!file_exists(path) || !is_our_dll(path))
        return 1;
    for (i = 0; i < 20; i++) {
        if (DeleteFileW(path))
            return 1;
        Sleep(500);
    }
    return 0;
}

/* Removes our redirect from the folder, in either form (dinput8.dll or the .asi plugin). */
static int remove_dll(const wchar_t *gamedir)
{
    wchar_t path[MAX_PATH];
    int ok;
    if (!gamedir[0])
        return 1;
    join(path, gamedir, L"dinput8.dll");
    ok = remove_file(path);
    join(path, gamedir, ASI_NAME);
    if (file_exists(path)) {
        ok &= remove_file(path);
        join(path, gamedir, ASI_DIR);
        RemoveDirectoryW(path); /* only if now empty */
    }
    return ok;
}

/* ---------- processes ---------- */
/* Is one of the chosen game's programs from its folder running? With a custom game file any program
   from that folder counts: it may be a launcher for a file with yet another name. */
static int game_running(void)
{
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    PROCESSENTRY32W pe = {sizeof(pe)};
    size_t dl = wcslen(g_gamedir);
    int found = 0, i;
    if (snap == INVALID_HANDLE_VALUE || !dl)
        return 0;
    if (Process32FirstW(snap, &pe)) {
        do {
            for (i = 0; i < (g_exe[0] ? 1 : 3) && g_game->procs[i]; i++) {
                if (g_exe[0] ? pe.th32ProcessID != GetCurrentProcessId()
                             : _wcsicmp(pe.szExeFile, g_game->procs[i]) == 0) {
                    HANDLE p = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pe.th32ProcessID);
                    wchar_t img[MAX_PATH];
                    DWORD n = MAX_PATH;
                    if (p) {
                        if (QueryFullProcessImageNameW(p, 0, img, &n) && _wcsnicmp(img, g_gamedir, dl) == 0 &&
                            img[dl] == L'\\')
                            found = 1;
                        CloseHandle(p);
                    }
                }
            }
        } while (!found && Process32NextW(snap, &pe));
    }
    CloseHandle(snap);
    return found;
}

static int launch(HWND owner)
{
    wchar_t exe[MAX_PATH], cmd[MAX_PATH + 2], msg[200];
    STARTUPINFOW si = {sizeof(si)};
    PROCESS_INFORMATION pi;
    join(exe, g_gamedir, g_game->launch[0]);
    if (g_game->launch[1] && (g_direct || !file_exists(exe)))
        join(exe, g_gamedir, g_game->launch[1]);
    if (g_exe[0])
        join(exe, g_gamedir, g_exe);
    swprintf(cmd, MAX_PATH + 2, L"\"%s\"", exe);
    SetEnvironmentVariableW(L"THUGPRO_CLAN_SERVER", g_server);
    if (!CreateProcessW(exe, cmd, NULL, NULL, FALSE, 0, NULL, g_gamedir, &si, &pi)) {
        swprintf(msg, 200, L"Couldn't start %s.", g_game->name);
        box(owner, msg, MB_ICONERROR);
        return 0;
    }
    CloseHandle(pi.hThread);
    g_launcher = pi.hProcess;
    return 1;
}

/* ---------- game choice ---------- */
static int shift_down(void)
{
    return (GetAsyncKeyState(VK_SHIFT) & 0x8000) != 0;
}

static INT_PTR CALLBACK choose_proc(HWND dlg, UINT msg, WPARAM wp, LPARAM lp)
{
    INT_PTR brush = dark_colours(msg, wp);
    if (brush)
        return brush;
    switch (msg) {
    case WM_INITDIALOG:
        dress(dlg);
        SetFocus(GetDlgItem(dlg, lp == 1 ? IDC_RETHAWED : IDC_THUGPRO));
        SendMessageW(dlg, DM_SETDEFID, lp == 1 ? IDC_RETHAWED : IDC_THUGPRO, 0);
        g_window = dlg;
        show_new_version(dlg, 1);
        return FALSE; /* focus set above */
    case WM_NEWVERSION:
        show_new_version(dlg, 1);
        return TRUE;
    case WM_DESTROY:
        g_window = NULL;
        return FALSE;
    case WM_COMMAND:
        switch (LOWORD(wp)) {
        case IDC_NEWVERSION:
            open_release_page(dlg);
            return TRUE;
        case IDC_THUGPRO:
            g_change |= shift_down();
            EndDialog(dlg, 0);
            return TRUE;
        case IDC_RETHAWED:
            g_change |= shift_down();
            EndDialog(dlg, 1);
            return TRUE;
        case IDCANCEL:
            EndDialog(dlg, -1);
            return TRUE;
        }
    }
    return FALSE;
}

/* ---------- window shown while playing ---------- */
#define TIMER_ID 1

static int still_playing(void)
{
    /* A launcher may hand over to the game and exit, so check both. */
    return (g_launcher && WaitForSingleObject(g_launcher, 0) == WAIT_TIMEOUT) || game_running();
}

static void finish(HWND dlg)
{
    wchar_t s[300];
    int ok;
    KillTimer(dlg, TIMER_ID);
    ok = remove_dll(g_gamedir);
    g_cleaned = ok;
    if (ok)
        swprintf(s, 300, L"%s has closed and everything is cleaned up.\n\nYou can close this window.", g_game->name);
    else
        swprintf(s, 300,
                 L"%s has closed, but the redirect file couldn't be removed. It does nothing on its own and "
                 L"will be cleaned up next time.\n\nYou can close this window.",
                 g_game->name);
    SetDlgItemTextW(dlg, IDC_RUNSTATUS, s);
}

static INT_PTR CALLBACK run_proc(HWND dlg, UINT msg, WPARAM wp, LPARAM lp)
{
    wchar_t s[500];
    INT_PTR brush = dark_colours(msg, wp);
    (void)lp;
    if (brush)
        return brush;
    switch (msg) {
    case WM_INITDIALOG:
        dress(dlg);
        swprintf(s, 500,
                 L"Connected to %s.\n\n%s%s is running. Keep this window open while you play; "
                 L"it cleans up after the game closes.",
                 g_server, g_game->tip, g_game->name);
        SetDlgItemTextW(dlg, IDC_RUNSTATUS, s);
        SetTimer(dlg, TIMER_ID, 2000, NULL);
        g_window = dlg;
        show_new_version(dlg, 0);
        return TRUE;
    case WM_NEWVERSION:
        show_new_version(dlg, 0);
        return TRUE;
    case WM_DESTROY:
        g_window = NULL;
        return FALSE;
    case WM_TIMER:
        if (!still_playing())
            finish(dlg);
        return TRUE;
    case WM_COMMAND:
        if (LOWORD(wp) == IDC_NEWVERSION)
            open_release_page(dlg);
        if (LOWORD(wp) == IDCANCEL || LOWORD(wp) == IDOK) {
            if (!g_cleaned && still_playing()) {
                swprintf(s, 500,
                         L"%s is still open, so the redirect file won't be deleted from your game "
                         L"folder. It does nothing on its own, and " APPNAME L" removes it next time.\n\n"
                         L"Close anyway?",
                         g_game->name);
                if (box(dlg, s, MB_YESNO | MB_ICONWARNING) != IDYES)
                    return TRUE;
            }
            if (!g_cleaned && !still_playing())
                finish(dlg);
            EndDialog(dlg, IDOK);
        }
        return TRUE;
    }
    return FALSE;
}

/* ---------- settings dialog ---------- */
static void show_status(HWND dlg)
{
    wchar_t s[2 * MAX_PATH + 400];
    if (g_exe[0])
        swprintf(s, 2 * MAX_PATH + 400, L"%s%s, custom file: %s\\%s", g_notice, g_game->name, g_gamedir, g_exe);
    else if (g_gamedir[0])
        swprintf(s, 2 * MAX_PATH + 400, L"%s%s folder: %s", g_notice, g_game->name, g_gamedir);
    else
        swprintf(s, 2 * MAX_PATH + 400, L"%s%s folder: not found. Click \"Game file...\" and pick %s.", g_notice,
                 g_game->name, g_game->pick_exe);
    SetDlgItemTextW(dlg, IDC_STATUS, s);
}

static void read_boxes(HWND dlg)
{
    g_asi = IsDlgButtonChecked(dlg, IDC_ASI) == BST_CHECKED;
    g_direct = IsDlgButtonChecked(dlg, IDC_DIRECT) == BST_CHECKED;
    g_checknew = IsDlgButtonChecked(dlg, IDC_CHECKNEW) == BST_CHECKED;
}

static INT_PTR CALLBACK dlg_proc(HWND dlg, UINT msg, WPARAM wp, LPARAM lp)
{
    INT_PTR brush = dark_colours(msg, wp);
    (void)lp;
    if (brush)
        return brush;
    switch (msg) {
    case WM_INITDIALOG:
        dress(dlg);
        SetDlgItemTextW(dlg, IDC_SERVER, _wcsicmp(g_server, DEFAULT_SERVER) == 0 ? L"" : g_server);
        SendDlgItemMessageW(dlg, IDC_SERVER, EM_LIMITTEXT, 253, 0);
        CheckDlgButton(dlg, IDC_ASI, g_asi ? BST_CHECKED : BST_UNCHECKED);
        CheckDlgButton(dlg, IDC_DIRECT, g_direct ? BST_CHECKED : BST_UNCHECKED);
        CheckDlgButton(dlg, IDC_CHECKNEW, g_checknew ? BST_CHECKED : BST_UNCHECKED);
        ShowWindow(GetDlgItem(dlg, IDC_DIRECT), g_game->launch[1] ? SW_SHOW : SW_HIDE); /* reTHAWed has no launcher */
        show_status(dlg);
        return TRUE;
    case WM_COMMAND:
        switch (LOWORD(wp)) {
        case IDC_FOLDER:
            if (pick_gamedir(dlg))
                show_status(dlg);
            return TRUE;
        case IDC_REMOVE:
            if (box(dlg,
                            L"Remove tLTHUGPro Connect's files from this PC?\n\n"
                            L"This deletes the redirect DLL from your game folders (if one was left behind) and "
                            L"tLTHUGPro Connect's saved settings and log. You can then delete this program itself.", MB_YESNO | MB_ICONQUESTION) == IDYES) {
                int ok = 1, i;
                const GAME *keep = g_game;
                wchar_t keepdir[MAX_PATH], keepexe[MAX_PATH];
                wcscpy_s(keepdir, MAX_PATH, g_gamedir);
                wcscpy_s(keepexe, MAX_PATH, g_exe);
                for (i = 0; i < 2; i++) { /* every game this PC has used */
                    g_game = &GAMES[i];
                    load_gamedir();
                    ok &= remove_dll(g_gamedir);
                }
                g_game = keep;
                wcscpy_s(g_gamedir, MAX_PATH, keepdir);
                wcscpy_s(g_exe, MAX_PATH, keepexe);
                remove_logs();
                DeleteFileW(g_settings);
                RemoveDirectoryW(g_settings_dir);
                box(dlg, ok ? L"Done. Nothing of tLTHUGPro Connect is left on this PC except this program file."
                                    : L"Couldn't delete the DLL. Close the game and try again.", ok ? MB_ICONINFORMATION : MB_ICONWARNING);
                if (ok)
                    EndDialog(dlg, IDCANCEL);
            }
            return TRUE;
        case IDOK:
            GetDlgItemTextW(dlg, IDC_SERVER, g_server, 256);
            trim(g_server);
            if (!g_server[0]) /* left blank: use the built-in server */
                wcscpy_s(g_server, 256, DEFAULT_SERVER);
            if (!server_ok(g_server)) {
                box(dlg, L"Enter the server's IP address (like 203.0.113.7) or name.", MB_ICONWARNING);
                return TRUE;
            }
            if (!valid_gamedir(g_gamedir) && !pick_gamedir(dlg))
                return TRUE;
            SetCursor(LoadCursorW(NULL, IDC_WAIT));
            if (!server_alive(g_server)) {
                swprintf(g_notice, MAX_PATH + 100, L"Can't reach %s. Check the address, or the server may be down.\n",
                         g_server);
                show_status(dlg);
                if (box(dlg, L"The server isn't answering. Start the game anyway?", MB_YESNO | MB_ICONWARNING) != IDYES)
                    return TRUE;
            }
            read_boxes(dlg);
            EndDialog(dlg, IDOK);
            return TRUE;
        case IDCANCEL: { /* leaving without playing keeps the changes too, except an address that can't be one */
            wchar_t server[256];
            GetDlgItemTextW(dlg, IDC_SERVER, server, 256);
            trim(server);
            if (!server[0])
                wcscpy_s(g_server, 256, DEFAULT_SERVER);
            else if (server_ok(server))
                wcscpy_s(g_server, 256, server);
            read_boxes(dlg);
            save_settings();
        }
            EndDialog(dlg, IDCANCEL);
            return TRUE;
        }
    }
    return FALSE;
}

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE prev, LPWSTR cmdline, int show)
{
    HANDLE once;
    INT_PTR choice;
    wchar_t msg[200];
    (void)prev;
    (void)cmdline;
    (void)show;
    {
        int argc = 0;
        LPWSTR *argv = CommandLineToArgvW(GetCommandLineW(), &argc);
        if (argv && argc >= 2 && wcscmp(argv[1], L"--check") == 0) { /* for testing: exit 0 = server answers */
            WSADATA wsa;
            WSAStartup(MAKEWORD(2, 2), &wsa);
            return argc >= 3 && server_alive(argv[2]) ? 0 : 1;
        }
        if (argv && argc >= 2) /* any other arguments: refuse rather than launch the game */
            return 2;
    }
    /* Our own identity on the taskbar: it then shows the window's icon. Otherwise Windows goes by the
       program's path and can keep showing the icon an older version had there. */
    SetCurrentProcessExplicitAppUserModelID(L"tLT.THUGProConnect");
    g_change = shift_down();
    allow_dark_controls();
    once = CreateMutexW(NULL, TRUE, L"Local\\tLTHUGProConnect");
    if (GetLastError() == ERROR_ALREADY_EXISTS) {
        box(NULL, L"tLTHUGPro Connect is already running.", MB_ICONINFORMATION);
        return 0;
    }
    {
        WSADATA wsa;
        WSAStartup(MAKEWORD(2, 2), &wsa);
    }
    load_settings();
    if (!g_server[0])
        wcscpy_s(g_server, 256, DEFAULT_SERVER);
    g_direct = GetPrivateProfileIntW(L"clan", L"skiplauncher", 0, g_settings) == 1;
    g_checknew = GetPrivateProfileIntW(L"clan", L"checknew", 1, g_settings) != 0;
    if (g_checknew) {
        HANDLE t = CreateThread(NULL, 0, look_for_new_version, NULL, 0, NULL);
        if (t)
            CloseHandle(t);
    }

    choice = DialogBoxParamW(inst, MAKEINTRESOURCEW(IDD_CHOOSE), NULL, choose_proc, last_game());
    if (choice != 0 && choice != 1)
        return 0;
    g_game = &GAMES[choice];
    load_gamedir();

    /* Straight to the game when the server answers and the game is found.
       Hold Shift while starting, or while clicking the game, to change the server or folder instead. */
    if (!(!g_change && valid_gamedir(g_gamedir) && server_alive(g_server))) {
        if (!g_change && valid_gamedir(g_gamedir))
            swprintf(g_notice, MAX_PATH + 100, L"Can't reach %s. Check your internet, or enter another server.\n", g_server);
        if (DialogBoxParamW(inst, MAKEINTRESOURCEW(IDD_MAIN), NULL, dlg_proc, 0) != IDOK)
            return 0;
    }
    save_settings();
    if (game_running()) {
        swprintf(msg, 200, L"%s is already running. Close it, then use tLTHUGPro Connect to start it.", g_game->name);
        box(NULL, msg, MB_ICONWARNING);
        return 0;
    }
    if (!install_dll(NULL))
        return 1;
    if (!launch(NULL)) {
        remove_dll(g_gamedir);
        return 1;
    }
    DialogBoxParamW(inst, MAKEINTRESOURCEW(IDD_RUNNING), NULL, run_proc, 0);
    CloseHandle(once);
    return 0;
}
