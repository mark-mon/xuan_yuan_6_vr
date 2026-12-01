// Hang watchdog: threads that should make steady progress (game main thread, Unity render thread, our XR thread)
// call Beat(slot). A watcher thread checks once per 500 ms; when a slot has not beaten for hangMs while it was
// active, it suspends that thread, walks its stack (x64 unwind data; JIT frames without unwind data end the walk) and
// logs module+offset for each frame, once per hang. Also logs the other watched threads at that moment.
#include "watchdog.h"
#include "log.h"
#include <windows.h>
#include <psapi.h>
#include <atomic>
#include <intrin.h>
#include <string>

namespace uxr::watchdog {

namespace {
struct Slot {
    const char* name = nullptr;
    std::atomic<DWORD> tid{0};
    std::atomic<DWORD> last{0};
    bool reported = false;
};
Slot g_slots[kMaxSlots];
DWORD g_hangMs = 3000;
bool g_started = false;

std::string Where(DWORD64 pc) {
    HMODULE m = nullptr;
    char name[MAX_PATH] = "?";
    if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                           (LPCSTR)pc, &m) && m) {
        GetModuleFileNameA(m, name, MAX_PATH);
        const char* b = strrchr(name, '\\');
        char buf[MAX_PATH + 40];
        snprintf(buf, sizeof(buf), "%s+0x%llx", b ? b + 1 : name, (unsigned long long)(pc - (DWORD64)m));
        return buf;
    }
    char buf[40];
    snprintf(buf, sizeof(buf), "0x%llx (JIT/unknown)", (unsigned long long)pc);
    return buf;
}

void DumpThread(const char* name, DWORD tid) {
    if (!tid || tid == GetCurrentThreadId()) return;
    HANDLE t = OpenThread(THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT | THREAD_QUERY_INFORMATION, FALSE, tid);
    if (!t) { LOGW("watchdog: cannot open thread %lu (%s)", tid, name); return; }
    if (SuspendThread(t) == (DWORD)-1) { CloseHandle(t); return; }
    CONTEXT c{};
    c.ContextFlags = CONTEXT_FULL;
    std::string s;
    if (GetThreadContext(t, &c)) {
#ifdef _WIN64
        for (int i = 0; i < 24 && c.Rip; i++) {
            s += "\n    #" + std::to_string(i) + " " + Where(c.Rip);
            // Only unwind inside loaded images. For JIT code RtlLookupFunctionEntry calls the runtime's registered
            // function-table callback (Mono: mono_jit_info_table_find), which crashes while that thread is suspended.
            HMODULE owner = nullptr;
            if (!GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                                    (LPCSTR)c.Rip, &owner) || !owner) {
                s += "  (JIT frame: walk stops here)";
                break;
            }
            DWORD64 base = 0;
            PRUNTIME_FUNCTION f = RtlLookupFunctionEntry(c.Rip, &base, nullptr);
            if (!f) {   // leaf function: return address is at [rsp]
                if (i == 0) { c.Rip = *(DWORD64*)c.Rsp; c.Rsp += 8; continue; }
                break;
            }
            void* handlerData = nullptr;
            DWORD64 establisher = 0;
            RtlVirtualUnwind(UNW_FLAG_NHANDLER, base, c.Rip, f, &c, &handlerData, &establisher, nullptr);
        }
#else
        s += "\n    #0 " + Where(c.Eip);
        DWORD* bp = (DWORD*)c.Ebp;   // frame-pointer walk (best effort)
        for (int i = 1; i < 24 && bp && !IsBadReadPtr(bp, 8); i++) { s += "\n    #" + std::to_string(i) + " " + Where(bp[1]); bp = (DWORD*)bp[0]; }
#endif
    }
    ResumeThread(t);
    CloseHandle(t);
    LOGE("watchdog: thread %s (%lu) stack:%s", name, tid, s.c_str());
}

DWORD WINAPI Watcher(void*) {
    for (;;) {
        Sleep(500);
        DWORD now = GetTickCount();
        for (auto& sl : g_slots) {
            DWORD tid = sl.tid.load(), last = sl.last.load();
            if (!tid || !last) continue;
            DWORD age = now - last;
            if (age < g_hangMs) { if (sl.reported) { sl.reported = false; LOGW("watchdog: %s running again", sl.name); } continue; }
            if (sl.reported) continue;
            sl.reported = true;
            LOGE("watchdog: %s thread %lu made no progress for %lu ms", sl.name, tid, age);
            for (auto& o : g_slots) if (o.tid.load()) DumpThread(o.name, o.tid.load());
            LogFlush();
        }
    }
}
} // namespace

