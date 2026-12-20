/*
 * THUG Pro clan-server redirect.
 *
 * Dropped into the game folder as dinput8.dll. THUGPro.exe loads it at start
 * (it imports DirectInput8Create); every DirectInput call is passed straight
 * through to the real Windows dinput8.dll.
 *
 * If the environment variable THUGPRO_CLAN_SERVER is set (the tLTHUGPro Connect app
 * sets it only for the game it launches), name lookups for *.openspy.net made
 * by this process are answered with that server instead. Nothing outside the
 * game process is touched. Without the variable the DLL does nothing.
 */
#define WIN32_LEAN_AND_MEAN
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <tlhelp32.h>
#include <psapi.h>
#include <stdio.h>
#include <stdarg.h>
#include <string.h>

/* Lets the Connect app recognise this file as its own. */
__declspec(dllexport) const char THUGPRO_CLAN_MARKER[] = "THUGPRO-CLAN-REDIRECT v1";

typedef struct hostent *(WSAAPI *gethostbyname_t)(const char *);
typedef INT (WSAAPI *getaddrinfo_t)(PCSTR, PCSTR, const ADDRINFOA *, PADDRINFOA *);

static HMODULE g_self;
static char g_server[256];
static gethostbyname_t g_ghbn_entry, real_ghbn;
static getaddrinfo_t g_gai_entry, real_gai;

static void logmsg(const char *fmt, ...)
{
    char path[MAX_PATH], line[512];
    DWORD n = GetTempPathA(MAX_PATH - 32, path);
    SYSTEMTIME t;
    va_list ap;
    FILE *f;
    if (!n)
        return;
    strcat_s(path, sizeof(path), "tLTHUGProConnect.log");
    GetLocalTime(&t);
    va_start(ap, fmt);
    vsnprintf(line, sizeof(line), fmt, ap);
    va_end(ap);
    if (fopen_s(&f, path, "a") == 0) {
        fprintf(f, "%04d-%02d-%02d %02d:%02d:%02d [%lu] %s\n", t.wYear, t.wMonth, t.wDay,
                t.wHour, t.wMinute, t.wSecond, GetCurrentProcessId(), line);
        fclose(f);
    }
}

/* openspy.net itself, or anything ending in .openspy.net */
static int redirected(const char *name)
{
    static const char suffix[] = "openspy.net";
    size_t n, s = sizeof(suffix) - 1;
    if (!name || !g_server[0])
        return 0;
    n = strlen(name);
    if (n < s || _stricmp(name + n - s, suffix) != 0)
        return 0;
    return n == s || name[n - s - 1] == '.';
}

static struct hostent *WSAAPI hook_gethostbyname(const char *name)
{
    if (redirected(name)) {
        logmsg("gethostbyname %s -> %s", name, g_server);
        return real_ghbn(g_server);
    }
    return real_ghbn(name);
}

static INT WSAAPI hook_getaddrinfo(PCSTR node, PCSTR service, const ADDRINFOA *hints, PADDRINFOA *res)
{
    if (redirected(node)) {
        logmsg("getaddrinfo %s -> %s", node, g_server);
        return real_gai(g_server, service, hints, res);
    }
    return real_gai(node, service, hints, res);
}

/* Windows' 32-bit system DLLs start functions with "mov edi,edi" and leave five
   spare bytes in front of them so they can be patched in place. Uses that
   space to jump to our hook; returns the address that continues the original. */
static void *hotpatch(void *func, void *hook)
{
    BYTE *f = (BYTE *)func, *pad = f - 5;
    DWORD old;
    int i;
    if (f[0] != 0x8B || f[1] != 0xFF)
        return NULL;
    for (i = 0; i < 5; i++)
        if (pad[i] != 0x90 && pad[i] != 0xCC)
            return NULL;
    if (!VirtualProtect(pad, 7, PAGE_EXECUTE_READWRITE, &old))
        return NULL;
    pad[0] = 0xE9;
    *(DWORD *)(pad + 1) = (DWORD)((BYTE *)hook - (pad + 5));
    *(volatile WORD *)f = 0xF9EB; /* jmp short back to pad */
    VirtualProtect(pad, 7, old, &old);
    FlushInstructionCache(GetCurrentProcess(), pad, 7);
    return f + 2;
}

/* Fallback: rewrite import tables of every loaded module. */
static int patch_imports(HMODULE mod)
{
    BYTE *base = (BYTE *)mod;
    IMAGE_DOS_HEADER *dos = (IMAGE_DOS_HEADER *)base;
    IMAGE_NT_HEADERS *nt;
    IMAGE_DATA_DIRECTORY dir;
    IMAGE_IMPORT_DESCRIPTOR *imp;
    int count = 0;
    if (mod == g_self || dos->e_magic != IMAGE_DOS_SIGNATURE)
        return 0;
    nt = (IMAGE_NT_HEADERS *)(base + dos->e_lfanew);
    dir = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    if (!dir.VirtualAddress)
        return 0;
    for (imp = (IMAGE_IMPORT_DESCRIPTOR *)(base + dir.VirtualAddress); imp->Name; imp++) {
        const char *dll = (const char *)(base + imp->Name);
        IMAGE_THUNK_DATA *t;
        if (_stricmp(dll, "ws2_32.dll") != 0 && _stricmp(dll, "wsock32.dll") != 0)
            continue;
        for (t = (IMAGE_THUNK_DATA *)(base + imp->FirstThunk); t->u1.Function; t++) {
            void **slot = (void **)&t->u1.Function;
            void *repl = NULL;
            DWORD old;
            if (*slot == (void *)g_ghbn_entry)
                repl = (void *)hook_gethostbyname;
            else if (*slot == (void *)g_gai_entry)
                repl = (void *)hook_getaddrinfo;
            if (repl && VirtualProtect(slot, sizeof(void *), PAGE_READWRITE, &old)) {
                *slot = repl;
                VirtualProtect(slot, sizeof(void *), old, &old);
                count++;
            }
        }
    }
    return count;
}

