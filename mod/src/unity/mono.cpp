// Mono scripting backend: fills the il2cpp::Api table from the embedded Mono runtime's exports, so unity.* / stereo /
// probe run unchanged on Mono builds. Works with Unity 5.x's legacy mono.dll and the MonoBleedingEdge
// mono-2.0-bdwgc.dll of Unity 2017+ (the embedding API used here is the same in both).
#include "il2cpp.h"
#include "../common/log.h"
#include <vector>

namespace uxr::il2cpp {

namespace {
// Raw mono_* entry points (mono_bool is a 32-bit int; adapters convert).
struct MonoRaw {
    Domain* (*get_root_domain)();
    Domain* (*domain_get)();
    Thread* (*thread_attach)(Domain*);
    void (*assembly_foreach)(void (*func)(void* assembly, void* user), void* user);
    const Image* (*assembly_get_image)(const Assembly*);
    const char* (*image_get_name)(const Image*);
    const Image* (*image_loaded)(const char*);
    Class* (*class_from_name)(const Image*, const char*, const char*);
    const MethodInfo* (*class_get_method_from_name)(Class*, const char*, int);
    Class* (*class_get_parent)(Class*);
    const Type* (*class_get_type)(Class*);
    Object* (*type_get_object)(Domain*, const Type*);
    Object* (*runtime_invoke)(const MethodInfo*, void*, void**, Object**);
    void* (*object_unbox)(Object*);
    Class* (*object_get_class)(Object*);
    const char* (*class_get_name)(Class*);
    const char* (*class_get_namespace)(Class*);
    uint16_t* (*string_chars)(String*);
    int32_t (*string_length)(String*);
    String* (*string_new)(Domain*, const char*);
    uintptr_t (*array_length)(Array*);
    const Image* (*get_corlib)();
    Object* (*object_new)(Domain*, Class*);
    uint32_t (*gchandle_new)(Object*, int32_t pinned);
    Object* (*gchandle_get_target)(uint32_t);
    void (*gchandle_free)(uint32_t);
    void* (*compile_method)(const MethodInfo*);
    void* (*lookup_internal_call)(const MethodInfo*);
    void* (*class_get_field_from_name)(Class*, const char*);
    uint32_t (*field_get_offset)(void*);
    void (*thread_detach)(Thread*);
    void (*domain_foreach)(void (*func)(Domain*, void*), void* user);
    const char* (*domain_get_friendly_name)(Domain*);
} R{};

std::vector<const Assembly*> g_asms;

// Unity runs scripts in a child domain ("Unity Child Domain"), not Mono's root domain: objects, strings, invokes must
// use that one. Main-thread hooks already run in it (mono_domain_get); our own thread attaches to it.
Domain* g_scriptDomain = nullptr;
Domain* ScriptDomain() {
    if (g_scriptDomain) return g_scriptDomain;
    Domain* root = R.get_root_domain();
    Domain* pick = nullptr;
    if (R.domain_foreach) {
        std::vector<Domain*> ds;
        R.domain_foreach([](Domain* d, void* u) { ((std::vector<Domain*>*)u)->push_back(d); }, &ds);
        for (Domain* d : ds)
            if (d != root) pick = d;   // the newest child domain
    }
    return pick ? pick : root;
}
Domain* A_domain_get() {
    Domain* d = R.domain_get ? R.domain_get() : nullptr;
    if (d && d != R.get_root_domain()) return d;
    return ScriptDomain();
}
const Assembly** A_domain_get_assemblies(const Domain*, size_t* n) {
    g_asms.clear();
    R.assembly_foreach([](void* a, void* u) { ((std::vector<const Assembly*>*)u)->push_back((const Assembly*)a); },
                       &g_asms);
    *n = g_asms.size();
    return g_asms.data();
}
// il2cpp_class_get_method_from_name also finds inherited methods; Mono's only looks at the class itself.
const MethodInfo* A_class_get_method_from_name(Class* k, const char* name, int argc) {
    for (Class* c = k; c; c = R.class_get_parent(c))
        if (const MethodInfo* m = R.class_get_method_from_name(c, name, argc)) return m;
    return nullptr;
}
Object* A_type_get_object(const Type* t) { return R.type_get_object(A_domain_get(), t); }
Object* A_runtime_invoke(const MethodInfo* m, void* self, void** args, Exception** ex) {
    return R.runtime_invoke(m, self, args, (Object**)ex);
}
Thread* A_thread_attach(Domain*) { return R.thread_attach(ScriptDomain()); }
// Legacy Unity mono.dll lacks mono_string_chars / _length / mono_array_length: read the object layout instead.
// MonoString: header (vtable, sync) + int32 length + UTF-16 chars. MonoArray: header + bounds + uintptr max_length.
const uint16_t* A_string_chars(String* s) {
    return R.string_chars ? R.string_chars(s) : (const uint16_t*)((char*)s + 2 * sizeof(void*) + 4);
}
int32_t A_string_length(String* s) { return R.string_length ? R.string_length(s) : *(int32_t*)((char*)s + 2 * sizeof(void*)); }
String* A_string_new(const char* s) { return R.string_new(A_domain_get(), s); }
uint32_t A_array_length(Array* a) {
    return (uint32_t)(R.array_length ? R.array_length(a) : *(uintptr_t*)((char*)a + 3 * sizeof(void*)));
}
void* A_resolve_icall(const char*) { return nullptr; } // not available on Mono; unity.cpp uses managed adapters
Object* A_object_new(Class* k) { return R.object_new(A_domain_get(), k); }
uintptr_t A_gchandle_new(Object* o, bool pinned) { return R.gchandle_new(o, pinned ? 1 : 0); }
Object* A_gchandle_get_target(uintptr_t h) { return R.gchandle_get_target((uint32_t)h); }
void A_gchandle_free(uintptr_t h) { R.gchandle_free((uint32_t)h); }

// Exception text: "<Namespace>.<Class>: <Message>" (Mono has no il2cpp_format_exception).
void A_format_exception(const Exception* ex, char* buf, int size) {
    Object* o = (Object*)ex;
    Class* k = R.object_get_class(o);
    std::string msg;
    if (const MethodInfo* gm = A_class_get_method_from_name(k, "get_Message", 0)) {
        Object* inner = nullptr;
        if (Object* s = R.runtime_invoke(gm, o, nullptr, &inner); s && !inner) {
            int len = A_string_length((String*)s);
            const wchar_t* w = (const wchar_t*)A_string_chars((String*)s);
            int nb = WideCharToMultiByte(CP_UTF8, 0, w, len, nullptr, 0, nullptr, nullptr);
            msg.assign(nb, '\0');
            WideCharToMultiByte(CP_UTF8, 0, w, len, msg.data(), nb, nullptr, nullptr);
        }
    }
    snprintf(buf, size, "%s.%s: %s", R.class_get_namespace(k), R.class_get_name(k), msg.c_str());
}
} // namespace

static bool ImageLoaded(const char* name) {
    if (R.image_loaded(name)) return true;
    size_t n = 0;
    const Assembly** as = A_domain_get_assemblies(nullptr, &n);
    for (size_t i = 0; i < n; i++) {
        const Image* img = R.assembly_get_image(as[i]);
        const char* nm = img ? R.image_get_name(img) : nullptr;
        if (nm && _stricmp(nm, name) == 0) return true;
    }
    return false;
}

// Ready when UnityEngine (Unity 5.x: UnityEngine.dll, 2017.2+: UnityEngine.CoreModule.dll) and the game's
// Assembly-CSharp are loaded (Unity loads its whole assembly list in one go at startup), or 30 s after UnityEngine.
bool MonoRuntimeReady() {
    if (!R.get_root_domain() || !R.get_corlib()) return false;
    static DWORD s_engineSeen = 0, s_lastLog = 0;
    if (!s_engineSeen) {
        if (!ImageLoaded("UnityEngine.CoreModule") && !ImageLoaded("UnityEngine")) {
            if (GetTickCount() - s_lastLog > 5000) { s_lastLog = GetTickCount(); LOGI("mono: waiting for UnityEngine"); }
            return false;
        }
        s_engineSeen = GetTickCount();
        LOGI("mono: UnityEngine loaded");
    }
    if (!ImageLoaded("Assembly-CSharp") && GetTickCount() - s_engineSeen < 30000) return false;
    Sleep(500);
    g_scriptDomain = nullptr;
    g_scriptDomain = ScriptDomain();
    LOGI("mono: script domain %p '%s' (root %p)", g_scriptDomain,
         R.domain_get_friendly_name ? R.domain_get_friendly_name(g_scriptDomain) : "?", R.get_root_domain());
    return true;
}

// Our init thread must leave the runtime before it exits (a dead registered thread breaks the stop-the-world GC).
static Thread* g_initThread = nullptr;
void MonoAttached(Thread* t) { g_initThread = t; }
void MonoDetachInitThread() {
    if (g_initThread && R.thread_detach) R.thread_detach(g_initThread);
    g_initThread = nullptr;
}

void* MonoCompile(const MethodInfo* m) { return R.compile_method ? R.compile_method(m) : nullptr; }
void* MonoIcall(const MethodInfo* m) { return R.lookup_internal_call && m ? R.lookup_internal_call(m) : nullptr; }

#define MRES(n)                                                                  \
    R.n = (decltype(R.n))GetProcAddress(mono, "mono_" #n);                      \
    if (!R.n) { LOGE("mono: export mono_%s missing", #n); ok = false; }

bool LoadMonoApi(HMODULE mono) {
    gameAssembly = mono;
    bool ok = true;
    MRES(get_root_domain) MRES(domain_get) MRES(thread_attach) MRES(assembly_foreach) MRES(assembly_get_image)
    MRES(image_get_name) MRES(image_loaded) MRES(class_from_name) MRES(class_get_method_from_name) MRES(class_get_parent)
    MRES(class_get_type) MRES(type_get_object) MRES(runtime_invoke) MRES(object_unbox) MRES(object_get_class)
    MRES(class_get_name) MRES(class_get_namespace) MRES(string_new) MRES(get_corlib) MRES(object_new) MRES(gchandle_new) MRES(gchandle_get_target)
    MRES(gchandle_free) MRES(compile_method) MRES(class_get_field_from_name) MRES(field_get_offset)
#define MOPT(n) R.n = (decltype(R.n))GetProcAddress(mono, "mono_" #n);
    MOPT(thread_detach) MOPT(string_chars) MOPT(string_length) MOPT(array_length) MOPT(domain_foreach)
    MOPT(domain_get_friendly_name) MOPT(lookup_internal_call)
    LOGI("mono: optional exports string_chars=%p string_length=%p array_length=%p thread_detach=%p", R.string_chars,
         R.string_length, R.array_length, R.thread_detach);
    if (!ok) return false;

    api.domain_get = A_domain_get;
    api.domain_get_assemblies = A_domain_get_assemblies;
    api.assembly_get_image = R.assembly_get_image;
    api.image_get_name = R.image_get_name;
    api.class_from_name = R.class_from_name;
    api.class_get_method_from_name = A_class_get_method_from_name;
    api.class_get_type = R.class_get_type;
    api.type_get_object = A_type_get_object;
    api.runtime_invoke = A_runtime_invoke;
    api.thread_attach = A_thread_attach;
    api.object_unbox = R.object_unbox;
    api.object_get_class = R.object_get_class;
    api.class_get_name = R.class_get_name;
    api.class_get_namespace = R.class_get_namespace;
    api.string_chars = A_string_chars;
    api.string_length = A_string_length;
    api.string_new = A_string_new;
    api.array_length = A_array_length;
    api.get_corlib = R.get_corlib;
    api.resolve_icall = A_resolve_icall;
    api.format_exception = A_format_exception;
    api.object_new = A_object_new;
    api.gchandle_new = A_gchandle_new;
    api.gchandle_get_target = A_gchandle_get_target;
    api.gchandle_free = A_gchandle_free;
    backend = Backend::Mono;
    return true;
}

// Called from unity::Init once UnityEngine.Object is known: m_CachedPtr's offset differs between Unity versions
// (Unity 5.x also has m_InstanceID before it on some versions).
int MonoFieldOffset(Class* k, const char* field) {
    if (!k) return -1;
    for (Class* c = k; c; c = R.class_get_parent(c))
        if (void* f = R.class_get_field_from_name(c, field)) return (int)R.field_get_offset(f);
    return -1;
}

} // namespace uxr::il2cpp
