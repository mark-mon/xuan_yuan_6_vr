// version.dll proxy (x64). UnityPlayer.dll imports version.dll, so placing this DLL next to the game exe loads the
// mod at startup. Every export forwards to the system version.dll. On x64 all of these functions take only
// integer/pointer arguments, so a generic 8-argument forwarder is ABI-correct for each of them.
#include <windows.h>
#include <cstdint>

static HMODULE g_real = nullptr;

static FARPROC Real(const char* name) {
    if (!g_real) {
        wchar_t path[MAX_PATH];
        GetSystemDirectoryW(path, MAX_PATH);
        lstrcatW(path, L"\\version.dll");
        g_real = LoadLibraryW(path);
    }
    return g_real ? GetProcAddress(g_real, name) : nullptr;
}

#ifdef _WIN64
typedef uintptr_t (WINAPI* Fwd8)(uintptr_t, uintptr_t, uintptr_t, uintptr_t, uintptr_t, uintptr_t, uintptr_t, uintptr_t);

#define PROXY(name)                                                                                                 \
    extern "C" uintptr_t WINAPI Proxy_##name(uintptr_t a, uintptr_t b, uintptr_t c, uintptr_t d, uintptr_t e,      \
                                             uintptr_t f, uintptr_t g, uintptr_t h) {                             \
        static Fwd8 p = (Fwd8)Real(#name);                                                                          \
        if (!p) { SetLastError(ERROR_PROC_NOT_FOUND); return 0; }                                                  \
        return p(a, b, c, d, e, f, g, h);                                                                           \
    }

PROXY(GetFileVersionInfoA)
PROXY(GetFileVersionInfoByHandle)
PROXY(GetFileVersionInfoExA)
PROXY(GetFileVersionInfoExW)
PROXY(GetFileVersionInfoSizeA)
PROXY(GetFileVersionInfoSizeExA)
PROXY(GetFileVersionInfoSizeExW)
PROXY(GetFileVersionInfoSizeW)
PROXY(GetFileVersionInfoW)
PROXY(VerFindFileA)
PROXY(VerFindFileW)
PROXY(VerInstallFileA)
PROXY(VerInstallFileW)
PROXY(VerLanguageNameA)
PROXY(VerLanguageNameW)
PROXY(VerQueryValueA)
PROXY(VerQueryValueW)
#else
// x86: stdcall callees pop their own arguments, so a generic forwarder would unbalance the stack. Each export is a naked
// stub that resolves the real function (leaving the caller's arguments untouched) and jumps to it.
static const char* const kNames[] = {"GetFileVersionInfoA", "GetFileVersionInfoByHandle", "GetFileVersionInfoExA", "GetFileVersionInfoExW", "GetFileVersionInfoSizeA", "GetFileVersionInfoSizeExA", "GetFileVersionInfoSizeExW", "GetFileVersionInfoSizeW", "GetFileVersionInfoW", "VerFindFileA", "VerFindFileW", "VerInstallFileA", "VerInstallFileW", "VerLanguageNameA", "VerLanguageNameW", "VerQueryValueA", "VerQueryValueW"};
static FARPROC g_fn[sizeof(kNames) / sizeof(kNames[0])];
extern "C" FARPROC __cdecl ResolveProxy(int i) {
    if (!g_fn[i]) g_fn[i] = Real(kNames[i]);
    return g_fn[i];
}
#define PROXY(name, idx) extern "C" __declspec(naked) void Proxy_##name() { __asm { push idx } __asm { call ResolveProxy } __asm { add esp, 4 } __asm { jmp eax } }
PROXY(GetFileVersionInfoA, 0)
PROXY(GetFileVersionInfoByHandle, 1)
PROXY(GetFileVersionInfoExA, 2)
PROXY(GetFileVersionInfoExW, 3)
PROXY(GetFileVersionInfoSizeA, 4)
PROXY(GetFileVersionInfoSizeExA, 5)
PROXY(GetFileVersionInfoSizeExW, 6)
PROXY(GetFileVersionInfoSizeW, 7)
PROXY(GetFileVersionInfoW, 8)
PROXY(VerFindFileA, 9)
PROXY(VerFindFileW, 10)
PROXY(VerInstallFileA, 11)
PROXY(VerInstallFileW, 12)
PROXY(VerLanguageNameA, 13)
PROXY(VerLanguageNameW, 14)
PROXY(VerQueryValueA, 15)
PROXY(VerQueryValueW, 16)
#endif
