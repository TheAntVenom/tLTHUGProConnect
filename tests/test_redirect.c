/* Loads build\dinput8.dll the way the game would and checks name lookups.
   Usage: test_redirect.exe <path to dinput8.dll>   (THUGPRO_CLAN_SERVER set or not) */
#define WIN32_LEAN_AND_MEAN
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <stdio.h>

static void show(const char *name)
{
    struct hostent *h = gethostbyname(name);
    struct addrinfo hints = {0}, *res = NULL;
    char a[64] = "-";
    printf("gethostbyname %-32s -> %s\n", name,
           h ? inet_ntoa(*(struct in_addr *)h->h_addr_list[0]) : "(fail)");
    hints.ai_family = AF_INET;
    if (getaddrinfo(name, "6667", &hints, &res) == 0) {
        inet_ntop(AF_INET, &((struct sockaddr_in *)res->ai_addr)->sin_addr, a, sizeof(a));
        freeaddrinfo(res);
    }
    printf("getaddrinfo   %-32s -> %s\n", name, a);
}

int main(int argc, char **argv)
{
    WSADATA w;
    HMODULE m;
    FARPROC di;
    WSAStartup(MAKEWORD(2, 2), &w);
    m = LoadLibraryA(argc > 1 ? argv[1] : "dinput8.dll");
    if (!m) {
        printf("load failed: %lu\n", GetLastError());
        return 1;
    }
    di = GetProcAddress(m, "DirectInput8Create");
    printf("loaded; DirectInput8Create export %s\n", di ? "present" : "MISSING");
    Sleep(1500);
    show("peerchat.openspy.net");
    show("thugpro.ms9.openspy.net");
    show("openspy.net");
    show("notopenspy.net");
    show("localhost");
    return 0;
}
