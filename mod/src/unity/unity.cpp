#include "unity.h"
#include "legacy_events.h"
#include "../common/log.h"

namespace uxr::il2cpp { int MonoFieldOffset(Class* k, const char* field); }

namespace uxr::unity {

Methods M{};
Icalls I{};

// IL2CPP icall by name; Unity 6 renamed many (…_Injected(IntPtr)): missing ones fall back to the managed method.
#define ICALL(field, name)                                                        \
    I.field = (decltype(I.field))api.resolve_icall(name);                         \
    if (!I.field) { LOGI("unity: icall %s not found, will use the managed method", name); g_icallMissing++; }
static int g_icallMissing = 0;

static bool InitIcalls() {
    bool ok = true;
    ICALL(Camera_Render, "UnityEngine.Camera::Render()")
    ICALL(Camera_set_worldToCameraMatrix, "UnityEngine.Camera::set_worldToCameraMatrix_Injected(UnityEngine.Matrix4x4&)")
    I.Camera_get_worldToCameraMatrix = (decltype(I.Camera_get_worldToCameraMatrix))api.resolve_icall(
        "UnityEngine.Camera::get_worldToCameraMatrix_Injected(UnityEngine.Matrix4x4&)");
    ICALL(Camera_ResetWorldToCameraMatrix, "UnityEngine.Camera::ResetWorldToCameraMatrix()")
    ICALL(Camera_set_projectionMatrix, "UnityEngine.Camera::set_projectionMatrix_Injected(UnityEngine.Matrix4x4&)")
    ICALL(Camera_ResetProjectionMatrix, "UnityEngine.Camera::ResetProjectionMatrix()")
    ICALL(Camera_set_targetTexture, "UnityEngine.Camera::set_targetTexture(UnityEngine.RenderTexture)")
    ICALL(Camera_get_targetTexture, "UnityEngine.Camera::get_targetTexture()")
    ICALL(Camera_get_nearClipPlane, "UnityEngine.Camera::get_nearClipPlane()")
    ICALL(Camera_get_farClipPlane, "UnityEngine.Camera::get_farClipPlane()")
    ICALL(Transform_get_position, "UnityEngine.Transform::get_position_Injected(UnityEngine.Vector3&)")
    ICALL(Transform_get_rotation, "UnityEngine.Transform::get_rotation_Injected(UnityEngine.Quaternion&)")
    ICALL(GL_Clear, "UnityEngine.GL::GLClear_Injected(System.Boolean,System.Boolean,UnityEngine.Color&,System.Single)")
    ICALL(GL_IssuePluginEvent, "UnityEngine.GL::GLIssuePluginEvent(System.IntPtr,System.Int32)")
    ICALL(RenderTexture_GetActive, "UnityEngine.RenderTexture::GetActive()")
    ICALL(RenderTexture_SetActive, "UnityEngine.RenderTexture::SetActive(UnityEngine.RenderTexture)")
    ICALL(RenderTexture_Create, "UnityEngine.RenderTexture::Create()")
    ICALL(RenderTexture_Release, "UnityEngine.RenderTexture::Release()")
    ICALL(Texture_GetNativeTexturePtr, "UnityEngine.Texture::GetNativeTexturePtr()")
    ICALL(Object_set_hideFlags, "UnityEngine.Object::set_hideFlags(UnityEngine.HideFlags)")
    return ok;
}

// ---- Mono: no icall lookup by name, so the same table is filled with adapters that call the managed methods
// (property getters/setters and InternalCall stubs) through runtime_invoke. Same behaviour on Unity 5.x .. 6.
namespace mc {
const MethodInfo *Render, *setW2C, *getW2C, *resetW2C, *setProj, *resetProj, *setTT, *getTT, *getNear, *getFar, *getPos, *getRot,
    *glClear, *glIPE, *rtGetActive, *rtSetActive, *rtCreate, *rtRelease, *texNative, *setHide, *frameCount, *sceneName;
void Camera_Render(Object* c) { Invoke(Render, c); }
void set_W2C(Object* c, const Matrix4x4* m) { void* a[] = {(void*)m}; Invoke(setW2C, c, a); }
void reset_W2C(Object* c) { Invoke(resetW2C, c); }
void get_W2C(Object* c, Matrix4x4* out) { InvokeValue(getW2C, c, *out); }
void set_Proj(Object* c, const Matrix4x4* m) { void* a[] = {(void*)m}; Invoke(setProj, c, a); }
void reset_Proj(Object* c) { Invoke(resetProj, c); }
void set_TT(Object* c, Object* rt) { void* a[] = {rt}; Invoke(setTT, c, a); }
Object* get_TT(Object* c) { return Invoke(getTT, c); }
float get_Near(Object* c) { float v = 0; InvokeValue(getNear, c, v); return v; }
float get_Far(Object* c) { float v = 0; InvokeValue(getFar, c, v); return v; }
void get_Pos(Object* t, Vec3* out) { InvokeValue(getPos, t, *out); }
void get_Rot(Object* t, Quat* out) { InvokeValue(getRot, t, *out); }
void GL_Clear(bool d, bool c, const Color* col, float depth) {
    void* a[] = {&d, &c, (void*)col, &depth};
    Invoke(glClear, nullptr, a);
}
void GL_IPE(void* cb, int id) { void* a[] = {&cb, &id}; Invoke(glIPE, nullptr, a); }
Object* RT_GetActive() { return Invoke(rtGetActive, nullptr); }
void RT_SetActive(Object* rt) { void* a[] = {rt}; Invoke(rtSetActive, nullptr, a); }
bool RT_Create(Object* rt) { bool r = false; InvokeValue(rtCreate, rt, r); return r; }
void RT_Release(Object* rt) { Invoke(rtRelease, rt); }
void* Tex_Native(Object* t) { void* p = nullptr; InvokeValue(texNative, t, p); return p; }
void Obj_SetHide(Object* o, int f) { void* a[] = {&f}; Invoke(setHide, o, a); }
int FrameCountM() { int v = -1; InvokeValue(frameCount, nullptr, v); return v; }
String* SceneNameM(int h) { void* a[] = {&h}; return (String*)Invoke(sceneName, nullptr, a); }
} // namespace mc

#define MANAGED(field, var, klass, name, argc, adapter)                          \
    if (!I.field) {                                                             \
        mc::var = FindMethod(klass, name, argc);                                \
        if (mc::var) I.field = mc::adapter;                                     \
        else { LOGE("unity: %s: neither icall nor managed method", name); ok = false; } \
    }

static bool InitManagedCalls() {
    bool ok = true;
    MANAGED(Camera_Render, Render, M.Camera, "Render", 0, Camera_Render)
    MANAGED(Camera_set_worldToCameraMatrix, setW2C, M.Camera, "set_worldToCameraMatrix", 1, set_W2C)
    if (!I.Camera_get_worldToCameraMatrix && (mc::getW2C = FindMethod(M.Camera, "get_worldToCameraMatrix", 0)))
        I.Camera_get_worldToCameraMatrix = mc::get_W2C;
    MANAGED(Camera_ResetWorldToCameraMatrix, resetW2C, M.Camera, "ResetWorldToCameraMatrix", 0, reset_W2C)
    MANAGED(Camera_set_projectionMatrix, setProj, M.Camera, "set_projectionMatrix", 1, set_Proj)
    MANAGED(Camera_ResetProjectionMatrix, resetProj, M.Camera, "ResetProjectionMatrix", 0, reset_Proj)
    MANAGED(Camera_set_targetTexture, setTT, M.Camera, "set_targetTexture", 1, set_TT)
    MANAGED(Camera_get_targetTexture, getTT, M.Camera, "get_targetTexture", 0, get_TT)
    MANAGED(Camera_get_nearClipPlane, getNear, M.Camera, "get_nearClipPlane", 0, get_Near)
    MANAGED(Camera_get_farClipPlane, getFar, M.Camera, "get_farClipPlane", 0, get_Far)
    MANAGED(Transform_get_position, getPos, M.Transform, "get_position", 0, get_Pos)
    MANAGED(Transform_get_rotation, getRot, M.Transform, "get_rotation", 0, get_Rot)
    MANAGED(GL_Clear, glClear, M.GL, "Clear", 4, GL_Clear)
    if (!I.GL_IssuePluginEvent && !FindMethod(M.GL, "IssuePluginEvent", 2) && FindMethod(M.GL, "IssuePluginEvent", 1))
        legacy::Install();   // Unity < 5.2: only IssuePluginEvent(int)
    MANAGED(GL_IssuePluginEvent, glIPE, M.GL, "IssuePluginEvent", 2, GL_IPE)
    MANAGED(RenderTexture_GetActive, rtGetActive, M.RenderTexture, "get_active", 0, RT_GetActive)
    MANAGED(RenderTexture_SetActive, rtSetActive, M.RenderTexture, "set_active", 1, RT_SetActive)
    MANAGED(RenderTexture_Create, rtCreate, M.RenderTexture, "Create", 0, RT_Create)
    MANAGED(RenderTexture_Release, rtRelease, M.RenderTexture, "Release", 0, RT_Release)
    MANAGED(Texture_GetNativeTexturePtr, texNative, M.Texture, "GetNativeTexturePtr", 0, Tex_Native)
    MANAGED(Object_set_hideFlags, setHide, M.Object, "set_hideFlags", 1, Obj_SetHide)
    if (!M.Time_get_frameCount && (mc::frameCount = FindMethod(M.Time, "get_frameCount", 0))) M.Time_get_frameCount = mc::FrameCountM;
    if (Class* scene = FindClass("UnityEngine.SceneManagement", "Scene"))
        if (!M.Scene_GetNameInternal && (mc::sceneName = api.class_get_method_from_name(scene, "GetNameInternal", 1)))
            M.Scene_GetNameInternal = mc::SceneNameM;
    return ok;
}

Object* NewRenderTexture(int w, int h, int depthBits, int format, const char* debugName) {
    Object* rt = api.object_new(M.RenderTexture);
    if (!rt) return nullptr;
    if (M.RenderTexture_ctor4) {
        void* args[] = {&w, &h, &depthBits, &format};
        Exception* ex = nullptr;
        api.runtime_invoke(M.RenderTexture_ctor4, rt, args, &ex);
        if (ex) { LOGE("unity: RenderTexture ctor threw"); return nullptr; }
    } else if (M.RenderTexture_ctor3) {
        void* args[] = {&w, &h, &depthBits};
        Exception* ex = nullptr;
        api.runtime_invoke(M.RenderTexture_ctor3, rt, args, &ex);
        if (ex) { LOGE("unity: RenderTexture ctor threw"); return nullptr; }
    } else { LOGE("unity: no RenderTexture constructor"); return nullptr; }
    I.Object_set_hideFlags(rt, 32 /* DontUnloadUnusedAsset */ | 20 /* DontSave */);
    if (!I.RenderTexture_Create(rt)) LOGW("unity: RenderTexture.Create(%s) returned false", debugName);
    LOGI("unity: created RenderTexture '%s' %dx%d depth %d fmt %d native %p", debugName, w, h, depthBits, format,
         I.Texture_GetNativeTexturePtr(rt));
    return rt;
}

bool Init() {
    const char* core = "UnityEngine.CoreModule.dll";
    M.Object = FindClass("UnityEngine", "Object", core);
    M.Component = FindClass("UnityEngine", "Component", core);
    M.Behaviour = FindClass("UnityEngine", "Behaviour", core);
    M.Camera = FindClass("UnityEngine", "Camera", core);
    M.Transform = FindClass("UnityEngine", "Transform", core);
    M.Texture = FindClass("UnityEngine", "Texture", core);
    M.RenderTexture = FindClass("UnityEngine", "RenderTexture", core);
    M.SystemInfo = FindClass("UnityEngine", "SystemInfo", core);
    M.Screen = FindClass("UnityEngine", "Screen", core);
    M.Time = FindClass("UnityEngine", "Time", core);
    M.Application = FindClass("UnityEngine", "Application", core);
    M.SceneManager = FindClass("UnityEngine.SceneManagement", "SceneManager", core);
    M.GL = FindClass("UnityEngine", "GL", core);
    M.QualitySettings = FindClass("UnityEngine", "QualitySettings", core);
    M.Canvas = FindClass("UnityEngine", "Canvas", "UnityEngine.UIModule.dll");
    if (!M.Object || !M.Camera || !M.Transform) return false;

    M.Object_get_name = FindMethod(M.Object, "get_name", 0);
    M.Object_FindObjectsOfType = FindMethod(M.Object, "FindObjectsOfType", 1);
    M.Component_get_transform = FindMethod(M.Component, "get_transform", 0);
    M.Component_get_gameObject = FindMethod(M.Component, "get_gameObject", 0);
    M.Behaviour_get_enabled = FindMethod(M.Behaviour, "get_enabled", 0);
    M.Behaviour_get_isActiveAndEnabled = FindMethod(M.Behaviour, "get_isActiveAndEnabled", 0);
    M.Camera_get_depth = FindMethod(M.Camera, "get_depth", 0);
    M.Camera_get_cullingMask = FindMethod(M.Camera, "get_cullingMask", 0);
    M.Camera_get_clearFlags = FindMethod(M.Camera, "get_clearFlags", 0);
    M.Camera_get_fieldOfView = FindMethod(M.Camera, "get_fieldOfView", 0);
    M.Camera_set_fieldOfView = FindMethod(M.Camera, "set_fieldOfView", 1);
    M.Camera_set_aspect = FindMethod(M.Camera, "set_aspect", 1);
    M.Camera_ResetAspect = FindMethod(M.Camera, "ResetAspect", 0);
    M.Camera_get_orthographic = FindMethod(M.Camera, "get_orthographic", 0);
    M.Camera_get_pixelRect = FindMethod(M.Camera, "get_pixelRect", 0);
    M.Camera_get_targetTexture = FindMethod(M.Camera, "get_targetTexture", 0);
    M.Camera_get_nearClipPlane = FindMethod(M.Camera, "get_nearClipPlane", 0);
    M.Camera_get_farClipPlane = FindMethod(M.Camera, "get_farClipPlane", 0);
    M.Camera_FireOnPreCull = FindMethod(M.Camera, "FireOnPreCull", 1);
    M.Camera_FireOnPostRender = FindMethod(M.Camera, "FireOnPostRender", 1);
    M.Transform_get_position = FindMethod(M.Transform, "get_position", 0);
    M.Transform_get_rotation = FindMethod(M.Transform, "get_rotation", 0);
    M.Texture_get_width = FindMethod(M.Texture, "get_width", 0);
    M.Texture_get_height = FindMethod(M.Texture, "get_height", 0);
    if (M.Canvas) {
        M.Canvas_get_renderMode = FindMethod(M.Canvas, "get_renderMode", 0);
        M.Canvas_get_worldCamera = FindMethod(M.Canvas, "get_worldCamera", 0);
        M.Canvas_get_sortingOrder = FindMethod(M.Canvas, "get_sortingOrder", 0);
        M.Canvas_get_isRootCanvas = FindMethod(M.Canvas, "get_isRootCanvas", 0);
        M.Canvas_SendWillRenderCanvases = FindMethod(M.Canvas, "SendWillRenderCanvases", 0);
    }
    if (M.Application) {
        M.Application_InvokeOnBeforeRender = FindMethod(M.Application, "InvokeOnBeforeRender", 0);
    }
    M.SystemInfo_get_graphicsDeviceType = FindMethod(M.SystemInfo, "get_graphicsDeviceType", 0);
    M.Screen_get_width = FindMethod(M.Screen, "get_width", 0);
    M.Screen_get_height = FindMethod(M.Screen, "get_height", 0);
    M.SceneManager_GetActiveScene = FindMethod(M.SceneManager, "GetActiveScene", 0);
    M.RenderTexture_ctor4 = api.class_get_method_from_name(M.RenderTexture, ".ctor", 4);
    M.RenderTexture_ctor3 = api.class_get_method_from_name(M.RenderTexture, ".ctor", 3);
    M.QualitySettings_get_activeColorSpace = FindMethod(M.QualitySettings, "get_activeColorSpace", 0);
    LOGI("unity: RenderTexture ctor(4)=%p ctor(3)=%p", M.RenderTexture_ctor4, M.RenderTexture_ctor3);
    if (IsMono()) {
        if (!InitManagedCalls()) { LOGE("unity: required managed methods missing"); return false; }
        int off = MonoFieldOffset(M.Object, "m_CachedPtr");
        if (off > 0) cachedPtrOffset = off;
        LOGI("unity: Mono backend, m_CachedPtr at +%d", cachedPtrOffset);
    } else {
        InitIcalls();
        M.Time_get_frameCount = (int (*)())api.resolve_icall("UnityEngine.Time::get_frameCount()");
        M.Scene_GetNameInternal =
            (String * (*)(int)) api.resolve_icall("UnityEngine.SceneManagement.Scene::GetNameInternal(System.Int32)");
        if (g_icallMissing) {
            // Unity 6 bindings: instance icalls are now Foo_Injected(IntPtr nativeSelf, ...). il2cpp_resolve_icall also
            // matches by bare name, so an old-signature lookup can return the new function, which then gets a managed
            // object where it expects the native pointer (crash in UnityPlayer). Use managed methods for all of them.
            // Static calls with plain arguments did not change (and their managed wrappers may be stripped): keep them.
            auto keepClear = I.GL_Clear;
            auto keepIPE = I.GL_IssuePluginEvent;
            I = decltype(I){};
            I.GL_Clear = keepClear;
            I.GL_IssuePluginEvent = keepIPE;
            M.Time_get_frameCount = nullptr;      // string / value returns changed too (Unity 6 marshalling)
            M.Scene_GetNameInternal = nullptr;
            LOGI("unity: %d icalls missing (Unity 6 bindings) -> managed methods for every engine call", g_icallMissing);
        }
        if (g_icallMissing || !M.Time_get_frameCount || !M.Scene_GetNameInternal) {
            if (!InitManagedCalls()) { LOGE("unity: required engine calls missing"); return false; }
        }
    }
    LOGI("unity: icalls frameCount=%p sceneName=%p", M.Time_get_frameCount, M.Scene_GetNameInternal);
    return true;
}

std::string Name(Object* o) {
    if (!o) return "<null>";
    return ToUtf8((String*)Invoke(M.Object_get_name, o));
}

std::vector<Object*> FindObjectsOfType(Class* k) {
    std::vector<Object*> out;
    void* args[] = {TypeObject(k)};
    Array* a = (Array*)Invoke(M.Object_FindObjectsOfType, nullptr, args);
    if (!a) return out;
    uint32_t n = api.array_length(a);
    Object** d = ArrayData(a);
    out.assign(d, d + n);
    return out;
}

std::string ActiveSceneName() {
    int handle = 0;
    if (!M.Scene_GetNameInternal || !InvokeValue(M.SceneManager_GetActiveScene, nullptr, handle)) return "?";
    return ToUtf8(M.Scene_GetNameInternal(handle));
}

int FrameCount() { return M.Time_get_frameCount ? M.Time_get_frameCount() : -1; }

const char* GraphicsDeviceTypeName(int t) {
    switch (t) {
    case 2: return "Direct3D11";
    case 4: return "Null";
    case 17: return "OpenGLCore";
    case 18: return "Direct3D12";
    case 21: return "Vulkan";
    default: return "other";
    }
}

} // namespace uxr::unity