static void patch_all_imports(void)
{
    HMODULE mods[512];
    DWORD need, i;
    if (!K32EnumProcessModules(GetCurrentProcess(), mods, sizeof(mods), &need))
        return;
    for (i = 0; i < need / sizeof(HMODULE) && i < 512; i++) {
        int n = patch_imports(mods[i]);
        if (n) {
            char name[MAX_PATH];
            GetModuleFileNameA(mods[i], name, MAX_PATH);
            logmsg("redirected %d import(s) in %s", n, name);
        }
    }
}

static DWORD WINAPI setup(LPVOID unused)
{
    HMODULE ws = LoadLibraryA("ws2_32.dll");
    void *g, *a;
    (void)unused;
    if (!ws) {
        logmsg("could not load ws2_32.dll; redirect off");
        return 0;
    }
    g_ghbn_entry = (gethostbyname_t)GetProcAddress(ws, "gethostbyname");
    g_gai_entry = (getaddrinfo_t)GetProcAddress(ws, "getaddrinfo");
    real_ghbn = g_ghbn_entry;
    real_gai = g_gai_entry;
    g = hotpatch((void *)g_ghbn_entry, (void *)hook_gethostbyname);
    a = hotpatch((void *)g_gai_entry, (void *)hook_getaddrinfo);
    if (g)
        real_ghbn = (gethostbyname_t)g;
    if (a)
        real_gai = (getaddrinfo_t)a;
    logmsg("redirect on: *.openspy.net -> %s (gethostbyname %s, getaddrinfo %s)", g_server,
           g ? "hooked" : "via imports", a ? "hooked" : "via imports");
    if (g && a)
        return 0;
    /* Modules such as thugpro.dll load later, so keep re-checking. */
    for (;;) {
        patch_all_imports();
        Sleep(500);
    }
}

BOOL WINAPI DllMain(HINSTANCE inst, DWORD reason, LPVOID reserved)
{
    (void)reserved;
    if (reason == DLL_PROCESS_ATTACH) {
        DWORD n;
        g_self = inst;
        DisableThreadLibraryCalls(inst);
        n = GetEnvironmentVariableA("THUGPRO_CLAN_SERVER", g_server, sizeof(g_server));
        if (n == 0 || n >= sizeof(g_server)) {
            g_server[0] = 0;
            return TRUE; /* not launched by tLTHUGPro Connect: do nothing */
        }
        CloseHandle(CreateThread(NULL, 0, setup, NULL, 0, NULL));
    }
    return TRUE;
}

/* ---- pass-through to the real dinput8.dll ---- */
static FARPROC real_dinput(const char *name)
{
    static HMODULE real;
    if (!real) {
        wchar_t path[MAX_PATH];
        UINT n = GetSystemDirectoryW(path, MAX_PATH);
        if (!n || n > MAX_PATH - 16)
            return NULL;
        wcscat_s(path, MAX_PATH, L"\\dinput8.dll");
        real = LoadLibraryW(path);
        if (!real)
            return NULL;
    }
    return GetProcAddress(real, name);
}

HRESULT WINAPI Proxy_DirectInput8Create(HINSTANCE inst, DWORD ver, const IID *riid, LPVOID *out, void *outer)
{
    typedef HRESULT(WINAPI * fn)(HINSTANCE, DWORD, const IID *, LPVOID *, void *);
    fn p = (fn)real_dinput("DirectInput8Create");
    return p ? p(inst, ver, riid, out, outer) : E_FAIL;
}

HRESULT WINAPI Proxy_DllCanUnloadNow(void)
{
    typedef HRESULT(WINAPI * fn)(void);
    fn p = (fn)real_dinput("DllCanUnloadNow");
    return p ? p() : S_FALSE;
}

HRESULT WINAPI Proxy_DllGetClassObject(const CLSID *clsid, const IID *riid, LPVOID *out)
{
    typedef HRESULT(WINAPI * fn)(const CLSID *, const IID *, LPVOID *);
    fn p = (fn)real_dinput("DllGetClassObject");
    return p ? p(clsid, riid, out) : E_FAIL;
}

HRESULT WINAPI Proxy_DllRegisterServer(void)
{
    typedef HRESULT(WINAPI * fn)(void);
    fn p = (fn)real_dinput("DllRegisterServer");
    return p ? p() : E_FAIL;
}

HRESULT WINAPI Proxy_DllUnregisterServer(void)
{
    typedef HRESULT(WINAPI * fn)(void);
    fn p = (fn)real_dinput("DllUnregisterServer");
    return p ? p() : E_FAIL;
}

const void *WINAPI Proxy_GetdfDIJoystick(void)
{
    typedef const void *(WINAPI * fn)(void);
    fn p = (fn)real_dinput("GetdfDIJoystick");
    return p ? p() : NULL;
}