// Crash logging: first-chance exceptions are normal in managed runtimes (Mono / IL2CPP turn access violations into
// NullReferenceExceptions), so only these are logged: any fault inside our own DLL, and a capped number of faults in
// other loaded images (JIT code is skipped). Log is flushed immediately - the process may be gone a moment later.
static HMODULE g_self = nullptr;
static volatile LONG g_crashLogs = 0;
static LONG WINAPI CrashLogger(EXCEPTION_POINTERS* ep) {
    DWORD code = ep->ExceptionRecord->ExceptionCode;
    if (code != EXCEPTION_ACCESS_VIOLATION && code != EXCEPTION_ILLEGAL_INSTRUCTION && code != EXCEPTION_STACK_OVERFLOW &&
        code != EXCEPTION_PRIV_INSTRUCTION && code != 0xC0000409 /*fast fail*/ && code != EXCEPTION_INT_DIVIDE_BY_ZERO)
        return EXCEPTION_CONTINUE_SEARCH;
    DWORD64 pc = (DWORD64)ep->ExceptionRecord->ExceptionAddress;
    HMODULE m = nullptr;
    GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCSTR)pc, &m);
    bool ours = m && m == g_self;
    if (!m) return EXCEPTION_CONTINUE_SEARCH;                      // JIT code: managed null checks
    if (!ours && InterlockedIncrement(&g_crashLogs) > 12) return EXCEPTION_CONTINUE_SEARCH;
    ULONG_PTR a0 = ep->ExceptionRecord->NumberParameters > 1 ? ep->ExceptionRecord->ExceptionInformation[0] : 0;
    ULONG_PTR a1 = ep->ExceptionRecord->NumberParameters > 1 ? ep->ExceptionRecord->ExceptionInformation[1] : 0;
    std::string st;
#ifdef _WIN64
    CONTEXT c = *ep->ContextRecord;
    for (int i = 0; i < 16 && c.Rip; i++) {
        HMODULE o = nullptr;
        if (!GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCSTR)c.Rip, &o) || !o) {
            st += "\n    #" + std::to_string(i) + " " + Where(c.Rip) + "  (JIT: stop)";
            break;
        }
        st += "\n    #" + std::to_string(i) + " " + Where(c.Rip);
        DWORD64 base = 0;
        PRUNTIME_FUNCTION f = RtlLookupFunctionEntry(c.Rip, &base, nullptr);
        if (!f) { if (i == 0) { c.Rip = *(DWORD64*)c.Rsp; c.Rsp += 8; continue; } break; }
        void* hd = nullptr; DWORD64 est = 0;
        RtlVirtualUnwind(UNW_FLAG_NHANDLER, base, c.Rip, f, &c, &hd, &est, nullptr);
    }
#endif
    LOGE("exception 0x%08lx at %s (%s %p) thread %lu%s%s", code, Where(pc).c_str(), a0 == 1 ? "write" : a0 == 8 ? "exec" : "read",
         (void*)a1, GetCurrentThreadId(), ours ? "  ** IN THE MOD **" : "  (first chance; may be handled by the game)", st.c_str());
    LogFlush();
    return EXCEPTION_CONTINUE_SEARCH;
}

// Deliberate exits: log who calls ExitProcess / TerminateProcess(self) (module+offset of the caller) - tells a game's
// own quit (integrity check, failed online login, ...) apart from a crash.
typedef VOID(WINAPI* ExitProcess_t)(UINT);
typedef BOOL(WINAPI* TerminateProcess_t)(HANDLE, UINT);
static ExitProcess_t o_ExitProcess = nullptr;
static TerminateProcess_t o_TerminateProcess = nullptr;
static VOID WINAPI h_ExitProcess(UINT code) {
    LOGW("process exit: ExitProcess(%u) called from %s", code, Where((DWORD64)_ReturnAddress()).c_str());
    LogFlush();
    o_ExitProcess(code);
}
static BOOL WINAPI h_TerminateProcess(HANDLE p, UINT code) {
    if (p == GetCurrentProcess() || GetProcessId(p) == GetCurrentProcessId()) {
        LOGW("process exit: TerminateProcess(self, %u) called from %s", code, Where((DWORD64)_ReturnAddress()).c_str());
        LogFlush();
    }
    return o_TerminateProcess(p, code);
}
bool HookExits(bool (*hook)(void* target, void* detour, void** orig)) {
    HMODULE k = GetModuleHandleW(L"kernel32.dll");
    bool a = hook((void*)GetProcAddress(k, "ExitProcess"), (void*)h_ExitProcess, (void**)&o_ExitProcess);
    bool b = hook((void*)GetProcAddress(k, "TerminateProcess"), (void*)h_TerminateProcess, (void**)&o_TerminateProcess);
    return a && b;
}

void InstallCrashLogger() {
    GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                       (LPCSTR)&InstallCrashLogger, &g_self);
    AddVectoredExceptionHandler(1, CrashLogger);
}

void Start(DWORD hangMs) {
    if (g_started) return;
    g_started = true;
    g_hangMs = hangMs;
    CloseHandle(CreateThread(nullptr, 0, Watcher, nullptr, 0, nullptr));
}

void Beat(int slot, const char* name) {
    if (slot < 0 || slot >= kMaxSlots) return;
    Slot& s = g_slots[slot];
    if (!s.tid.load()) { s.name = name; s.tid = GetCurrentThreadId(); }
    s.last = GetTickCount();
}

void Pause(int slot) { if (slot >= 0 && slot < kMaxSlots) g_slots[slot].last = 0; }   // e.g. during a known long wait

} // namespace uxr::watchdog
